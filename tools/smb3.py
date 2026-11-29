#!/usr/bin/env python3
"""Importar, compilar y jugar SMB3 PC. Solo necesita la biblioteca estandar."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
ROM_SIZE = 393232
ROM_SHA256 = "6ea0777ca520ba7ad7b0ea0f6452140d59aa0b1dffe5045cb1e8020dde10c267"


def read_rom(source, *, spanish=True):
    source = Path(source)
    if source.suffix.lower() == ".zip":
        with zipfile.ZipFile(source) as archive:
            entries = [entry for entry in archive.infolist()
                       if not entry.is_dir() and Path(entry.filename).suffix.lower() == ".nes"]
            if len(entries) != 1:
                raise ValueError("El ZIP debe contener exactamente una ROM .nes." if spanish else
                                 "The ZIP must contain exactly one .nes ROM.")
            if entries[0].file_size != ROM_SIZE:
                raise ValueError("La ROM del ZIP tiene un tamano distinto al esperado." if spanish else
                                 "The ROM inside the ZIP has an unexpected size.")
            data = archive.read(entries[0])
    else:
        if source.stat().st_size != ROM_SIZE:
            raise ValueError("La ROM debe tener 393232 bytes, incluida su cabecera iNES." if spanish else
                             "The ROM must be 393,232 bytes including its iNES header.")
        data = source.read_bytes()
    if data[:4] != b"NES\x1a" or hashlib.sha256(data).hexdigest() != ROM_SHA256:
        raise ValueError("ROM no compatible. Se necesita Super Mario Bros. 3 (USA), PRG0. Consulta README.md."
                         if spanish else "Unsupported ROM. Select Super Mario Bros. 3 (USA), PRG0. See README.md.")
    return data


def import_rom(source, destination=None, *, spanish=True):
    data = read_rom(source, spanish=spanish)
    destination = Path(destination) if destination else ROOT / "private/baserom.nes"
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_suffix(".nes.tmp")
    temporary.write_bytes(data)
    temporary.replace(destination)
    return destination


def run(command, cwd=ROOT):
    print("+ " + " ".join(str(part) for part in command), flush=True)
    result = subprocess.run([str(part) for part in command], cwd=cwd,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace",
                            creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    print(result.stdout, end="", flush=True)
    result.check_returncode()


def prepare_dependencies():
    dependencies = json.loads((ROOT / "dependencies.json").read_text(encoding="utf-8"))
    for name, dependency in dependencies.items():
        destination = ROOT / ".deps" / name
        revision = dependency["revision"]
        if not (destination / ".git").exists():
            run(["git", "init", destination])
        head = subprocess.run(["git", "-C", str(destination), "rev-parse", "--verify", "HEAD"],
                              capture_output=True, text=True)
        if head.returncode:
            run(["git", "-C", destination, "fetch", "--depth", "1", dependency["url"], revision])
            run(["git", "-C", destination, "checkout", "--detach", revision])
            head = subprocess.run(["git", "-C", str(destination), "rev-parse", "HEAD"],
                                  check=True, capture_output=True, text=True)
        current = head.stdout.strip()
        if current != revision:
            raise ValueError(f"{destination} tiene otra revision. Conserva tus cambios antes de reemplazarla.")
        changes = subprocess.check_output(
            ["git", "-C", str(destination), "status", "--porcelain", "--untracked-files=no"], text=True)
        if changes:
            raise ValueError(f"{destination} tiene cambios locales; se conservan. Usa las revisiones de dependencies.json para esta compilacion.")
    run(["git", "-C", ROOT / ".deps/nesrecomp", "submodule", "update", "--init", "--depth", "1",
         "lib/recomp-net", "lib/retcomm-rbengine"])


def executable():
    candidates = [ROOT / "build/smb3", ROOT / "build/Release/smb3.exe", ROOT / "build/smb3.exe"]
    return next((path for path in candidates if path.is_file()), candidates[0])


def build(native=False):
    """native: translate private/baserom.nes to C for this computer. The game runs about twice as fast,
    but the executable contains the game's code, so CMake leaves it out of every package."""
    prepare_dependencies()
    if native:
        read_rom(ROOT / "private/baserom.nes")
    command = ["cmake", "-S", ROOT, "-B", ROOT / "build",
               "-DCMAKE_BUILD_TYPE=Release", f"-DSMB3_NATIVE_RECOMP={'ON' if native else 'OFF'}"]
    if not (ROOT / "build/CMakeCache.txt").exists() and not os.environ.get("CMAKE_GENERATOR"):
        if sys.platform == "win32":
            command += ["-G", "Visual Studio 17 2022", "-A", "x64"]
        elif shutil.which("ninja"):
            command += ["-G", "Ninja"]
    run(command)
    run(["cmake", "--build", ROOT / "build", "--config", "Release", "--parallel", "4"])
    ensure_config()
    install_assets()
    print(f"Listo: {executable()}")


