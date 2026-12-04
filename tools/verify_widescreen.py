#!/usr/bin/env python3
"""Local checks of enemies and combat in the widescreen view; they need the PRG0 ROM."""
import hashlib
import json
import re
import struct
import subprocess

from smb3 import ROOT, executable, read_rom


def captures(path):
    data = path.read_bytes()
    assert data[:12] == b"CYCFRAME\x02\x00\x00\x00"
    offset = 12
    while offset < len(data):
        header = struct.unpack_from("<9I", data, offset)
        start = offset + 36 + 288
        end = start + sum(header[3:])
        assert end <= len(data) and header[3:6] == (2048, 2048, 8192)
        yield header[0], data[start:start + 2048], data[start + 4096:start + 4096 + 8192]
        offset = end
    assert offset == len(data)


def coop_state(path):
    """The co-op block of a save state; offsets checked by static_assert in src/coop.h."""
    data = path.read_bytes()
    at = data.index(b"smb3.coop\0") + 64
    partner = at + 21  # CoopRam order: Player_XHi, then Player_X two bytes later; Player_Suit at 15, Player_Power at 20
    return dict(enabled=data[at], present=data[at + 1], partner_is_p1=data[at + 2], bubble=data[at + 3], buttons=data[at + 4],
                ghost=struct.unpack_from("<H", data, at + 10)[0], x=data[partner + 2] * 256 + data[partner + 4],
                y=struct.unpack_from("b", data, partner + 3)[0] * 256 + data[partner + 5], suit=data[partner + 15],
                power=data[partner + 20], tail_attack=data[partner + 27])


def projectile_metadata(cart, slot, replacement=None):
    start, count = (slot * 13, 13) if slot < 8 else (104 + (slot - 8) * 6, 6)
    value, changed = 0, bytearray(cart)
    for i in range(count):
        bit = start + i
        address = 0x1f25 + bit // 8 if bit < 64 else 0x1f2e + (bit - 64) // 4
        mask = 1 << (bit % 8 if bit < 64 else 4 + (bit - 64) % 4)
        if cart[address] & mask: value |= 1 << i
        if replacement is not None:
            changed[address] = changed[address] | mask if replacement & (1 << i) else changed[address] & ~mask
    if replacement is not None:
        return {0x6000 + i: after for i, (before, after) in enumerate(zip(cart, changed)) if before != after}
    width = 5 if slot < 8 else 4
    return value & ((1 << width) - 1), value >> width


