# Development

- Write everything in the repository in English: code, comments, messages, help, tests, documentation and commits. Spanish appears only as the in-game translation, in the pairs of texts the Language setting chooses between.
- Apply Ponytail: small, complete changes, descriptive names, no abstractions for hypothetical uses.
- Keep validation, security, error handling and accessibility.
- Reuse NESRecomp and recomp-ui without editing their checkouts in `.deps/`.
- Use the player's ROM for the original poses, animations and masks. Art by other authors arrives as resource packs in `resource_packs/`, beside the executable, as in Super Mario Bros. Remastered. The executable prepares it at startup, or reads it already converted from `assets/` (`python3 tools/smb3.py assets`, which also creates `dist/smb3-pc-assets.zip`, without Vryell's icons, for players who only have the ROM). Keep its credits and its license.
- Commits, the source package and the game packages contain code, configuration and license notices. ROMs, extracted graphics, additional atlases, the `assets/` folder, the art ZIP, generated game C code, saves and `docs/VALIDATION.md` stay in private paths ignored by Git.
- Run `python3 -m unittest discover -s tests -v` after changing the tools, and `ctest --test-dir build -C Release --output-on-failure` after changing `src/` or `tests/`.
- With a local ROM, run `python3 tools/verify.py` after changing configuration, seeds or the engine.
- Always tell apart automated coverage, checked screens and a finished playthrough, and record them in `docs/VALIDATION.md`.
- Measure smoothness in a visible window with `CYC_PACING_LOG` (what `diagnostics.cmd` and `diagnostics.sh` collect): timings without a window come out lower.