def ensure_config():
    destination = executable().parent / "config.ini"
    if not destination.exists():
        shutil.copyfile(ROOT / "config.default.ini", destination)


def play():
    from startup import preparing, request_rom, show_error, spanish_ui
    rom = ROOT / "private/baserom.nes"
    spanish = spanish_ui(executable().parent / "config.ini")

    def import_selected(source, destination):
        return import_rom(source, destination, spanish=spanish)

    try:
        if rom.exists():
            read_rom(rom, spanish=spanish)
        elif not request_rom(rom, import_selected, spanish=spanish):
            return 0
        if not executable().exists():
            with preparing(spanish):
                build()
        ensure_config()
        environment = dict(os.environ, NESRECOMP_NO_LAUNCHER="1")
        return subprocess.call([str(executable()), str(rom)], cwd=executable().parent, env=environment)
    except (OSError, ValueError, zipfile.BadZipFile, subprocess.CalledProcessError) as error:
        title = "No se pudo preparar el juego." if spanish else "Could not prepare the game."
        show_error(f"{title}\n\n{error}")
        return 1


ASSET_CREDITS = """# Arte preparado para SMB3 Remastered PC

Arte de fans ya convertido para el juego, para uso personal y sin fines comerciales. No lo vendas ni lo
subas a GitHub o a los paquetes del juego. Si compartes `smb3-pc-assets.zip`, compártelo completo, con
esta página y `credits/`.

- Los archivos de SMB3-mastered van tal como los publicó su autor. CC BY-NC-ND 4.0 permite compartirlos
  así, con su crédito y sin fines comerciales, pero no versiones modificadas.
- Los atlas `Campaign`, `Selector`, `Map` y `Airborne` de Mario, Luigi, Toad y Toadette recortan y
  reordenan las dos hojas expandidas de la tabla.
- Los iconos de botones de Vryell no se pueden redistribuir. Solo están en tu propia carpeta `assets/`,
  no en el ZIP; sin ellos, el juego muestra los botones como texto.

| Fuente | Autores | Licencia o condiciones |
| --- | --- | --- |
| [SMB3-mastered v0.9](https://gamebanana.com/mods/621828) | RadzPrower. Sprites originales de SMB3 y SMM2: Nintendo | CC BY-NC-ND 4.0 |
| [Expanded SMM2 SMB3 sprites, hoja 143355](https://www.spriters-resource.com/custom_edited/mariocustoms/sheet/143355/) | GlacialSiren484, SuperCoolFernie, PixelMarioXP | Las del autor en la página |
| [Expanded SMM2 SMB3 sprites, hoja actualizada](https://www.newgrounds.com/art/view/glacialsiren484/sprite-sheet-expanded-smm2-smb3-sprites-for-mario-luigi-toad-and-toadette) | GlacialSiren484 | CC BY-NC |
| [Controller & Keyboard Icons](https://vryell.itch.io/controller-keyboard-icons) | Vryell | No revender ni redistribuir |

Las dos hojas expandidas editan sprites de Super Mario Maker 2, de Nintendo.
Para regenerar la carpeta y el ZIP: `python3 tools/smb3.py assets`.
"""

# Vryell's terms forbid redistributing the icons, so they stay out of the ZIP.
UNSHARED_ASSETS = ("Sprites/Controls/Hints.png", "credits/Controllers and Keyboard/")


def install_assets():
    """Copia assets/ junto al ejecutable, donde el juego busca assets/Sprites antes que resource_packs/."""
    source, target = ROOT / "assets", executable().parent / "assets"
    if not (source / "Sprites").is_dir() or not target.parent.is_dir():
        return
    shutil.rmtree(target / "Sprites", ignore_errors=True)  # Quita el arte que ya no está en assets/.
    shutil.copytree(source, target, dirs_exist_ok=True)


