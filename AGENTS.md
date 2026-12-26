# Black Crypt SDL: guide for AI assistants and developers

Faithful remake of the Amiga game Black Crypt (Raven Software, 1992) in C++20 and SDL3 for Windows. It reads the original files.
The port is complete from intro to ending. Work now means: bugs from play testing, better tests, other platforms, comfort as an option.
Code comments, notes and commit messages are in German (ASCII umlauts: ae, oe, ue). English contributions are fine.

## Rules
- Never change, rename or delete anything in `original/`. Only read from it.
- Never commit original data or anything made from it: pictures, sounds, saved games, disassembly, decompiled C, Ghidra projects, oracle data.
  Only exception: the few screenshots in `docs/screenshots` for the README. Do not add more without asking the maintainer.
- When in doubt, the Amiga version is right, including its quirks. Deliberate deviations must be an option that is off by default, or be
  listed in the notes with a reason (so far: two freezes, see `re/notes/durchspielen.md`).
- Write findings to `re/notes/`: file, address or offset, evidence, and how sure it is: **Orakel** (compared with the running original
  routine) > **gesehen** (read in the code) > **vermutet** (assumed). Never state something as confirmed that was not checked.
- `src/core` and `src/formats` stay free of SDL. SDL only in `src/platform`.
- Check all file accesses for bounds (`BigEndianReader`). The Amiga is big-endian.
- Check the license before taking code from elsewhere. Unicorn and WinUAE are GPL: tools only, never link or copy them into the game.
- After each finished step: tests green, notes updated, then commit.

## Set up
    powershell -ExecutionPolicy Bypass -File tools\setup.ps1      compiler, SDL3, Python packages in .tools, then builds
    ... setup.ps1 -Ghidra -WinUAE                                 also the tools for reading and running the original
    .tools\venv\Scripts\python tools\prepare.py                   needs the three disk images in original/adf: test data from the original
    .tools\venv\Scripts\python tools\prepare.py --playthrough     also lets the test player play and verifies that game with the original code;
                                                                  repeat it to get further (see `re/notes/durchspielen.md`)

`.tools\venv\Scripts` must be in the PATH for building (`cmake`, `ninja`, `ctest`).

    cmake --build build/release            optimized; build/zig is the debug build with checks
    ctest --test-dir build/release -j 8 --output-on-failure
    cmake -S . -B build/tests -DBC_BUILD_GAME=OFF      tests only, without SDL

Tests without their data are reported as skipped, not failed. "All passed" only means something if `orakel_*` really ran.

## Layout
| Path | Content |
|---|---|
| `src/formats` | file formats: disk images (`adf`), packed programs (`hunk`), pictures, graphics |
| `src/core` | the whole game: state, rules, drawing into bit planes, sound mixer, menus, intro and ending |
| `src/platform` | SDL: window, sound output, files, settings, main loop |
| `tests/test_oracle.cpp` | compares the port with recordings of the original routines (`tools/oracle.py`) |
| `tests/playthrough.cpp` | test player that solves the whole game |
| `tools/` | extraction, emulator oracle, comparison with WinUAE, measurements |
| `re/notes/` | everything known about the original, by topic. Read the matching note before changing anything |
| `docs/` | plan (`portierungsplan.md`) and tools (`werkzeuge.md`) |
| `original/`, `re/ghidra/`, `re/captures/` | your own data, ignored by Git |

## How the port works
- **The game state is a memory image of the original** (variables around A4, big-endian) with named accessors, `src/core/game_state.*`.
  So every changed byte can be compared, and original saved games load as they are.
- One game tick = one function, in the order of the original (`src/core/tick.*`, S1+0x8B2). Random numbers and 16-bit arithmetic are exact.
- Many tables (drawing, texts, colors) are read from the game program `bcdft` at fixed offsets, not copied into the source.
  Therefore only one version of `bcdft` works (`src/platform/game_files.cpp`, `re/notes/disketten.md`).
- Addresses in notes and comments: `S1+0x...` = offset in the unpacked code (`re/ghidra/bcdft_s1.bin`), in memory at 0x80058.
  Variables are offsets from A4 = start of `bcdft_s2.bin` + 0x7FFE. Other programs: `BlackCrypt` (menus), `bcdfp` (party creation),
  `bcdfq` (intro), `bcdfu` (ending).
- The time the A500 needs for drawing and path finding is counted in `Work` and `GameState::Search` and slows the game down as on the real
  machine (`re/notes/tempo.md`). New drawing code must count its work there.

## How to change or find something
1. Read the note, then the original: `re/ghidra/*.c` after `python tools/decompile_bcdft.py [program]`. If in doubt, the disassembly counts.
2. Rebuild the rule in C++ and let the oracle compare it: `python tools/oracle.py [part]` runs the original routine on random states and
   writes all changed bytes; `ctest -R orakel_<part>` compares. `BC_PICTURES=1` adds pictures for debugging.
3. Cross-check the test: a deliberately wrong value must make it fail.
4. For timing, sound and whole screens compare with the real game in WinUAE: `tools/compare_game.py`, `compare_sound.py`, `compare_show.py`,
   `compare_film.py`. They need a Kickstart 1.3 ROM in `original/bios` and a save disk image, see `docs/werkzeuge.md`.
5. Try it in the game without a window on screen: set `SDL_VIDEO_DRIVER=dummy` and `SDL_AUDIO_DRIVER=dummy`, then for example
   `black-crypt --view 5,1,1,0 --do "wwd" --shot out.bmp`. All options are at the top of `src/platform/main.cpp`.

## Known and open
- Not yet done: a complete game played by a human; systems other than Windows.
- Only one release of the original was available. Others may have a different `bcdft`.
- Release: raise the version tag `v*`; `.github/workflows/release.yml` builds and attaches the ZIP (`tools/package.py`).
