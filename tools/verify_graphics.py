#!/usr/bin/env python3
"""Local presentation checks; they need the ROM and a build, not Pillow."""
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile
import zlib

from smb3 import ROOT, executable, read_rom
from verify import cpu_ram_from_log
from verify_widescreen import captures


def png_rows(path):
    """Decoded rows of an 8-bit RGB/RGBA PNG, enough to compare regions without Pillow."""
    data = Path(path).read_bytes()
    width, height, depth, kind = struct.unpack(">IIBB", data[16:26])
    assert depth == 8 and kind in (2, 6), path
    channels = 3 if kind == 2 else 4
    stream, offset = b"", 8
    while offset < len(data):
        length, chunk = struct.unpack(">I4s", data[offset:offset + 8])
        if chunk == b"IDAT": stream += data[offset + 8:offset + 8 + length]
        offset += 12 + length
    raw, stride, rows, previous = zlib.decompress(stream), width * channels, [], bytes(width * channels)
    for y in range(height):
        kind, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            left = line[i - channels] if i >= channels else 0
            up, corner = previous[i], previous[i - channels] if i >= channels else 0
            if kind == 1: line[i] = (line[i] + left) & 255
            elif kind == 2: line[i] = (line[i] + up) & 255
            elif kind == 3: line[i] = (line[i] + (left + up) // 2) & 255
            elif kind == 4:
                estimate = left + up - corner
                pa, pb, pc = abs(estimate - left), abs(estimate - up), abs(estimate - corner)
                line[i] = (line[i] + (left if pa <= pb and pa <= pc else up if pb <= pc else corner)) & 255
        rows.append(bytes(line))
        previous = line
    return rows


def main():
    rom, binary = ROOT / "private/baserom.nes", executable()
    read_rom(rom)
    out = ROOT / "verification/graphics"
    out.mkdir(parents=True, exist_ok=True)
    report = out / "result.json"
    report.unlink(missing_ok=True)
    base_characters = ("mario", "luigi")
    # The executable decides: prepared art in assets/remaster or the downloads in resource_packs/.
    optional_characters = ("toad", "toadette") if subprocess.run(
        [str(binary), str(rom), "--no-save", "--frames", "1", "--character", "toadette"],
        cwd=binary.parent, capture_output=True, timeout=60).returncode == 0 else ()
    characters = base_characters + optional_characters
    route = out / "idle.txt"
    route.write_text("12 START\n13 NONE\n68 START\n69 NONE\n328 RIGHT\n329 NONE\n"
                     "345 UP\n346 NONE\n361 A\n362 NONE\n", encoding="ascii")

    def run(name, options, program=binary):
        result = subprocess.run([str(program), str(rom), "--no-save", "--present-size", "1280x720", *map(str, options)],
                                cwd=program.parent, capture_output=True, timeout=120)
        (out / (name + ".log")).write_bytes(result.stdout + result.stderr)
        if result.returncode:
            raise RuntimeError(f"{name} failed; see {out / (name + '.log')}")

    def size(path):
        data = path.read_bytes()
        assert data[:8] == b"\x89PNG\r\n\x1a\n", path
        return struct.unpack_from(">II", data, 16)

    state = out / "level.cycstate"
    run("classic", ["--frames", 450, "--input", route, "--graphics", "classic",
                    "--hash-out", out / "classic.hash", "--wav-out", out / "classic.wav",
                    "--screenshot", out / "classic-native.png", "--present-out", out / "classic.png",
                    "--save-state", f"449:{state}"])
    run("native-remastered", ["--frames", 450, "--input", route, "--aspect", "native",
        "--hash-out", out / "native-remastered.hash", "--graphics", "remastered"])
    run("native-classic", ["--frames", 450, "--input", route, "--aspect", "native",
        "--hash-out", out / "native-classic.hash", "--graphics", "classic"])
    assert (out / "native-remastered.hash").read_bytes() == (out / "native-classic.hash").read_bytes(), "Native mode changed the simulation"
    baseline = None
    pictures = []
    for character in characters:
        run(character, ["--frames", 450, "--input", route, "--character", character,
                        "--graphics", "remastered", "--aspect", "16:9",
                        "--hash-out", out / f"{character}.hash", "--wav-out", out / f"{character}.wav",
                        "--screenshot", out / f"{character}-native.png", "--present-out", out / f"{character}.png"])
        current = (out / f"{character}.hash").read_bytes()
        if baseline is None: baseline = current
        assert current == baseline, f"{character} changed the state"
        assert (out / f"{character}.wav").read_bytes() == (out / "mario.wav").read_bytes(), "The character changed the audio"
        assert (out / f"{character}-native.png").read_bytes() == (out / "mario-native.png").read_bytes(), "The character changed the PPU output"
        assert size(out / f"{character}.png") == (426, 240)
        pictures.append(hashlib.sha256((out / f"{character}.png").read_bytes()).hexdigest())
    assert len(set(pictures)) == len(characters), "Each character must look different"
    print(f"{len(characters)} characters: same widescreen simulation, NES video and audio.", flush=True)

    map_route = out / "map.txt"
    map_route.write_text("12 START\n13 NONE\n68 START\n69 NONE\n", encoding="ascii")
    map_state = out / "map.cycstate"
    run("map-classic", ["--frames", 450, "--input", map_route, "--graphics", "classic",
        "--hash-out", out / "map-classic.hash", "--wav-out", out / "map-classic.wav",
        "--screenshot", out / "map-classic-native.png", "--save-state", f"449:{map_state}"])
    pictures = []
    for character in characters:
        name = "map-" + character
        run(name, ["--frames", 450, "--input", map_route, "--character", character,
            "--hash-out", out / f"{name}.hash", "--wav-out", out / f"{name}.wav",
            "--screenshot", out / f"{name}-native.png", "--present-out", out / f"{name}.png"])
        for suffix in (".hash", ".wav", "-native.png"):
            assert (out / f"{name}{suffix}").read_bytes() == (out / f"map-classic{suffix}").read_bytes(), "The character changed the original map"
        assert size(out / f"{name}.png") == (426, 240)
        pictures.append(hashlib.sha256((out / f"{name}.png").read_bytes()).hexdigest())
    assert len(set(pictures)) == len(characters), "The map must show the chosen character"
    inventory_route = out / "inventory.txt"
    inventory_route.write_text("450 B\n451 NONE\n500 B\n501 NONE\n", encoding="ascii")
    for name, frames, opened in (("inventory-open", 490, True), ("inventory-closed", 540, False)):
        memory = out / f"{name}.bin"
        run(name, ["--load-state", map_state, "--input", inventory_route, "--frames", frames,
            "--character", characters[-1], "--frame-log", memory, "--frame-log-frames", f"{frames-1}:{frames-1}",
            "--present-out", out / f"{name}.png"])
        assert bool(cpu_ram_from_log(memory)[0x5f2]) == opened, "The inventory did not toggle"
        assert size(out / f"{name}.png") == (426, 240)
    print(f"Map: {len(characters)} looks and the inventory on the B button.", flush=True)

    for suit in range(7):
        controls = out / f"suit-{suit}.txt"
        controls.write_text(route.read_text().replace("69 NONE\n", f"69 NONE\n69 HOLD 0746 {suit:02X}\n"),
                            encoding="ascii")
        suit_state = out / f"suit-{suit}.cycstate"
        memory = out / f"suit-{suit}.bin"
        run(f"suit-{suit}-start", ["--frames", 450, "--input", controls,
            "--save-state", f"449:{suit_state}", "--frame-log", memory, "--frame-log-frames", "449:449"])
        assert cpu_ram_from_log(memory)[0xed] == suit, "The level did not get the power-up from the map"
        expected_palettes = [(0x16, 0x36, 0x0f), (0x16, 0x36, 0x0f), (0x27, 0x36, 0x16),
                             (0x16, 0x36, 0x0f), (0x2a, 0x36, 0x0f), (0x17, 0x36, 0x0f),
                             (0x30, 0x27, 0x0f)]
        assert tuple(memory.read_bytes()[65:68]) == expected_palettes[suit], "Wrong power-up palette"
        reference = None
        for character in characters:
            name = f"suit-{suit}-{character}"
            run(name, ["--load-state", suit_state, "--frames", 462,
                       "--character", character, "--hash-out", out / f"{name}.hash",
                       "--present-out", out / f"{name}.png"])
            current = (out / f"{name}.hash").read_bytes()
            if reference is None:
                reference = current
            assert reference == current, "The character changed the transformation"
            assert size(out / f"{name}.png") == (426, 240)
    print(f"Seven power-ups for {len(characters)} characters (assisted selection).", flush=True)

    leaf_route = out / "leaf-pickup.txt"
    # Put a collectible leaf beside the player in 1-1 and let the ROM handle the pickup.
    leaf_route.write_text("450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n"
                          "450 POKE 0661 02\n450 POKE 0671 1E\n450 POKE 0076 00\n450 POKE 0091 18\n"
                          "450 POKE 0088 01\n450 POKE 00A3 8C\n450 POKE 0518 00\n450 POKE 0520 00\n",
                          encoding="ascii")
    leaf_state = out / "suit-1.cycstate"
    for character in characters:
        name = f"leaf-poof-{character}"
        memory = out / f"{name}.bin"
        run(name, ["--load-state", leaf_state, "--input", leaf_route, "--frames", 463, "--hud", "panels",
                   "--character", character, "--frame-log", memory, "--frame-log-frames", "462:462",
                   "--present-out", out / f"{name}.png"])
        ram = cpu_ram_from_log(memory)
        assert ram[0x554] and ram[0xed] == 3, "The leaf did not trigger the native transformation"
        # The playfield (rows 0-191 with the panels HUD) must match Mario's; the bar shows each character's badge.
        assert png_rows(out / f"{name}.png")[:192] == png_rows(out / "leaf-poof-mario.png")[:192], \
            f"{character}'s sprite covered the transformation smoke"
    print(f"Transformation smoke visible for all {len(characters)} characters.", flush=True)

    flight_route = out / "flight.txt"
    flight_inputs = ["450 POKE 03DD 7F", "450 POKE 056E FF"]
    for frame in range(450, 483, 8):
        flight_inputs.extend((f"{frame} A", f"{frame + 5} NONE"))
    flight_inputs.extend(("490 POKE 056E 00", "490 NONE"))
    for frame in range(498, 523, 8):
        flight_inputs.extend((f"{frame} A", f"{frame + 5} NONE"))
    flight_route.write_text("\n".join(flight_inputs) + "\n", encoding="ascii")
    for suit in (3, 5):
        trace = out / f"flight-{suit}.bin"
        options = ["--load-state", out / f"suit-{suit}.cycstate", "--frames", 525,
                   "--input", flight_route]
        baseline = out / f"flight-{suit}-mario.hash"
        run(f"flight-{suit}-mario", options + ["--hash-out", baseline,
            "--frame-log", trace, "--frame-log-frames", "450:524"])
        flown, fluttered = set(), set()
        for _, ram, _ in captures(trace):
            if ram[0xed] == suit and ram[0xd8] and not ram[0x575]:
                assert ram[0xbd] == 0, "El vuelo vertical requiere velocidad horizontal cero"
                (flown if ram[0x56e] else fluttered).add(ram[0xee])
        assert {0x36, 0x37, 0x38} <= flown, "The suit is missing flight frames"
        assert {0x08, 0x09, 0x0a} <= fluttered, "The suit is missing flutter frames"
        for character in characters[1:]:
            name = f"flight-{suit}-{character}"
            digest = out / f"{name}.hash"
            run(name, options + ["--character", character, "--hash-out", digest,
                "--present-out", out / f"{name}.png", "--present-every", 14])
            assert digest.read_bytes() == baseline.read_bytes(), "The look changed the flight"
    print("Raccoon and Tanooki: three upward flight frames and three flutter frames per suit.", flush=True)

    throw_route = out / "air-throw.txt"
    throw_route.write_text("450 A\n454 NONE\n455 B\n456 NONE\n", encoding="ascii")
    for suit in (2, 6):
        trace = out / f"air-throw-{suit}.bin"
        options = ["--load-state", out / f"suit-{suit}.cycstate", "--frames", 469, "--input", throw_route]
        baseline = out / f"air-throw-{suit}-mario.hash"
        run(f"air-throw-{suit}-mario", options + ["--hash-out", baseline,
            "--frame-log", trace, "--frame-log-frames", "450:468"])
        frames = {ram[0xee] for _, ram, _ in captures(trace) if ram[0xed] == suit and ram[0xd8] and ram[0x513]}
        assert {0x34, 0x35, 0x36} <= frames, "Air throw frames are missing"
        for character in characters[1:]:
            name = f"air-throw-{suit}-{character}"
            digest = out / f"{name}.hash"
            run(name, options + ["--character", character, "--hash-out", digest,
                "--present-out", out / f"{name}.png", "--present-every", 2])
            assert digest.read_bytes() == baseline.read_bytes(), "The look changed the throw"
    print("Fire and Hammer: air throw with the native frames and timing.", flush=True)

    for aspect, expected in (("native", (256, 240)), ("16:9", (426, 240)), ("fit", (560, 240))):
        name = "aspect-" + aspect.replace(":", "-")
        run(name, ["--load-state", state, "--frames", 452, "--aspect", aspect,
                   "--present-size", "1680x720", "--present-out", out / f"{name}.png"])
        assert size(out / f"{name}.png") == expected
    # A fade the ROM cut short leaves $041B set: the scenery follows the palette, not that byte.
    stale_fade = out / "stale-fade.txt"
    stale_fade.write_text("450 POKE 041B 03\n", encoding="ascii")
    run("stale-fade", ["--load-state", state, "--input", stale_fade, "--frames", 452, "--aspect", "16:9",
                       "--present-size", "1680x720", "--present-out", out / "stale-fade.png"])
    assert png_rows(out / "stale-fade.png") == png_rows(out / "aspect-16-9.png"), "A stale fade byte darkened the scene"

    # The floating HUD: the playfield sits on the bottom edge, the room goes on above it, and the HUD floats there.
    for hud in ("panels", "floating"):
        run(f"hud-{hud}", ["--load-state", state, "--frames", 452, "--hud", hud, "--aspect", "16:9",
                           "--present-out", out / f"hud-{hud}.png"])
    panels, floating = png_rows(out / "hud-panels.png"), png_rows(out / "hud-floating.png")
    channels = len(panels[0]) // 426
    def pixel(rows, x, y):
        return rows[y][x * channels:x * channels + 3]
    band = bytes((0x11, 0x13, 0x11))
    assert pixel(panels, 213, 236) == band and pixel(floating, 213, 236) != band, "The floating HUD kept the band"
    assert floating[48:240] == panels[0:192], "The floating HUD changed the playfield"
    # Every item of the inventory has its own colors, not only the highlighted one: the mushroom's red and white.
    items = out / "inventory-items.txt"
    items.write_text("450 POKE 7D80 01\n450 POKE 7D81 01\n452 B\n453 NONE\n", encoding="ascii")
    run("hud-inventory", ["--load-state", map_state, "--input", items, "--frames", 520, "--hud", "floating",
                          "--aspect", "16:9", "--present-out", out / "hud-inventory.png"])
    icons = png_rows(out / "hud-inventory.png")
    second = {pixel(icons, x, y) for y in range(220, 236) for x in range(85 + 96, 85 + 112)}
    assert len(second) >= 4, "The second item is not in color"
    print("Floating HUD: no band, the playfield on the bottom edge, and items in color.", flush=True)
    with tempfile.TemporaryDirectory(dir=out, prefix="rom-only-") as temporary:
        isolated_binary = Path(temporary) / binary.name
        shutil.copy2(binary, isolated_binary)
        # DLLs, when present, belong beside the Windows executable too.
        for dll in binary.parent.glob("*.dll"):
            shutil.copy2(dll, Path(temporary) / dll.name)
        for character in base_characters:
            run(f"rom-only-{character}", ["--load-state", state, "--frames", 452,
                "--character", character, "--present-out", out / f"rom-only-{character}.png"], isolated_binary)
            assert size(out / f"rom-only-{character}.png") == (426, 240)
        unavailable = subprocess.run([str(isolated_binary), str(rom), "--frames", "1", "--no-save",
                                      "--character", "toadette"], capture_output=True, timeout=30)
        assert unavailable.returncode == 2 and b"resource packs" in unavailable.stderr
        # The shareable ZIP (tools/smb3.py assets) installed beside a bare executable gives the same picture.
        shared = ROOT / "dist/smb3-pc-assets.zip"
        if optional_characters and shared.is_file():
            # A source build keeps recomp-ui's fonts in assets/; installing the ZIP must leave them.
            font = Path(temporary) / "assets/fonts/LatoLatin-Regular.ttf"
            font.parent.mkdir(parents=True)
            font.write_bytes(b"font")
            installed = subprocess.run([str(isolated_binary), str(rom), "--install-assets", str(shared)],
                                       capture_output=True, timeout=60)
            assert installed.returncode == 0 and (Path(temporary) / "assets/CREDITS.md").is_file(), "The ZIP was not installed"
            assert font.read_bytes() == b"font", "Installing the ZIP deleted the fonts in assets/"
            assert not (Path(temporary) / "assets/Sprites/Controls/Hints.png").exists(), "The ZIP contains Vryell's icons"
            run("zip-toadette", ["--frames", 450, "--input", route, "--character", "toadette", "--graphics", "remastered",
                                 "--aspect", "16:9", "--present-out", out / "zip-toadette.png"], isolated_binary)
            assert (out / "zip-toadette.png").read_bytes() == (out / "toadette.png").read_bytes(), "The ZIP does not give the same art"
            print("Art ZIP: it installs beside the executable and gives the same picture.", flush=True)
    result = {"result": "passed", "characters": len(characters), "map_characters": len(characters),
              "map_inventory_toggle": True, "floating_hud": True, "power_state_screens": 7 * len(characters),
              "leaf_poof_characters": len(characters),
              "flight_and_flutter_suits": [3, 5],
              "air_throw_suits": [2, 6],
              "character_hardware_audio_parity": True, "native_classic_parity": True,
              "aspect_modes": 3, "rom_only_characters": len(base_characters),
              "complete_campaign_playthrough": False,
              "executable_sha256": hashlib.sha256(binary.read_bytes()).hexdigest()}
    report.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(f"Presentation and play without external art checked: {report}")


if __name__ == "__main__":
    main()