def main():
    rom, binary = ROOT / "private/baserom.nes", executable()
    read_rom(rom)
    out = ROOT / "verification/wide-actors"
    out.mkdir(parents=True, exist_ok=True)
    (out / "result.json").unlink(missing_ok=True)

    def run(name, *options):
        result = subprocess.run([str(binary), str(rom), "--no-save", *map(str, options)],
                                cwd=binary.parent, capture_output=True, timeout=180)
        (out / f"{name}.log").write_bytes(result.stdout + result.stderr)
        assert result.returncode == 0, f"{name} failed; see its log"
        assert b"not committed" not in result.stderr, f"Call rejected in {name}"
        failures = re.search(rb"(\d+) failed", result.stdout)
        assert failures and int(failures[1]) == 0, f"A routine did not finish in {name}"

    route = out / "idle.txt"
    route.write_text("12 START\n13 NONE\n68 START\n69 NONE\n328 RIGHT\n329 NONE\n"
                     "345 UP\n346 NONE\n361 A\n362 NONE\n", encoding="ascii")
    initial = out / "initial.cycstate"
    run("initial", "--frames", 450, "--input", route, "--aspect", "native",
        "--save-state", f"449:{initial}")
    cases = (("native", "native", "1280x720", 256, 1), ("wide", "fit", "1280x720", 426, 2),
             ("21-9", "fit", "1680x720", 560, 3), ("ultrawide", "fit", "3840x1080", 854, 5))
    counts = {}
    chest_bits = None
    for name, aspect, resolution, width, expected in cases:
        memory = out / f"{name}.bin"
        run(name, "--load-state", initial, "--frames", 475, "--aspect", aspect,
            "--present-size", resolution, "--present-out", out / f"{name}.png",
            "--frame-log", memory, "--frame-log-frames", "474:474")
        _, ram, cart = next(captures(memory))
        current_chests = bytes(value & 15 for value in cart[0x1f2e:0x1f3e])
        if chest_bits is None: chest_bits = current_chests
        assert current_chests == chest_bits, "The widening changed the chest bits"
        actors = [i for i in range(5) if ram[0x661 + i]]
        assert len(actors) == expected, (name, actors)
        for slot in actors:
            index = ram[0x659 + slot]
            assert index < 48 and ram[0x671 + slot] == cart[0x1b41 + index * 3], "Objeto cargado incorrectamente"
            assert ram[0x651 + slot] == 0, "A visible enemy keeps the NES culling"
        assert struct.unpack_from(">II", (out / f"{name}.png").read_bytes(), 16) == (width, 240)
        counts[width] = len(actors)
    print("Four widths: 1, 2, 3 and 5 active actors, with identity and visibility checked.", flush=True)

    options = ["--load-state", initial, "--frames", 700, "--aspect", "fit", "--present-size", "1280x720"]
    run("attacks", *options, "--hash-out", out / "attacks.hash", "--frame-log", out / "attacks.bin",
        "--frame-log-frames", "450:699", "--save-state", f"625:{out / 'attacks.cycstate'}")
    run("attacks-interpreter", *options, "--interp-only", "--hash-out", out / "attacks-interpreter.hash")
    assert (out / "attacks.hash").read_bytes() == (out / "attacks-interpreter.hash").read_bytes()
    run("attacks-restored", "--load-state", out / "attacks.cycstate", "--frames", 700,
        "--aspect", "fit", "--present-size", "1280x720", "--hash-out", out / "attacks-restored.hash")
    original = (out / "attacks.hash").read_text().splitlines()
    restored = (out / "attacks-restored.hash").read_text().splitlines()
    first = int(restored[0].split()[0])
    assert [line for line in original if int(line.split()[0]) >= first] == restored
    shots = []
    checkpoint_cart = None
    for frame, ram, cart in captures(out / "attacks.bin"):
        assert bytes(value & 15 for value in cart[0x1f2e:0x1f3e]) == chest_bits
        if frame == 625: checkpoint_cart = cart
        for slot in range(8):
            high, tag = projectile_metadata(cart, slot)
            if cart[0x1fc6 + slot] == tag == 5 and high < 16:
                shots.append((frame, ram[0x5c9 + slot] + high * 256))
    assert any(x >= 256 for _, x in shots) and any(x < 256 for _, x in shots)
    assert all(abs(b[1] - a[1]) <= 4 for a, b in zip(shots, shots[1:]) if b[0] == a[0] + 1)
    print("Piranha attack crosses 256 without vanishing; interpreter and save/load match.", flush=True)

    # Both positions share the same low X byte. Cannonballs use a separate collision routine.
    for projectile, kind in (("piranha", 5), ("cannonball", 11)):
        for distance, world_high in (("distant", 1), ("near", 0)):
            name = f"{projectile}-{distance}-hit"
            controls = out / f"{name}.txt"
            patches = projectile_metadata(checkpoint_cart, 3, world_high | (kind << 5))
            controls.write_text("626 HOLD 05CC 18\n626 HOLD 05C2 90\n626 HOLD 7FD8 01\n"
                                f"626 HOLD 7FC9 {kind:02X}\n" +
                                "".join(f"626 HOLD {address:04X} {value:02X}\n" for address, value in patches.items()),
                                encoding="ascii")
            run(name, "--load-state", out / "attacks.cycstate", "--frames", 635, "--input", controls,
                "--aspect", "fit", "--present-size", "1280x720", "--frame-log", out / f"{name}.bin",
                "--frame-log-frames", "634:634")
            _, ram, _ = next(captures(out / f"{name}.bin"))
            assert bool(ram[0xf1]) == (distance == "near"), f"Wrong collision in {name}"

    # Assisted QA: both emitters are placed outside the NES frame in the same room.
    for name, kind in (("bullet", 0xbc), ("cannonball", 0xc2)):
        controls = out / f"{name}.txt"
        controls.write_text(f"450 HOLD 7B44 {kind:02X}\n450 HOLD 7B45 17\n450 HOLD 7B46 19\n", encoding="ascii")
        run(name, "--load-state", initial, "--frames", 650, "--input", controls,
            "--aspect", "fit", "--present-size", "1280x720", "--frame-log", out / f"{name}.bin",
            "--frame-log-frames", "450:649", "--present-out", out / f"{name}.png")
        fired = smoke_anchored = False
        for _, ram, cart in captures(out / f"{name}.bin"):
            if name == "bullet":
                fired |= any(ram[0x661 + i] and ram[0x671 + i] == 0x78 and
                             ram[0x76 + i] * 256 + ram[0x91 + i] >= 256 for i in range(8))
            else:
                fired |= any(cart[0x1fc6 + i] == 11 and projectile_metadata(cart, i)[0] < 16 and
                             projectile_metadata(cart, i)[0] * 256 + ram[0x5c9 + i] >= 256 for i in range(8))
            mode = cart[0x1f9a]
            if mode >= 3:  # The cannon smoke's world position travels with the poof slot.
                x = (mode - 4) * 256 + cart[0x1fa3]
                y = cart[0x1fa6] * 256 + cart[0x1fa9]
                smoke_anchored |= abs(x - 0x170) <= 16 and abs(y - 0x190) <= 16
        assert fired, f"{name} did not fire in the widescreen margin"
        assert smoke_anchored, f"{name} smoke does not originate at the cannon"
    print("Near/far collisions, cannon launches, and world-space smoke checked (assisted fixtures).", flush=True)
    fire_route = out / "fire-start.txt"
    fire_route.write_text(route.read_text().replace("69 NONE\n", "69 NONE\n69 HOLD 0746 02\n"), encoding="ascii")
    fire_state = out / "fire-start.cycstate"
    run("fire-start", "--frames", 450, "--input", fire_route, "--aspect", "native",
        "--save-state", f"449:{fire_state}")
    controls = out / "player-fire.txt"
    controls.write_text("450 HOLD 0012 03\n450 HOLD 00FD 70\n450 HOLD 0075 04\n450 HOLD 0090 60\n"
                        "450 HOLD 0087 01\n450 HOLD 00A2 70\n450 HOLD 0553 FF\n"
                        "450 NONE\n452 B\n453 NONE\n", encoding="ascii")
    run("player-fire", "--load-state", fire_state, "--frames", 525, "--input", controls,
        "--aspect", "fit", "--present-size", "1280x720", "--frame-log", out / "player-fire.bin",
        "--frame-log-frames", "450:524", "--present-out", out / "player-fire.png")
    player_outside = False
    for _, ram, cart in captures(out / "player-fire.bin"):
        camera = ram[0x12] * 256 + ram[0xfd]
        player_outside |= any(cart[0x1ce1 + i] and projectile_metadata(cart, i + 8)[1] == cart[0x1ce1 + i] and
                              projectile_metadata(cart, i + 8)[0] * 256 + cart[0x1ce5 + i] >= camera + 256 for i in range(2))
    assert player_outside, "Mario's shots are still limited to the NES frame"
    print("Mario's fire also crosses the old edge (position and suit assisted for QA).", flush=True)

    shell = ("450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n450 POKE 0674 6D\n"
             "450 POKE 0664 05\n450 POKE 0079 00\n450 POKE 0094 F8\n450 POKE 008B 01\n"
             "450 POKE 00A6 90\n450 POKE 00C1 30\n450 POKE 0675 72\n450 POKE 0665 02\n"
             "450 POKE 007A 01\n450 POKE 0095 10\n450 POKE 008C 01\n450 POKE 00A7 90\n"
             "450 POKE 00C2 00\n450 POKE 065C-065D FF\n450 HOLD 0553 FF\n")
    def fixture(name, text, frames=475, state=initial, extra=()):
        controls = out / f"{name}.txt"
        controls.write_text(text, encoding="ascii")
        run(name, "--load-state", state, "--frames", frames, "--input", controls,
            "--aspect", "fit", "--present-size", "1680x720", "--present-out", out / f"{name}.png",
            "--frame-log", out / f"{name}.bin", "--frame-log-frames", f"450:{frames - 1}", *extra)
        return list(captures(out / f"{name}.bin"))

    near = fixture("shell-near", shell)
    assert any(ram[0x665] == 6 for _, ram, _ in near), "The shell does not hit across 256"
    far = fixture("shell-far", shell + "450 POKE 007A 02\n")
    assert all(ram[0x665] == 2 for _, ram, _ in far), "The shell hits a page away"
    wall = shell.replace("0094 F8", "0094 E0") + "450 POKE 0665 00\n450 POKE 6340 67\n"
    broken = fixture("shell-wall", wall)
    assert broken[0][2][0x340] == 0x67 and broken[-1][2][0x340] == 0x80, "It does not break the brick at the NES edge"
    retained = fixture("actor-retained", "450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n"
        "450 POKE 0674 72\n450 POKE 0664 02\n450 POKE 065C 02\n450 HOLD 0079 01\n"
        "450 HOLD 0094 90\n450 HOLD 008B 00\n450 HOLD 00A6 D8\n450 HOLD 0553 FF\n", frames=500)
    assert all(ram[0x664] == 2 and ram[0x65c] == 2 for _, ram, _ in retained), "A visible enemy restarts"
    falling = ("450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n450 UNHOLD 7B12\n"
        "450 POKE 7B12 80\n450 POKE 7B47 72\n450 POKE 7B48 19\n450 POKE 7B49 19\n"
        "450 POKE 0674 72\n450 POKE 0664 02\n450 POKE 065C 02\n450 POKE 0079 01\n"
        "450 POKE 0094 90\n450 POKE 008B 01\n450 POKE 00A6 F0\n450 POKE 00D3 40\n450 HOLD 0553 FF\n")
    dormant = fixture("actor-fallen", falling, frames=500)
    assert all(not any(ram[0x661 + i] and ram[0x659 + i] == 2 for i in range(5))
               and cart[0x1b12] & 0xc0 == 0xc0 for frame, ram, cart in dormant if frame >= 460), "It respawns when falling inside the widescreen view"
    returned = fixture("actor-returned", falling + "500 POKE 0012 03\n500 POKE 00FD 20\n"
        "500 POKE 0075 03\n500 POKE 0090 A0\n510 POKE 0012 00\n510 POKE 00FD 00\n"
        "510 POKE 0075 00\n510 POKE 0090 80\n", frames=535)
    assert any(ram[0x661 + i] and ram[0x659 + i] == 2 for frame, ram, _ in returned if frame >= 515
               for i in range(5)), "It does not reactivate after leaving the area and coming back"
    print("Shells: hit, real distance and brick at 256; visible enemy kept (assisted QA).", flush=True)

    # With all five slots taken, a Goomba whose origin (X 400) is on screen must not pop in when one frees.
    crowded = fixture("actor-crowded", "450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n450 UNHOLD 7B12\n"
        "450 POKE 7B12 00\n450 POKE 7B47 72\n450 POKE 7B48 19\n450 POKE 7B49 18\n450 POKE 0671-0675 72\n"
        "450 POKE 0659-065D FF\n450 POKE 0076-007A 01\n450 POKE 0091-0095 40\n450 POKE 0088-008C 01\n"
        "450 POKE 00A3-00A7 80\n450 HOLD 0661-0665 02\n470 UNHOLD 0661-0665\n470 POKE 0665 00\n", frames=500)
    assert all(not any(ram[0x661 + i] and ram[0x659 + i] == 2 for i in range(5)) for _, ram, _ in crowded), \
        "An enemy pops in on screen when a slot frees"
    assert crowded[-1][2][0x1b12] & 0xc0 == 0xc0, "The skipped enemy is not dormant until it leaves the view"
    print("Crowded slots: an enemy whose origin is on screen waits instead of popping in (assisted QA).", flush=True)

    # A Fire Snake 252 pixels to Mario's right shares the low X byte of one beside him.
    snake = ("450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n450 POKE 0674 59\n450 POKE 0664 01\n"
             "450 POKE 065C FF\n450 POKE 008B 01\n450 POKE 00A6 80\n450 POKE 0079 {:02X}\n450 POKE 0094 {:02X}\n")
    burned = fixture("snake-near", snake.format(0x00, 0x1c), frames=490)
    assert any(ram[0xf1] for _, ram, _ in burned), "The Fire Snake beside Mario does not hurt him"
    distant = fixture("snake-far", snake.format(0x01, 0x14), frames=490)
    assert not any(ram[0xf1] for _, ram, _ in distant), "A Fire Snake 252 pixels away hurts Mario"
    print("Fire Snake: its tail hurts at the real distance, not through the 256 wrap (assisted QA).", flush=True)

    # The Lava Lotus fills its fireball slots with its own loop, past projectile_origin's hook.
    lotus = snake.format(0x01, 0x4a).replace("0674 59", "0674 67")
    fired = [high * 256 + ram[0x5c9 + slot] for frame, ram, cart in fixture("lotus-far", lotus, frames=620)
             for slot in range(8) if cart[0x1fc6 + slot] == 0x0f
             for high in [projectile_metadata(cart, slot)[0]] if high < 16]
    assert fired and all(abs(x - 330) < 32 for x in fired), "Lava Lotus fireballs start 256 pixels away"
    print("Lava Lotus: its fireballs start at the lotus beyond the NES screen (assisted QA).", flush=True)

    # A rotating ball platform ($92) past the NES screen shows its seven balls and carries only a player
    # beside it, not one whose eight-bit X matches 256 pixels away. Mario drops from above at X $60.
    platform = ("450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n450 POKE 0674 92\n450 POKE 0664 01\n"
                "450 POKE 065C FF\n450 POKE 008B 01\n450 POKE 00A6 80\n450 POKE 0079 {:02X}\n450 POKE 0094 64\n"
                "455 POKE 0075 00\n455 POKE 0090 60\n455 POKE 0087 01\n455 POKE 00A2 10\n455 POKE 00CF 00\n")
    carried = fixture("platform-near", platform.format(0), frames=520)
    assert any(ram[0x87] * 256 + ram[0xa2] < 340 for frame, ram, _ in carried if frame > 482), "The platform does not carry Mario"
    ghost = fixture("platform-far", platform.format(1), frames=520)
    assert all(ram[0x87] * 256 + ram[0xa2] == 384 for frame, ram, _ in ghost if frame >= 490), "A platform 256 pixels away carries Mario"
    balls = sum(ghost[-1][1][0x200 + i * 4] < 0xf0 and ghost[-1][1][0x201 + i * 4] == 0xed for i in range(64))
    assert balls == 7, f"{balls} of the platform's 7 balls show past the NES screen"
    print("Rotating platform: every ball shows in the wide view and only the real one carries Mario (assisted QA).", flush=True)

    # Co-op: controller 2 runs the partner through the ROM's own player and object code.
    stomp = "450 2:RIGHT\n530 2:RIGHT+A\n544 2:RIGHT\n"
    stomped = fixture("coop-stomp", stomp, frames=600, extra=("--coop", "--hash-out", out / "coop-stomp.hash"))
    fixture("coop-stomp-interpreter", stomp, frames=600,
            extra=("--coop", "--interp-only", "--hash-out", out / "coop-stomp-interpreter.hash"))
    assert (out / "coop-stomp.hash").read_bytes() == (out / "coop-stomp-interpreter.hash").read_bytes()
    final = stomped[-1][1]
    assert final[0x665] != 2 and final[0x715:0x718] != bytes(3), "The partner does not stomp the Goomba"
    assert all(ram[0x75] * 256 + ram[0x90] == 24 for _, ram, _ in stomped), "Controller 2 moved player 1"
    # Player 1 walks into the Goomba: the partner takes the lead instead of ending the level.
    takeover = fixture("coop-takeover", "450 1:RIGHT\n", frames=660, extra=("--coop",))
    assert all(not ram[0xf1] and not ram[0x14] for _, ram, _ in takeover), "The leader's death ended the level"
    assert not any(ram[0x4f4] & 1 for _, ram, _ in takeover), "The death music played with the partner alive"
    # Player 2 then loses the level as the lead (time up): on the map, player 1 leads again with controller 1.
    mapped = fixture("coop-map-controls", "450 1:RIGHT\n600 1:NONE\n600 POKE 05EE 00\n600 POKE 05EF 00\n"
                     "600 POKE 05F0 01\n1100 1:RIGHT\n1140 1:NONE\n", frames=1200,
                     extra=("--coop", "--save-state", f"640:{out / 'coop-map-level.cycstate'}",
                            "--save-state", f"1199:{out / 'coop-map-controls.cycstate'}"))
    on_map = {frame: ram for frame, ram, _ in mapped}
    assert coop_state(out / "coop-map-level.cycstate")["partner_is_p1"], "Player 2 did not become the leader"
    assert not coop_state(out / "coop-map-controls.cycstate")["partner_is_p1"], "Player 1 does not get the controller back on the map"
    assert on_map[1099][0x70a] == 0 and on_map[1199][0x79] > on_map[1099][0x79], "Controller 1 does not move the player on the map"
    print("Co-op: partner stomp, separate controllers, takeover when the leader dies, and the interpreter matches.", flush=True)

    # Both players running through 1-1's enemies overran the NES's frame: about one logic frame in three
    # was skipped. Level_NoStopCnt ($565) advances once per logic frame; a longer stall is a pause or event.
    running = "450 HOLD 0553 FF\n" + "".join(f"{f} 1:RIGHT+B\n{f} 2:RIGHT+B\n{f + 34} 1:RIGHT+B+A\n{f + 34} 2:RIGHT+B+A\n"
                                              for f in range(450, 1250, 50))
    busy = fixture("coop-slowdown", running, frames=1250, extra=("--coop",))
    stalls = [frame for (frame, ram, _), (_, before, _) in zip(busy[1:], busy)
              if 0 < ram[0x70a] < 15 and ram[0x565] == before[0x565]]
    runs = []
    for frame in stalls:
        if runs and frame == runs[-1][-1] + 1: runs[-1].append(frame)
        else: runs.append([frame])
    slowdown = sum(len(run) for run in runs if len(run) < 4)
    assert slowdown <= 10, f"Co-op slows down: {slowdown} frames without logic"
    print(f"Co-op without slowdown with extra scanlines: {slowdown} frames without logic in 800.", flush=True)

    # As in Super Mario Bros. Wonder: a ghost the lead touches, a bubble back to the lead, shared dangers.
    def coop_states(name, text, frames, checkpoints, pokes="", state=initial):
        saves = [arg for frame in checkpoints for arg in ("--save-state", f"{frame}:{out / f'{name}-{frame}.cycstate'}")]
        fixture(name, text + pokes, frames=frames, state=state, extra=("--coop", *saves))
        return {frame: coop_state(out / f"{name}-{frame}.cycstate") for frame in checkpoints}
    revive = coop_states("coop-ghost", "450 1:RIGHT\n450 2:NONE\n580 2:RIGHT\n604 2:RIGHT+A\n630 2:RIGHT\n680 2:NONE\n",
                         760, (600, 740))
    assert revive[600]["ghost"] and revive[600]["partner_is_p1"], "Player 1 did not become a ghost"
    assert revive[740]["present"] and not revive[740]["ghost"] and not revive[740]["bubble"], "Touching the ghost does not revive it"
    behind = coop_states("coop-bubble", "450 1:RIGHT+B\n480 1:RIGHT+B+A\n505 1:RIGHT+B\n560 1:RIGHT+B+A\n"
                         "580 1:RIGHT+B\n640 1:NONE\n450 2:NONE\n", 760, (620, 740), pokes="450 HOLD 0553 FF\n")
    assert behind[620]["bubble"] and not behind[620]["partner_is_p1"], "The partner left behind is not in a bubble"
    assert behind[740]["present"] and not behind[740]["bubble"], "The bubble does not reach the leader"
    shot = coop_states("coop-fireball", "450 1:NONE\n450 2:RIGHT\n530 2:RIGHT+A\n544 2:RIGHT\n640 2:NONE\n",
                       900, (840, 899), pokes="450 HOLD 0553 FF\n")
    assert not shot[840]["ghost"] and shot[899]["ghost"] and not shot[899]["partner_is_p1"], "The piranha's fire does not hit the partner"
    print("Wonder-style co-op: ghost revived by touch, bubble back, and enemy fire hits both.", flush=True)

    # The partner, small, hits a ? block made a flower block, with the Goombas removed: the block
    # bounces, and a mushroom comes out for each player, each taking its own.
    frames = fixture("coop-block", "450 POKE 616C 60\n450 POKE 0663 00\n450 POKE 0665 00\n"
                     "450 2:RIGHT\n560 2:RIGHT+A\n580 2:NONE\n", frames=800,
                     extra=("--coop", "--save-state", f"799:{out / 'coop-block.cycstate'}"))
    assert frames[-1][2][0x16c] == 0x5f, "The block the partner hit disappeared"
    assert any(sum(ram[0x661 + i] and ram[0x671 + i] == 0x0d for i in range(6)) == 2 for _, ram, _ in frames), \
        "No mushroom came out for each player"
    assert frames[-1][1][0xed] == 1 and coop_state(out / "coop-block.cycstate")["suit"] == 1, \
        "Not every player collected their mushroom"
    # Player 1 is big: the small partner's hit on a leaf block gives a leaf for each, and the partner's
    # own leaf makes it Raccoon straight away. Alone, a small player's flower still only makes it Super.
    frames = fixture("coop-leaf", "450 POKE 616C 61\n450 POKE 00ED 01\n450 POKE 0663 00\n450 POKE 0665 00\n"
                     "450 2:RIGHT\n560 2:RIGHT+A\n580 2:NONE\n", frames=900,
                     extra=("--coop", "--save-state", f"899:{out / 'coop-leaf.cycstate'}"))
    assert any(sum(ram[0x661 + i] and ram[0x671 + i] == 0x1e for i in range(6)) == 2 for _, ram, _ in frames), \
        "No leaf came out for each player"
    assert coop_state(out / "coop-leaf.cycstate")["suit"] == 3, "The small partner did not turn raccoon with their leaf"
    flower = ("450 POKE 0661-0668 00\n450 2:RIGHT\n480 2:NONE\n480 POKE 0671 19\n480 POKE 0659 FF\n480 POKE 0076 00\n"
              "480 POKE 0091 18\n480 POKE 0088 00\n480 POKE 00A3 80\n480 POKE 0661 02\n")
    for name, extra, suit in (("coop-flower", ("--coop",), 2), ("solo-flower", (), 1)):
        suits = {ram[0xed] for _, ram, _ in fixture(name, flower, frames=560, extra=extra)}
        assert suits == {0, suit}, f"Small player's flower in {name}: suits {sorted(suits)}"
    # Player 1 falls at the start while the partner stands near the widened screen's far side:
    # the camera pans to the new lead without skipping the columns SMB3 draws as it scrolls.
    pan = fixture("coop-camera", "450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n450 1:NONE\n450 2:RIGHT+B\n"
                  "580 2:NONE\n640 POKE 0671 72\n640 POKE 0659 FF\n640 POKE 0076 00\n640 POKE 0091 20\n"
                  "640 POKE 0088 01\n640 POKE 00A3 80\n640 POKE 0661 02\n", frames=720, extra=("--coop",))
    cameras = [ram[0x12] * 256 + ram[0xfd] for _, ram, _ in pan]
    final = pan[-1][1][0x75] * 256 + pan[-1][1][0x90]
    assert max(b - a for a, b in zip(cameras, cameras[1:])) == 4 and final - cameras[-1] == 128, \
        "The camera jumps or does not reach the new leader"
    print("Co-op: the partner hits blocks, one power-up each, flower or leaf if either is big, "
          "and the camera travels to the new leader.", flush=True)

    # Player 1 runs off from the Raccoon partner of coop-leaf: the screen's edge does not crush it, so the bubble brings
    # it back in its suit. Player 1 then flies up: the partner left below the screen floats back too, without dying.
    dragged = coop_states("coop-dragged", "900 POKE 0075 01\n900 POKE 0090 A0\n900 POKE 0087 01\n900 POKE 00A2 40\n"
                          "900 POKE 0012 01\n900 POKE 00FD 28\n900 HOLD 0553 FF\n905 1:RIGHT+B\n1100 1:NONE\n", 1100,
                          (1000, 1099), state=out / "coop-leaf.cycstate")
    assert dragged[1000]["bubble"] and dragged[1099]["present"] and not dragged[1099]["bubble"], "The player left behind did not return in a bubble"
    assert dragged[1000]["suit"] == dragged[1099]["suit"] == 3, "The dragged partner lost their suit"
    flight = "450 POKE 00ED 03\n450 HOLD 056E FF\n450 HOLD 0553 FF\n450 2:NONE\n" + "".join(
        f"{frame} 1:A\n{frame + 4} 1:NONE\n" for frame in range(452, 560, 8))
    left_below = coop_states("coop-below", flight, 560, range(500, 560, 4))
    assert any(state["bubble"] for state in left_below.values()) and not any(state["ghost"] for state in left_below.values()), \
        "The partner below the screen died instead of floating back in a bubble"
    # A log moves under player 1, and the partner's bubble pops on it: the log carries both, as PlayerPlatform_Collide
    # now runs for each player. Before, it took turns with the nearer one and both fell.
    log = ("450 POKE 0661-0668 00\n450 HOLD 7B10-7B3F 80\n450 POKE 0671 37\n450 POKE 0659 FF\n450 POKE 0076 01\n"
           "450 POKE 0091 80\n450 POKE 0088 01\n450 POKE 00A3 30\n450 POKE 0661 01\n451 POKE 0075 01\n451 POKE 0090 88\n"
           "451 POKE 0087 01\n451 POKE 00A2 11\n451 POKE 00CF 00\n451 POKE 0012 01\n451 POKE 00FD 10\n")
    riders = coop_states("coop-log", log, 700, (520, 600, 699))
    frames = list(captures(out / "coop-log.bin"))
    assert all(ram[0x87] * 256 + ram[0xa2] == 0x110 for frame, ram, _ in frames if frame > 455), "The log dropped player 1"
    assert all(state["present"] and not state["bubble"] and state["y"] == 0x110 for state in riders.values()), \
        "The log does not carry the partner"
    # The ROM counts down Player_TailAttack and Player_PMeterCnt for the player in RAM: the partner's own count down
    # too, so a Raccoon partner's tail attack ends and its power meter fills as it runs.
    counted = coop_states("coop-counters", "900 2:LEFT+B\n902 2:LEFT\n910 2:LEFT+B\n980 2:NONE\n", 980, (903, 975),
                          state=out / "coop-leaf.cycstate")
    assert counted[903]["tail_attack"] and not counted[975]["tail_attack"], "The partner's tail attack does not end"
    assert counted[975]["power"] > 1, "The partner's P-meter does not fill"
    # A Leaf used from the map's inventory powers up both players.
    item = out / "coop-map-item.txt"
    item.write_text("12 START\n13 NONE\n68 START\n69 NONE\n340 POKE 7D80 03\n360 B\n361 NONE\n420 A\n421 NONE\n",
                    encoding="ascii")
    run("coop-map-item", "--coop", "--frames", 520, "--input", item, "--save-state", f"519:{out / 'coop-map-item.cycstate'}")
    assert coop_state(out / "coop-map-item.cycstate")["suit"] == 3, "The inventory leaf did not reach player 2"
    print("Co-op: the partner dragged by the screen returns in a bubble with their suit, a log carries both "
          "and a map item is for both.", flush=True)

    for number, map_y, tileset in ((3, 0x20, 1), (4, 0x40, 4)):
        controls = out / f"level-{number}.txt"
        controls.write_text(f"12 START\n13 NONE\n68 START\n69 NONE\n328 POKE 0079 A0\n"
                            f"328 POKE 0075 {map_y:02X}\n345 A\n346 NONE\n", encoding="ascii")
        state = out / f"level-{number}.cycstate"
        run(f"level-{number}", "--frames", 450, "--input", controls, "--aspect", "native",
            "--save-state", f"449:{state}", "--frame-log", out / f"level-{number}.bin",
            "--frame-log-frames", "449:449")
        assert next(captures(out / f"level-{number}.bin"))[1][0x70a] == tileset
        moves = "450 RIGHT+B\n480 RIGHT+B+A\n496 RIGHT+B\n540 RIGHT+B+A\n556 RIGHT+B\n600 NONE\n"
        fixture(f"level-{number}-native", moves, frames=650, state=state,
                extra=("--hash-out", out / f"level-{number}.hash"))
        fixture(f"level-{number}-interpreter", moves, frames=650, state=state,
                extra=("--interp-only", "--hash-out", out / f"level-{number}-interpreter.hash"))
        assert (out / f"level-{number}.hash").read_bytes() == (out / f"level-{number}-interpreter.hash").read_bytes()
    auto = fixture("autoscroll-edge", "450 POKE 0075 00\n450 POKE 0090 F0\n450 HOLD 0087 01\n"
        "450 HOLD 00A2 00\n450 POKE 00BD 28\n450 HOLD 0553 FF\n450 RIGHT+B\n",
        frames=480, state=out / "level-4.cycstate")
    assert auto[-1][1][0x75] * 256 + auto[-1][1][0x90] > 300
    assert all(ram[0xbd] == 40 and not ram[0xf1] for _, ram, _ in auto), "NES barrier in the autoscroll"
    print("1-3 and 1-4: native and interpreter match; autoscroll passes the old limit without stopping.", flush=True)
    report = dict(result="passed", actor_counts=counts, enemy_projectiles_cross_native_edge=True,
                  native_interpreter_match=True, save_load_continuation=True, collision_distance_guard=True,
                  cannons=2, player_projectiles_cross_native_edge=True, chest_flags_preserved=True,
                  shell_collision_and_bricks=True, coop_partner_and_takeover=True,
                  coop_ghost_bubble_and_projectiles=True, coop_block_power_up_each=True, coop_big_power_up_for_small=True, coop_camera_pan=True,
                  coop_dragged_partner_keeps_suit=True, coop_log_carries_both=True, coop_map_item_for_both=True,
                  coop_partner_counters=True,
                  visible_actor_retained=True, fallen_actor_waits_for_reentry=True,
                  levels_1_3_and_1_4_execution_match=True, autoscroll_boundary_expanded=True,
                  complete_campaign_playthrough=False,
                  executable_sha256=hashlib.sha256(binary.read_bytes()).hexdigest())
    (out / "result.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
