#!/usr/bin/env python3
"""Co-op with player 1 on the keyboard and a single controller: the controller moves player 2.
Opens a hidden window with a virtual controller; requires the PRG0 ROM."""
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time

from smb3 import ROOT, executable, read_rom
from verify_widescreen import coop_state


def main():
    rom, binary = ROOT / "private/baserom.nes", executable()
    read_rom(rom)
    with tempfile.TemporaryDirectory() as temporary:
        work = Path(temporary)
        # The window writes saves and diagnostics beside the executable, so run a copy.
        # shortcut: copies only the executable and links its data (Linux build); copy the DLLs to run it on Windows.
        game = work / binary.name
        shutil.copy(binary, game)
        for name in ("assets", "resource_packs"):
            if (binary.parent / name).exists():
                (work / name).symlink_to(binary.parent / name)
        config = work / "config.ini"
        config.write_text("[Launcher]\nSkipLauncher = 1\n[Input]\nPlayer1Source = 1\nPlayer2Source = 2\n")
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        # Only the virtual controller (no vendor or product id) counts, not the pads on this computer.
        environment = dict(os.environ, SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT="0x0000/0x0000")
        with open(work / "output.txt", "w") as log:
            process = subprocess.Popen([str(game), str(rom), "--hidden", "--tcp", str(port), "--config", str(config),
                                        "--skip-selection", "--partner", "luigi", "--no-save"],
                                       cwd=work, env=environment, stdout=log, stderr=subprocess.STDOUT)
        try:
            guid = check(work, port)
        finally:
            try:
                process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
        saved = config.read_text()
        assert "Player2Device = \n" in saved, "config.ini saved the controller that co-op gave player 2"
        assert f"Player1Device = {guid}\n" in saved, "config.ini did not save the controller chosen in Controls"
        assert "Player2Source = 1\n" in saved and "[Keyboard.Player2]\na = Z\n" in saved, \
            "Player 2 moved to the keyboard got no keys"
    print("Co-op with keyboard and one controller: in a one-player game, Select on the controller brings in player 2; the controller moves player 2, not player 1, on the map and in 1-1; "
          "the controller chosen in Controls goes to player 1 and stays in config.ini; player 2 on the keyboard gets keys.")


def check(work, port):
    for _ in range(100):
        try:
            connection = socket.create_connection(("127.0.0.1", port))
            break
        except OSError:
            time.sleep(0.1)
    else:
        raise RuntimeError(f"The game did not open the TCP port; see {work / 'output.txt'}")
    reader = connection.makefile("r")

    def command(**line):
        connection.sendall((json.dumps(line) + "\n").encode())
        return json.loads(reader.readline())

    def wait(frames):
        end, deadline = command(cmd="ping")["frame"] + frames, time.time() + 30
        while command(cmd="ping")["frame"] < end:
            assert time.time() < deadline, "The game stopped advancing"
            time.sleep(0.02)

    def ram(address):
        return int(command(cmd="read_ram", addr=address, len=1)["hex"], 16)

    def on_map():
        return ram(0x101) != 0x20 and not ram(0x70a) and ram(0x729) == 0x0d

    def in_level():  # As practice_in_level() in src/remaster.cpp
        return ram(0x101) != 0x20 and 0 < ram(0x70a) < 15 and ram(0xeb)

    def partner():
        path = work / "coop.cycstate"
        command(cmd="save_state", path=str(path))
        wait(2)
        return coop_state(path)

    def lead_x():
        return ram(0x75) * 256 + ram(0x90)

    def hold(device, name, frames):
        command(cmd=device, **({"buttons": name} if device == "pad" else {"name": name}), frames=frames)

    wait(30)
    for _ in range(40):  # START through the title to the map
        if on_map():
            break
        hold("key", "Return", 3)
        wait(50)
    assert on_map(), "Did not reach the World 1 map"
    wait(120)
    hold("pad", "dpdown", 1)  # Attaches the virtual controller.
    wait(30)
    assert len(command(cmd="state")["pads"]) == 1, "There must be a single controller"
    # A one-player game: player 2 drops in with Select on the controller, as in Wonder.
    assert not partner()["enabled"], "Player 2 was already in a one-player game"
    hold("pad", "back", 3)
    wait(30)
    assert partner()["enabled"], "Select on the controller did not bring in player 2"
    map_x = ram(0x79)  # World_Map_X
    hold("pad", "dpright", 40)
    wait(80)
    assert ram(0x79) == map_x, "The controller moved player 1 on the map"
    hold("key", "Right", 10)
    wait(80)
    assert ram(0x79) != map_x, "The keyboard did not move player 1 on the map"
    hold("key", "Up", 10)  # 1-1 is above the first junction.
    wait(80)
    hold("key", "Z", 5)
    for _ in range(60):
        if in_level():
            break
        wait(10)
    assert in_level(), "Did not enter 1-1"
    # Right after the start: some seconds later the first Goomba reaches the idle players.
    wait(30)
    before, start = partner(), lead_x()
    hold("pad", "dpright", 60)
    wait(40)
    during = partner()
    assert during["buttons"] & 1 and not during["partner_is_p1"], "The partner does not get Right from the controller"
    assert during["present"] and during["x"] > before["x"] + 8, "The controller did not move the partner"
    assert lead_x() == start, "The controller moved player 1 in 1-1"
    wait(30)
    hold("key", "Right", 20)
    wait(20)
    assert lead_x() > start + 8, "The keyboard did not move player 1 in 1-1"

    def press(key):
        hold("key", key, 2)
        time.sleep(0.3)  # Menus pause the game: wait in time, not frames.

    # Pause, Settings, Controls (fifth row), the controller row: controller 1 for player 1. Then
    # the player 2 tab and its input, from controller to none to keyboard. Backspace goes back to
    # Settings, the pause menu and the game (a TCP-held Escape would also reach NESRecomp's menu
    # shortcut, which a real key does not: src/window.cpp).
    for key in ("Escape", "Down", "Return", "Down", "Down", "Down", "Down", "Return", "Up", "Right",
                "Up", "Up", "Right", "Down", "Right", "Right", "Backspace", "Backspace", "Backspace"):
        press(key)
    start = lead_x()
    hold("pad", "dpleft", 30)  # Away from the Goomba coming from the right.
    wait(20)
    assert not partner()["buttons"] and lead_x() < start - 4, "The controller chosen in Controls did not go to player 1"
    guid = command(cmd="state")["pads"][0]["guid"]
    command(cmd="quit")
    return guid


if __name__ == "__main__":
    main()
