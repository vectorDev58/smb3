#!/usr/bin/env python3
"""Import, build and play SMB3 PC. Needs only the standard library."""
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


def read_rom(source, *, spanish=False):
    source = Path(source)
    if source.suffix.lower() == ".zip":
        with zipfile.ZipFile(source) as archive:
            entries = [entry for entry in archive.infolist()
                       if not entry.is_dir() and Path(entry.filename).suffix.lower() == ".nes"]
            if len(entries) != 1:
                raise ValueError("El ZIP debe contener exactamente una ROM .nes." if spanish else
                                 "The ZIP must contain exactly one .nes ROM.")
            if entries[0].file_size != ROM_SIZE:
                raise ValueError("La ROM del ZIP tiene un tamaño distinto al esperado." if spanish else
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


def import_rom(source, destination=None, *, spanish=False):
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
            raise ValueError(f"{destination} is at another revision. Keep your changes before replacing it.")
        changes = subprocess.check_output(
            ["git", "-C", str(destination), "status", "--porcelain", "--untracked-files=no"], text=True)
        if changes:
            raise ValueError(f"{destination} has local changes; they are kept. This build needs the revisions in dependencies.json.")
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
            command += ["-A", "x64"]  # CMake picks the newest Visual Studio installed.
        elif shutil.which("ninja"):
            command += ["-G", "Ninja"]
    run(command)
    run(["cmake", "--build", ROOT / "build", "--config", "Release", "--parallel", "4"])
    ensure_config()
    install_assets()
    print(f"Done: {executable()}")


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


ASSET_CREDITS = """# Art prepared for SMB3 Remastered PC

Fan art already converted for the game, for personal, non-commercial use. Do not sell it or upload it
to GitHub or to the game packages. If you share `smb3-pc-assets.zip`, share it whole, with this page
and `credits/`.

- SMB3-mastered's files are included exactly as their author published them. CC BY-NC-ND 4.0 allows
  sharing them this way, with credit and not for profit, but not modified versions.
- The `Campaign`, `Selector`, `Map` and `Airborne` atlases for Mario, Luigi, Toad and Toadette crop
  and rearrange the two expanded sheets in the table.
- Vryell's button icons cannot be redistributed. They are only in your own `assets/` folder, not in
  the ZIP; without them the game shows the buttons as text.

| Source | Authors | License or terms |
| --- | --- | --- |
| [SMB3-mastered v0.9](https://gamebanana.com/mods/621828) | RadzPrower. Original SMB3 and SMM2 sprites: Nintendo | CC BY-NC-ND 4.0 |
| [Expanded SMM2 SMB3 sprites, sheet 143355](https://www.spriters-resource.com/custom_edited/mariocustoms/sheet/143355/) | GlacialSiren484, SuperCoolFernie, PixelMarioXP | The author's terms on the page |
| [Expanded SMM2 SMB3 sprites, updated sheet](https://www.newgrounds.com/art/view/glacialsiren484/sprite-sheet-expanded-smm2-smb3-sprites-for-mario-luigi-toad-and-toadette) | GlacialSiren484 | CC BY-NC |
| [Controller & Keyboard Icons](https://vryell.itch.io/controller-keyboard-icons) | Vryell | No reselling or redistribution |

Both expanded sheets edit sprites from Nintendo's Super Mario Maker 2.
To rebuild the folder and the ZIP: `python3 tools/smb3.py assets`.
"""

# Vryell's terms forbid redistributing the icons, so they stay out of the ZIP.
UNSHARED_ASSETS = ("Sprites/Controls/Hints.png", "credits/Controllers and Keyboard/")


def install_assets():
    """Copy assets/ beside the executable, where the game reads assets/Sprites before resource_packs/."""
    source, target = ROOT / "assets", executable().parent / "assets"
    if not (source / "Sprites").is_dir() or not target.parent.is_dir():
        return
    shutil.rmtree(target / "Sprites", ignore_errors=True)  # Drops art that is no longer in assets/.
    shutil.copytree(source, target, dirs_exist_ok=True)


def prepare_assets():
    """Save the art from resource_packs/ in assets/, already converted, so it does not depend on the downloads."""
    binary, rom = executable(), ROOT / "private/baserom.nes"
    if not binary.is_file():
        raise ValueError("Build first: python3 tools/smb3.py build")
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
        raise ValueError(f"The game could not convert the art:\n{result.stderr.strip()}")
    if not (staging / "Sprites").is_dir():
        shutil.rmtree(staging, ignore_errors=True)
        raise ValueError(f"No art in {packs}. Place the resource packs described in README.md there.")
    (staging / "CREDITS.md").write_text(ASSET_CREDITS, encoding="utf-8")
    shutil.rmtree(destination, ignore_errors=True)
    staging.replace(destination)
    install_assets()
    archive = assets_zip(destination)
    converted = [line for line in result.stdout.splitlines() if line.endswith(".png")]
    files = sum(1 for path in (destination / "Sprites").rglob("*") if path.is_file())
    print(f"Done: {destination} ({files} files; converted: {', '.join(converted) or 'none'})")
    print(f"To share alongside the ROM: {archive}")


def assets_zip(source):
    """The prepared art in a ZIP that the game installs beside the executable, without Vryell's icons."""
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
            raise ValueError(f"The source package does not accept symbolic links: {relative}")
        if path.is_file() and "__pycache__" not in relative.parts:
            if relative.as_posix() not in top_files and (path.suffix.lower() not in public_extensions or
                    path.name in {"character_art.h", "runtime_hooks.inc"}):
                raise ValueError(f"Private file or graphics asset inside the sources: {relative}")
            yield path


def source_zip():
    destination = ROOT / "dist/smb3-pc-source.zip"
    destination.parent.mkdir(exist_ok=True)
    paths = list(source_files())
    with zipfile.ZipFile(destination, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for path in paths:
            archive.write(path, Path("smb3-pc") / path.relative_to(ROOT))
    print(f"Sources without ROM ({len(paths)} files): {destination}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    importer = commands.add_parser("import-rom", help="Import your .nes or .zip into private/.")
    importer.add_argument("source", type=Path)
    builder = commands.add_parser("build", help="Download the pinned dependencies and build.")
    builder.add_argument("--native", action="store_true",
                         help="Translate your ROM to native code: twice as fast, for this computer only.")
    commands.add_parser("play", help="Open the launcher; builds when needed.")
    commands.add_parser("assets", help="Save the art from resource_packs/, already converted, in assets/ and dist/smb3-pc-assets.zip.")
    commands.add_parser("source-zip", help="Create a source ZIP without ROM, saves or dependencies.")
    args = parser.parse_args()
    try:
        if args.command == "import-rom":
            print(f"ROM verified and imported: {import_rom(args.source)}")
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
