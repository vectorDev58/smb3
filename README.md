# SMB3 Remastered PC

An experimental PC build for the original **Super Mario Bros. 3**, with widescreen, a remastered presentation, and keyboard and controller support. It runs the original campaign and alternating two-player mode using your own NES ROM.

I started this project because I wanted to play a remastered version of Mario 3 on a modern screen. It's a free, unofficial fan tribute to a game I love, made independently of Nintendo and with respect for the people who created the original. Contributions at any level are welcome.

## Download and play

1. Download the package for your system from **Releases**: `smb3-pc-windows-x86_64.zip` for Windows or `smb3-pc-linux-x86_64.tar.gz` for Linux.
2. Extract it into any folder you can write to.
3. Open `smb3.exe` on Windows, or `smb3` on Linux.
4. Select your **Super Mario Bros. 3 (USA)** ROM when the game asks for it.

There is nothing else to install. SDL and the Visual C++ runtime are built into the executable. The Linux package needs a desktop session and a distribution from 2024 or newer, such as Ubuntu 24.04 or Linux Mint 22.

> **[Full experience](https://smb3-a.vectordev.workers.dev/)**: Place it next to the executable before the first launch and the game installs it by itself. Without it the game plays with the ROM's own art.

Windows Defender or SmartScreen may block `smb3.exe` or report a generic detection such as `Behavior:Win32/DefenseEvasion.A!ml`. These generic detections react to a new executable without a code signature; they are false positives. The GitHub Actions workflow builds each release package from this source. Download it only from **Releases**. In PowerShell, `Get-FileHash smb3-pc-windows-x86_64.zip` must print the SHA-256 that the release page shows next to the file. If it matches, restore the game from **Windows Security → Virus & threat protection → Protection history**.

### If the game runs slowly

The standard build emulates the NES in software and needs about 10 ms of CPU time per frame on a laptop Ryzen 5 5500U, out of 16.7 ms. If the game runs in slow motion or stutters on a laptop, plug in the charger, choose **Best performance** in **Settings → System → Power & battery → Power mode** on Windows (or the performance power profile on Linux), and close other heavy programs. On our test laptop one Windows session ran at about 35 fps; later sessions on the charger skipped fewer than 1 picture in 100, in both Balanced and Best performance.

To report slowness, open `diagnostics.cmd` on Windows or run `./diagnostics.sh` on Linux from the game folder. It starts the game: play for a minute or two, including the part that feels slow, and close it. Attach the archive it leaves in the folder, `smb3-diagnostics.zip` or `smb3-diagnostics.tar.gz`, to your issue. It holds the time each frame took, your OS, CPU, graphics card and driver, refresh rate, power plan and mode, battery state, and display settings. No ROM, save, or file path goes into it.

### Co-op: two players at once

SMB3's own 2-player mode takes turns, and only the battle mini-game is simultaneous. Choose **Co-op** in character selection to play every level together, then choose player 2's character: any of the four except player 1's, Toad and Toadette included when the art ZIP or the resource packs are installed. Each character keeps their own art, poses, and suit colors. Player 1 gets the first controller and player 2 the second. With only one controller and player 1 on **Keyboard + controller**, player 1 plays on the keyboard and player 2 on that controller. To change who plays on what, see **Settings → Controls** below.

Player 2 can also drop in at any time during a one-player game, as in Wonder: they press **Start** or **Select** on their own controller (or their Start or Select key) and appear beside player 1. Pressing anything else on that controller, or plugging it in, shows **2P JOIN** with the button to press in the status bar. With a single controller that player 1 plays on, Start still pauses and Select joins. With the floating HUD each player has their own P-meter, after their initial and lit in their character's color. Continuing a co-op save works the same way: player 2 is not there until they press Start or Select, so nobody drifts along in a bubble without a controller.

It plays like Super Mario Bros. Wonder's co-op. Both players use the game's own rules for running, jumping, power-ups, blocks, enemies, shells, and fireballs, and they pass through each other. The camera follows the leader, who wears a small crown. Enemies and their fireballs, hammers, and boomerangs can hit either player.

- A defeated player becomes a ghost for five seconds. If the leader touches the ghost, that player comes back right there.
- Otherwise, and after falling into a pit, the player floats back to the leader in a bubble. A player the screen leaves behind also returns in a bubble.
- If the leader is defeated while the other player is still in the game, the other player becomes the leader and the camera glides over to them. The level only restarts, and a life is only lost, when both are down.
- A block's power-up comes out twice: one for the player who hit the block and one for the other player, and each player can only take their own. 1-Ups and vines come out once.
- If either player is already big, a block gives its fire flower or leaf instead of a mushroom, and a small player who takes it gets that power straight away.
- If the leader takes a pipe or a door, the other player follows. If the other player takes it or reaches the goal, that player becomes the leader.

The world map, items, lives, and score are shared. Player 1 moves on the world map, even after player 2 led the last level.

Two players and the enemies a wide view keeps active can need more CPU time than the NES has in a frame, and the console would then slow down. In co-op levels the game gives the NES extra blank scanlines before each frame's NMI, as Mesen's overclocking does, so the action keeps full speed. The picture and sound keep their timing. Solo play keeps the console's timing.

### First launch

1. Select your uncompressed **Super Mario Bros. 3 (USA), PRG0** `.nes` file. If your dump is in a ZIP, extract the `.nes` first. The game remembers it.
2. Select the art ZIP, `smb3-pc-assets.zip` (see **Full experience** above), or cancel to play with the ROM's own art. The game installs the ZIP as `assets/` beside the executable and does not ask again. After a cancel it asks again on the next launch.
3. Accept the notice to start the theatrical intro. Enter or Start skips the intro.
4. Choose **Play**. Use left and right to pick a character and up and down to select **1 Player** or **2 Players**. Confirm with Enter or A.
5. Move around the world map and enter a stage with Z or A.

The original game has no save, so the remaster saves your campaign each time you reach the world map. Choose **Continue** on the title screen to resume from there after closing the game, or **New game** to start over. **Title screen** in the pause menu keeps the current session; **Continue** returns to it. Keep the `saves/` folder when updating. If `campaign.cycstate` cannot be loaded, `campaign.progress` resumes at the entrance to your saved world with its cleared stages and both players' lives, suits, items, cards, coins, and scores. Open a compatible older save and return to the map once to create its portable file.

The ROM is the only game file you must supply. The default remastered presentation includes themed backgrounds, layered scenery, animated blocks and coins, translucent water, and input hints that switch between keyboard and Xbox-style controllers. The title menu plays World 1's map theme, and the menus use the map inventory's own sounds to move, confirm and go back. The art ZIP or the resource packs add Toad, Toadette, Luigi's own design, and more artwork.

On Linux the file picker uses Zenity or KDialog, which most desktops include. Without them the game opens its own file browser for the ROM, and the art ZIP is installed from the executable's folder. You can also pass the ROM path directly, for example `./smb3 "/path/to/game.nes"` on Linux or `.\smb3.exe "C:\Games\game.nes"` in PowerShell. When moving to a new release, copy `config.ini`, `rom.cfg`, `saves/`, `assets/`, and `resource_packs/` from your old folder. Save states are tied to a compatible ROM and engine build.

The ROM checker expects 393,232 bytes including the original iNES header. Use this SHA-256 to identify the exact revision if the picker rejects a file.

```text
6ea0777ca520ba7ad7b0ea0f6452140d59aa0b1dffe5045cb1e8020dde10c267
```

### Resource packs: Toad, Toadette, Luigi, and more art

This project follows the rule of Super Mario Bros. Remastered: the repository and the downloads contain only code and artwork made for the project. Nintendo's artwork comes from your ROM. Artwork made by other fans is installed as resource packs. Download each pack from its author and place it in the `resource_packs` folder beside the executable, or install the art ZIP (see **Full experience**). The game creates this folder on first launch and reads the packs when it starts.

| Download from the author | Place in `resource_packs` | Adds |
| --- | --- | --- |
| [SMB3-mastered v0.9](https://gamebanana.com/mods/621828) by RadzPrower | Extract the ZIP. It creates `SMB3-mastered/`. | Remastered skies and hills, animated question blocks, bricks and coins, and the Small, Big and Fire sheets for Toad and Toadette |
| [Expanded SMM2 SMB3 sprites, sheet 143355](https://www.spriters-resource.com/custom_edited/mariocustoms/sheet/143355/) by GlacialSiren484, SuperCoolFernie and PixelMarioXP | The PNG as downloaded, 1961 × 4290 | Every suit for Toad and Toadette, and Luigi's own design during levels |
| [Expanded SMM2 SMB3 sprites, updated sheet](https://www.newgrounds.com/art/view/glacialsiren484/sprite-sheet-expanded-smm2-smb3-sprites-for-mario-luigi-toad-and-toadette) by GlacialSiren484 | The WebP as downloaded, 1961 × 4246 | Character-select and map poses, and jump and flight poses |
| [Controller & Keyboard Icons](https://vryell.itch.io/controller-keyboard-icons) by Vryell | Extract the ZIP. It creates `Controllers and Keyboard/`. | Vryell's keyboard and Xbox button guides in place of the game's own |

Toad and Toadette appear in character selection when the first two packs are installed. The file names can change, because the game recognizes each sheet by its size. Extract ZIP files before starting the game. If a sheet is a different revision, the game keeps the ROM poses for that part. Each pack keeps its author's terms, so every player downloads their own copy. Vryell's terms forbid redistributing the icons.

The game reads `assets/Sprites/` beside the executable before `resource_packs/`. In a source checkout with the packs above in `build/resource_packs/`, `python3 tools/smb3.py assets` saves their art there, already converted, with the packs' credits in `assets/CREDITS.md` and `assets/credits/`. It also writes `dist/smb3-pc-assets.zip`, the art ZIP that the game asks for on its first launch. With that ZIP and the ROM, a player needs no other download. `assets/` and the ZIP are ignored by Git and left out of every package.

The ZIP is for non-commercial use, with its credits page and `credits/` included. SMB3-mastered's files are in it exactly as published (CC BY-NC-ND 4.0 allows sharing them unchanged, with credit and not for profit). Toad, Toadette, Luigi and Mario's atlases are cut from the two expanded sheets. Vryell's button icons are left out, because their terms forbid redistribution: without them the game draws its own keys and buttons.

### Default controls

| Action | Keyboard | Xbox-style controller |
| --- | --- | --- |
| Move and navigate menus | Arrow keys | D-pad or left stick |
| Jump / enter a stage | Z | A |
| Run, fire or open the map inventory | X | X |
| Confirm in menus | Enter | A |
| Pause | Esc or Enter during play | RB or Start |
| Back / resume | Esc or Backspace | B |
| Fullscreen | F11 or Alt+Enter | Configurable |
| Save-state browser / rewind | F7 / F8 | View + left stick click / View + right stick click |
| Take a screenshot | F12 | Configurable |
| Fast-forward while held | Tab | Right trigger |

**Settings → Display** controls the aspect mode and window scale. With VSync on a 60 Hz or 120 Hz display, the game runs at the display's rate, 0.16% slower than an NES, as RetroArch does: otherwise the picture would skip every 10 seconds to catch up. **Settings → Controls** lets you remap the controls for each player, choose who plays on the keyboard (its input row), and choose each player's controller in the **Controller** row: **Auto** or one of those connected, which rumbles when chosen. Giving player 2 the controller player 1 had swaps them. A player moved to the keyboard without keys of their own takes the other player's keys. **Settings → Practice** opens the tools for level selection, powers, and lives.

**Settings → Remastered** works like the visual options of Super Mario Bros. Remastered. **Visual style** switches between the remastered art and the original NES colors and tiles. Both styles keep the widescreen view, the menus, and the save. Shadows, background particles, parallax, the HUD layout, and the star effect (classic or rainbow) each have their own switch. The HUD is **Floating** by default: the status bar's own coins, P-meter, world, lives, score and time float at the top corners without a panel (only the end-of-level cards keep their frames), and the playfield sits on the picture's bottom edge with the level going on above it. Players, enemies and their projectiles stay in view when they go up there, above the original screen's top edge. Its power selector lines the items up along the bottom edge, each in its colors, the highlighted one outlined in white. The NES status bar and its panels split to the screen edges are the other two choices.

### Menu language

English is the default. Open **Settings → System → Language** and use Left or Right to switch between **English** and **Español**. The menus update immediately and the game remembers your choice. To switch back from Spanish, use **Configuración → Sistema → Idioma**. Text rendered by the original campaign uses the ROM's language.

## Project status

The ROM supplies the game logic, stages, music, effects, and base graphics. The runtime reads the original tile patterns and palettes when you start the game and combines them with generated background layers and highlights. The grassland scenery reuses the triangular texture from the ROM. Mario and Luigi are available with these default graphics. Resource packs add alternate backgrounds and character artwork and enable Toad and Toadette with the original gameplay rules.

Local testing covers title and character selection, pause, the route into World 1-1, save and restore, and all eight world maps. Longer recorded runs reached later worlds and the final castle, then lost input synchronization before the ending.

### What still needs polish

- **Campaign verification.** Complete manual playthroughs through the credits, including alternate routes, bonus rooms, airships, bosses, and the ending. Verify transitions and repeated save, load, and rewind across more of the game.
- **Widescreen and visual consistency.** Review auto-scrolling and vertical rooms, camera changes, enemies at the edge of the viewport, and sprite layering. The title screen, Toad houses, map pipes, the king's rooms, the world maps and the bonus games now fill the widescreen view; vertical rooms and the ending still need that pass. Fortress lava uses the pack's animated lava, lights the wall behind it and sends up embers. Fortresses without lava keep the ROM's dark rooms. More rooms, tile sets, and animations need the same visual pass as the early worlds.
- **Characters and audio.** Check every suit, map animation, and special pose. Some poses fall back to the ROM art when an optional atlas has gaps. In **Settings → Audio**, adjust **Music volume** and **Sound effects volume** independently. Both start at 100%, and **Volume** adjusts the combined output. The music driver has its own pulse, triangle, and noise voices and digital percussion, so effects such as the jump play alongside the music.
- **Platform and input testing.** Test released builds on Windows desktop machines and more Linux setups, with physical controllers, two-player sessions, different refresh rates, and ultrawide displays. macOS and ARM packages still need build and test coverage. Profile demanding levels on lower-powered machines: the standard build interprets the ROM and can skip pictures on a laptop on battery. SDL 2 reports a whole-hertz refresh, so on a 59.94 Hz display a picture can still repeat about every 17 seconds.
- **Accessibility and usability.** Check the menus at smaller window sizes and improve accessibility and error messages based on player feedback.

## Build from source

Use Python 3.11 or newer, Git, CMake 3.20 or newer, and a C11/C++17 compiler. The first build downloads the pinned versions of the dependencies. [Dependency revisions](dependencies.json)

**Ubuntu 24.04**

```sh
sudo apt install build-essential cmake ninja-build python3 git libsdl2-dev libgl-dev zenity  # libsdl2-dev: headers for SDL's X11, Wayland and audio
python3 tools/smb3.py build
./build/smb3
```

**Windows x86-64**

Install Visual Studio 2022 or newer, or its Build Tools, with **Desktop development with C++** and a Windows SDK. Have Git, CMake, and Python available on your PATH. The build compiles the pinned SDL2 source into the executable.

```powershell
py -3 tools/smb3.py build
.\build\Release\smb3.exe
```

**Faster native build for your own computer.** With your ROM at `private/baserom.nes`, `python3 tools/smb3.py build --native` translates the game's 6502 code to C and compiles it into the executable. On a laptop it halved the emulation time per frame (from about 11 ms to 6 ms without a frame cap). With normal pacing, skipped pictures while running through a level fell from 30–40 per 100 frames to 0–3 per 300. The executable then contains the game's code, so it is for your computer only: CMake leaves it out of every package, and `python3 tools/smb3.py build` returns to the standard build.

`play.sh` and `play.cmd` provide a source-checkout launcher that builds on first use and accepts a `.nes` or a ZIP containing one ROM. In a terminal, `python3 tools/smb3.py import-rom "/path/to/game.zip"` imports a validated copy to `private/baserom.nes`. Use `py -3` on Windows.

### Resource packs in a source build

Place the resource packs in `resource_packs/` beside the built executable, `build/` on Linux or `build/Release/` on Windows. The source build reads them the same way as a release. Copy them again if you delete the build folder. `python3 tools/smb3.py build` copies a prepared `assets/` folder there by itself.

## Contribute

Bug reports, playtesting, translations, performance measurements, and pull requests all help. One reproducible issue in an untested level or mode is a useful contribution.

When reporting a bug, include the version or commit, OS, character, world and stage, window size or aspect mode, and steps to reproduce it. A short input sequence or a log can help. For slowness, attach the archive from `diagnostics.cmd` or `diagnostics.sh` (see **If the game runs slowly**). Keep your ROM, extracted game data, and save files local.

Before opening a pull request, run the tests from the repository root. Use the appropriate Python command for your platform.

```sh
python3 -m unittest discover -s tests -v
ctest --test-dir build -C Release --output-on-failure
```

For changes to gameplay or rendering, also run `python3 tools/verify.py` with your ROM at `private/baserom.nes`. The GitHub builds run without a ROM.

## Build artifacts and releases

The workflow compiles and tests the runtime for Windows and Linux on branch pushes, pull requests, and manual runs. The platform archives and the source ZIP are uploaded directly to **Artifacts**, ready to extract. [Build workflow](.github/workflows/check.yml)

To build the packages locally after a standard build:

```sh
cpack --config build/CPackConfig.cmake -C Release
python3 tools/smb3.py source-zip
```

Packages appear in `dist/`. Maintainers can push a version tag to create a draft GitHub release.

```sh
git tag v0.6.2
git push origin v0.6.2
```

After both builds pass, the workflow attaches both platform archives and the source ZIP to the draft. Review and publish it from **Releases** when ready.

## Credits and licenses

- **Nintendo and the original Super Mario Bros. 3 team** created the game, graphics, characters, and audio that the runtime reads from the player's ROM.
- **Matthew Stanley and contributors** built NESRecomp and recomp-ui, which provide the runtime, launcher, and settings. [NESRecomp](https://github.com/mstan/nesrecomp) · [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui)
- **JHDev2006 and the SMB1 Remastered contributors** inspired the widescreen presentation, ROM import, character selector, and pause experience. [Super Mario Bros. Remastered](https://github.com/JHDev2006/Super-Mario-Bros.-Remastered-Public)
- **Southbird** documented SMB3's routines and memory layout. [SMB3 disassembly](https://github.com/captainsouthbird/smb3)
- **RadzPrower** created the SMB3-mastered resource pack. [SMB3-mastered](https://gamebanana.com/mods/621828)
- **GlacialSiren484, SuperCoolFernie, and PixelMarioXP** created the expanded character sheets used for Luigi, Toad, and Toadette. [Sheet 143355](https://www.spriters-resource.com/custom_edited/mariocustoms/sheet/143355/) · [Updated sheet](https://www.newgrounds.com/art/view/glacialsiren484/sprite-sheet-expanded-smm2-smb3-sprites-for-mario-luigi-toad-and-toadette)
- **Vryell** created the keyboard and controller icons using **PineTreePizza's** Rosy-42 palette. [Controller & Keyboard Icons](https://vryell.itch.io/controller-keyboard-icons)

The integration code and tools use the MIT license. The combined executable includes NESRecomp under PolyForm Noncommercial 1.0.0 with additional permissions. Third-party works retain their own terms. The notices also credit the libraries, reference sheets, and recorded test routes. [Project license](LICENSE) · [Third-party notices](THIRD_PARTY.md)