def prepare_assets():
    """Guarda en assets/ el arte de resource_packs/ ya convertido, para no depender de las descargas."""
    binary, rom = executable(), ROOT / "private/baserom.nes"
    if not binary.is_file():
        raise ValueError("Compila primero: python3 tools/smb3.py build")
    read_rom(rom)
    packs = binary.parent / "resource_packs"
    staging, destination = ROOT / "assets.tmp", ROOT / "assets"
    shutil.rmtree(staging, ignore_errors=True)
    # Like the game, the first pack in name order wins, so it is copied last.
    for sprites in sorted((path for path in packs.rglob("Sprites") if path.is_dir()), reverse=True):
        shutil.copytree(sprites, staging / "Sprites", dirs_exist_ok=True)
    for pack in sorted(path for path in packs.iterdir() if path.is_dir()):
        for notice in pack.iterdir():
            if notice.is_file() and notice.suffix.lower() in {".txt", ".json", ".md"}:
                (staging / "credits" / pack.name).mkdir(parents=True, exist_ok=True)
                shutil.copy2(notice, staging / "credits" / pack.name / notice.name)
    result = subprocess.run([str(binary), str(rom), "--no-save", "--frames", "1",
                             "--export-assets", str(staging / "Sprites")],
                            cwd=binary.parent, capture_output=True, text=True, errors="replace")
    if result.returncode:
        shutil.rmtree(staging, ignore_errors=True)
        raise ValueError(f"El juego no pudo convertir el arte:\n{result.stderr.strip()}")
    if not (staging / "Sprites").is_dir():
        shutil.rmtree(staging, ignore_errors=True)
        raise ValueError(f"No hay arte en {packs}. Coloca ahí los resource packs descritos en README.md.")
    (staging / "CREDITOS.md").write_text(ASSET_CREDITS, encoding="utf-8")
    shutil.rmtree(destination, ignore_errors=True)
    staging.replace(destination)
    install_assets()
    archive = assets_zip(destination)
    converted = [line for line in result.stdout.splitlines() if line.endswith(".png")]
    files = sum(1 for path in (destination / "Sprites").rglob("*") if path.is_file())
    print(f"Listo: {destination} ({files} archivos; convertidos: {', '.join(converted) or 'ninguno'})")
    print(f"Para compartir junto a la ROM: {archive}")


def assets_zip(source):
    """El arte preparado en un ZIP que el juego instala junto al ejecutable, sin los iconos de Vryell."""
    destination = ROOT / "dist/smb3-pc-assets.zip"
    destination.parent.mkdir(exist_ok=True)
    temporary = destination.with_suffix(".tmp")
    with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for path in sorted(source.rglob("*")):
            name = path.relative_to(source).as_posix()
            if path.is_file() and not name.startswith(UNSHARED_ASSETS):
                archive.write(path, name)
    temporary.replace(destination)
    return destination


def source_files():
    top_files = {"CMakeLists.txt", "game.toml", "config.default.ini", "dependencies.json",
                 ".gitignore", ".gitattributes", "README.md", "LICENSE", "THIRD_PARTY.md",
                 "AGENTS.md", "play.sh", "play.cmd", "diagnostics.sh", "diagnostics.cmd"}
    folders = {"tools", "tests", "licenses", ".github", "recomp", "src"}  # docs/ holds private notes
    public_extensions = {".c", ".cpp", ".h", ".in", ".ini", ".json", ".md", ".py", ".toml", ".txt", ".yml"}
    candidates = [ROOT / name for name in top_files if (ROOT / name).exists()]
    for folder in folders:
        candidates.extend((ROOT / folder).rglob("*"))
    for path in sorted(candidates):
        relative = path.relative_to(ROOT)
        if relative.parts[0] not in folders and relative.as_posix() not in top_files:
            continue
        if path.is_symlink():
            raise ValueError(f"El paquete de fuentes no admite enlaces simbolicos: {relative}")
        if path.is_file() and "__pycache__" not in relative.parts:
            if relative.as_posix() not in top_files and (path.suffix.lower() not in public_extensions or
                    path.name in {"character_art.h", "runtime_hooks.inc"}):
                raise ValueError(f"Archivo privado o recurso gráfico dentro de las fuentes: {relative}")
            yield path


def source_zip():
    destination = ROOT / "dist/smb3-pc-source.zip"
    destination.parent.mkdir(exist_ok=True)
    paths = list(source_files())
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for path in paths:
            archive.write(path, Path("smb3-pc") / path.relative_to(ROOT))
    print(f"Fuentes sin ROM ({len(paths)} archivos): {destination}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    importer = commands.add_parser("import-rom", help="Importa tu .nes o .zip en private/.")
    importer.add_argument("source", type=Path)
    builder = commands.add_parser("build", help="Descarga las dependencias fijadas y compila.")
    builder.add_argument("--native", action="store_true",
                         help="Traduce tu ROM a codigo nativo: el doble de rapido, solo para este equipo.")
    commands.add_parser("play", help="Abre el lanzador; compila si hace falta.")
    commands.add_parser("assets", help="Guarda en assets/ y en dist/smb3-pc-assets.zip el arte de resource_packs/ ya convertido.")
    commands.add_parser("source-zip", help="Crea un ZIP de fuentes sin ROM, partidas ni dependencias.")
    args = parser.parse_args()
    try:
        if args.command == "import-rom":
            print(f"ROM verificada e importada: {import_rom(args.source)}")
        elif args.command == "build":
            build(native=args.native)
        elif args.command == "source-zip":
            source_zip()
        elif args.command == "assets":
            prepare_assets()
        else:
            return play()
    except (OSError, ValueError, zipfile.BadZipFile, subprocess.CalledProcessError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
