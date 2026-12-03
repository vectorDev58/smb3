# Third-party components and references

| Component | Author / project | Revision / version | Terms |
| --- | --- | --- | --- |
| [NESRecomp](https://github.com/mstan/nesrecomp) | Matthew Stanley and contributors | `77ad5b8264d7b60438aec1e1466df710c890f319` | PolyForm Noncommercial 1.0.0 + additional permissions |
| [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui) | Matthew Stanley and contributors | `7c9eea3e5c4050223cd91c42ba8c076a99ae79c9` | MIT |
| [recomp-net](https://github.com/RetroPortingToolKit/recomp-net) | recomp-net contributors | `265945868b1dce4ff8aaffc24df7e367dd0b32cd` | MIT |
| [rbengine](https://github.com/RetroPortingToolKit/rbengine) | retcomm-rbengine contributors | `2a03e73693acee0fb78076ea058642c931bef12e` | MIT |
| [libwebp](https://github.com/webmproject/libwebp) | Google Inc. and the WebM Project authors | `4fa21912338357f89e4fd51cf2368325b59e9bd9` (v1.6.0), decoder only | BSD-3-Clause + patent grant |
| [SDL2](https://github.com/libsdl-org/SDL/tree/release-2.32.10) | Sam Lantinga and SDL contributors | 2.32.10, compiled into the executable on Windows and Linux | zlib |
| Dear ImGui | Omar Cornut and contributors | Vendored by pinned recomp-ui | MIT |
| emu2413 | Mitsutaka Okazaki and contributors | Vendored by pinned NESRecomp | MIT |
| LatoLatin | Lukasz Dziedzic | Lato 2.015 Latin subset | SIL OFL 1.1 |
| Noto Sans Symbols 2; flag images from Noto Color Emoji | The Noto Project Authors | Vendored by pinned recomp-ui | SIL OFL 1.1 |
| OpenMoji | OpenMoji Project | Vendored by pinned recomp-ui | CC BY-SA 4.0 |

License texts and asset notices are retained under `licenses/`. A combined executable includes NESRecomp code and is subject to that component's terms; this repository's MIT license does not replace them. The network libraries are linked because the shared menu requires them; online play is not integrated for SMB3 here.

The launcher also uses `stb_image`, `stb_image_write` (Sean Barrett and contributors; public domain / MIT alternative) and `tinyfiledialogs` (Guillaume Vareille; zlib), vendored in recomp-ui with their notices in the source files. FreeType and HarfBuzz are optional system components; preserve their system license notices if bundling their binaries.

## NESRecomp integration

Keep the dependency sources at the revisions in `dependencies.json`. SMB3 uses `CycHostExtras` for lifecycle, settings, input, audio filtering, and the in-game overlay. The build also adapts a few call sites through the source properties in `CMakeLists.txt` and the macros in `src/window.h` and `src/state_menu_style.h`.

| Upstream file | SMB3 behavior to check when updating |
| --- | --- |
| `cyc_sdl.c` with `SMB3_HOST_COPY` | Picture placement, keyboard and event routing, pauses, and VSync audio and pacing |
| `cyc_sdl.c` with `cyc_input_eval` | Controller selection and simultaneous co-op |
| Build-only copy of `hw_apu.c` | Independent music voices and sample playback for the ROM's music driver, with separate music and effects volume |
| `cyc_state_ui.cpp` | The save-state and rewind browser's fonts, controls, and translations |
| `cyc_host.c` | Full PRG0 ROM validation for command-line launches |
| `cyc_ui_launcher.c` | First launch, ROM selection, and optional art ZIP installation |
| `cyc_ui_imgui.cpp` | Routing of the settings overlay and state browser |
| `cyc_ui_menu.c` | Shared settings and bindings model |
| `launcher_imgui.cpp` from recomp-ui | Spanish launcher text |

Check those behaviors when replacing an adapter with an upstream callback. Intermediate presentation also needs its own render inputs. The current compositor still reads live PPU data, so the render snapshots collected for SMB3's split screen cover only part of the input required for threaded presentation. [NESRecomp host callback contract](https://github.com/mstan/nesrecomp/blob/77ad5b8264d7b60438aec1e1466df710c890f319/runner/cyc/cyc_host_extras.h)

## References

- **Super Mario Bros. Remastered** by JHDev2006 and contributors is a GPL-3.0 Godot project. Its viewport behavior and game-style menus inspired the SMB3 presentation. The ROM importer in `RomAssetRipper.gd` and its sprite metadata informed the approach of combining ROM tile data with original templates and palettes. This integration ships its own code for those layers. [Super Mario Bros. Remastered](https://github.com/JHDev2006/Super-Mario-Bros.-Remastered-Public) · [ROM tile reader](https://github.com/JHDev2006/Super-Mario-Bros.-Remastered-Public/blob/main/Scripts/Classes/RomAssetRipper.gd)
- **SMB3-mastered v0.9** by RadzPrower, a resource pack in the Super Mario Bros. Remastered format. The runtime reads the player's extracted copy from `resource_packs/` without changing it. The author's download page credits the source material and lists the pack's CC BY-NC-ND 4.0 terms. [SMB3-mastered](https://gamebanana.com/mods/621828)
- **Expanded SMM2 SMB3 Sprites for Mario, Luigi, Toad and Toadette** by GlacialSiren484, SuperCoolFernie and PixelMarioXP. At startup the runtime arranges the player's copies into suit, map, airborne and selector poses in memory. Sheet 143355 provides the suit animations. The updated sheet on Newgrounds, offered under CC BY-NC, provides the map, airborne and selector poses. [Sheet 143355](https://www.spriters-resource.com/custom_edited/mariocustoms/sheet/143355/) · [Updated sheet](https://www.newgrounds.com/art/view/glacialsiren484/sprite-sheet-expanded-smm2-smb3-sprites-for-mario-luigi-toad-and-toadette)
- **Controller & Keyboard Icons** by Vryell, using **Rosy-42** by PineTreePizza. At startup the runtime arranges keyboard and Xbox hints from the player's extracted copy. The author's terms allow use in projects and forbid redistributing the pack, so it is never bundled. [Controller & Keyboard Icons](https://vryell.itch.io/controller-keyboard-icons)
- **Nintendo** created the Super Mario Maker 2 artwork used as visual reference. **Random Talking Bush** ripped the sheets hosted by The Spriters Resource. [Characters and items](https://www.spriters-resource.com/nintendo_switch/supermariomaker2/asset/119042/) · [Enemies](https://www.spriters-resource.com/nintendo_switch/supermariomaker2/asset/119432/) · [Tileset](https://www.spriters-resource.com/nintendo_switch/supermariomaker2/asset/119280/) · [Backgrounds](https://www.spriters-resource.com/nintendo_switch/supermariomaker2/asset/119279/)
- **DogToon64** ripped Nintendo's Super Mario Maker 2 clear condition icons used as a presentation reference. [Clear Condition Icons (SMB3)](https://www.spriters-resource.com/nintendo_switch/supermariomaker2/asset/167207/)
- [Super Mario Bros. 3 disassembly](https://github.com/captainsouthbird/smb3), Southbird. [Original project](http://www.sonicepoch.com/sm3mix/). Used to interpret RAM locations and game behavior. The disassembly and its CHR assets are not bundled in the public sources.
- [SMB3 all-levels tool-assisted speedrun, TASVideos #2835](https://tasvideos.org/2835M), Lord_Tom and Tompa. Used locally to exercise gameplay. The original recording is not included in the source package.
- [SMB3 warps tool-assisted speedrun, TASVideos #3922](https://tasvideos.org/3922M), Lord_Tom, Maru and Tompa. Used locally to exercise the World 8 route. The recording is not included in the source package.

The original game, its graphics, music and characters are Nintendo material. Game sprites, map and level data, the menu logo, cursor, letter bitmaps, and terrain motifs are read from the player's local ROM. The default background shapes, animation highlights, and input hints are drawn by the integration code. Like Super Mario Bros. Remastered, neither the repository nor the release packages contain artwork the project did not make. Resource packs stay with each player and keep the ownership, terms and credits described above. MIT covers the integration code.
