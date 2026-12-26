# Black Crypt SDL

*[Deutsche Fassung](README.de.md)*

An unofficial, faithful remake of the Amiga dungeon crawler **Black Crypt** (Raven Software, 1992) for modern Windows, written from
scratch in C++20 with SDL3. It loads the original game files, so **you need your own copy of the original disks**. No game files are
included here.

This is a fan project. It is not affiliated with or endorsed by Raven Software, Electronic Arts, Activision or Microsoft.

![Title screen](docs/screenshots/title.png)

Four heroes, 13 maps full of monsters, traps and riddles, seen through their own eyes.

| | |
|---|---|
| ![Something is waiting in the dark](docs/screenshots/demon.png)<br>Something is waiting in the dark | ![Flooded levels](docs/screenshots/underwater.png)<br>Flooded levels |
| ![A hit for 15 points](docs/screenshots/fight.png)<br>A hit for 15 points | ![The purple halls](docs/screenshots/spider.png)<br>The purple halls |
| ![Inventory and armor](docs/screenshots/inventory.png)<br>Inventory and armor | ![The cleric's spell book](docs/screenshots/spellbook.png)<br>The cleric's spell book |

You create your own party: fighter, cleric, magic user and druid.

![Party creation](docs/screenshots/party.png)

*Pictures taken from this remake running with the original files. The artwork belongs to its owners.*

## Play

1. Download the ZIP from the [latest release](../../releases/latest) and unpack it anywhere.
2. Put the images of your three Black Crypt disks (`*.adf`) into the `disks` folder next to `black-crypt.exe`.
   File names do not matter. Only the unmodified original works; cracked versions carry a different game program and are refused.
3. Start `black-crypt.exe`. Windows may warn about an unknown publisher, because the program is not signed.

Your saved games go into the folder `spielstaende` next to the program. Saves from an original save disk work too: copy `CHARACTERSA` and
`OrigDungeonsA` there.

### Controls

Everything works with the mouse as on the Amiga. A click or any key skips the intro.

| Action | How |
|---|---|
| Walk, turn | Arrow keys, or W/S/A/D to step and Q/E to turn; or the arrows on screen |
| Use what is in view | Left click: levers, switches, locks, alcoves; pick up or drop items |
| Attack | Click a character's portrait. Right click uses the magic of a weapon |
| Throw | Pick up an item, then click into the upper part of the view |
| Inventory | F1 to F4, or right click on a character's name |
| Swap places | Left click on a character's name |
| Eat, drink, weigh | Drop the item on the portrait in the inventory |
| Cast spells | Click a name on the right to open the spell book, click a spell to prepare it, then click its name on the right |
| Rest, load, save | Skull or disk symbol, or Esc |
| Wizard sight map | F5, while the spell is active |
| Full screen | F11 or Alt+Enter |
| Window size, scaling | Ctrl+Plus and Ctrl+Minus, F12 |

### Settings

Optional file `black-crypt.cfg` next to the program, one setting per line:

| Setting | Values (default first) | Meaning |
|---|---|---|
| `tempo` | `amiga`, `schnell` | `amiga` = speed of a real A500, including its slow drawing. `schnell` (fast) leaves that out, so monsters act up to twice as often in a fight |
| `handbuchabfrage` | `aus`, `an` | copy protection questions from the manual: off, on |
| `ton`, `intro` | `an`, `aus` | sound and intro: on, off |
| `vollbild` | `aus`, `an` | full screen: off, on |
| `groesse` | `3`, 1 to 20 | window size |
| `skalierung` | `ganzzahlig`, `fuellend` | scale by whole numbers, or as large as possible |

## How faithful is it?

Rules, graphics and sound were rebuilt routine by routine and compared with the original code running in a 68000 emulator:

- 96 of the 99 tests compare against recordings of the original routines, byte for byte, on all 13 maps.
- Pictures from all 13 maps, the menus, intro and ending, and the sound were compared with the real game in WinUAE.
- A test player solved all puzzles up to the final boss. The same game, 246,693 moves, was replayed with the original code: same result.
- Two bugs that freeze the original are fixed on purpose ([re/notes/durchspielen.md](re/notes/durchspielen.md)).

Not yet proven: a complete game played by a human from start to end. Reports are welcome.

## Build

On Windows, without Visual Studio (needs [uv](https://docs.astral.sh/uv/) or Python 3.12):

    powershell -ExecutionPolicy Bypass -File tools\setup.ps1

This fetches a compiler, CMake and SDL3 into `.tools` and builds `build\release\black-crypt.exe`. Nothing is installed system-wide.

With Visual Studio 2022 or newer ("Desktop development with C++"), CMake and Git:

    cmake -S . -B build
    cmake --build build --config Release

## Continue the project, with or without AI

This port was written with [Claude Code](https://claude.com/claude-code), and the repository contains what an AI assistant needs to
carry on. Open the folder in your tool and describe what you want: Claude Code reads [CLAUDE.md](CLAUDE.md), other assistants read
[AGENTS.md](AGENTS.md), which has the rules, the layout and the way of working.

To get the full test suite, put your disk images into `original/adf` and run

    .tools\venv\Scripts\python tools\prepare.py
    .tools\venv\Scripts\ctest --test-dir build\release -j 8 --output-on-failure

Without the original files, the tests that need them are skipped.

- [re/notes](re/notes): findings about the original with addresses and evidence (German)
- [docs/werkzeuge.md](docs/werkzeuge.md): Ghidra, WinUAE and the comparison tools (German)
- [docs/portierungsplan.md](docs/portierungsplan.md): plan and status (German)

**Please never upload original data**: no disk images, Kickstart ROMs, extracted files, disassembly, recordings or saved games, neither in
commits nor in issues. `.gitignore` keeps the usual places out.

## License

The code in this repository is under the [MIT license](LICENSE). That covers this project's own work only, not the game Black Crypt, its
data, artwork (including the screenshots), name or trademarks, which belong to their owners. Other sources and components: [THIRD-PARTY.md](THIRD-PARTY.md).
