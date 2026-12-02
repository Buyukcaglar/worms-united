# Worms United 64bit

A native 64-bit Windows and macOS port of the DOS game **Worms United** (Team17, 1995-96), made by static
recompilation: the game's original 32-bit DOS programs are translated to C once, and that C code is compiled
together with a small runtime that stands in for DOS, the DOS extender, the VGA card, the Sound Blaster and
the CD-ROM drive. No emulator runs underneath; it is the original game logic as a native program.

![The main menu](screenshots/menu.png)
![A match](screenshots/match.png)

**This repository contains no part of the game.** You need your own copy of Worms United: the GOG.com release
(the one this was made with) or the Steam release, sold there as *Worms*. The program reads the game's files from
the folder it is installed to.

## Playing on Windows

1. Download `Worms64-Windows.zip` from the [latest release](../../releases/latest) and unpack it anywhere.
2. Start `Worms64.exe`. The first time it asks for the folder Worms United is installed to. GOG.com release: the
   one that holds `WORMS.GOG` (the CD image) and the `BIN` and `DATA` folders. Steam release: `Worms` in Steam's
   `steamapps\common` (Steam: right-click *Worms* → Manage → Browse local files), the one with `worms.bin` and
   `DriveC`; its `DriveC\WORMS` works too. It is remembered afterwards. (No question is asked when the game's
   files are in a folder named `GAMEDATA` next to `Worms64.exe`, or when `Worms64.exe` is in the game's folder.)

The original files are never changed. What the game writes (settings, teams, scores) goes to a `Save` folder
next to `Worms64.exe`, or to `%LOCALAPPDATA%\Worms64` when that place is not writable.

| Key | |
|---|---|
| Alt+Enter | full screen on and off |
| Alt+S | CRT scanline filter on and off (remembered) |
| Alt+A | 4:3 aspect correction on and off (on at first, remembered): the 320x200 picture shown 4:3 as on a monitor of its time, or with square pixels |
| Alt+W | widescreen on and off (on at first, remembered): see below |
| Alt+H | HD zoom on and off (on at first, remembered): see below |
| Ctrl+F10 | let the mouse go / take it again |
| Alt+F4 | quit |

`Worms64.exe` also takes `--fullscreen`, `--no-intro`, `--crt on|off`, `--aspect 4:3|square`,
`--widescreen on|off`, `--hd-zoom on|off` and `--game-dir <folder>`.

**Widescreen.** In a match the view of the playfield is as wide as the window: on a 16:9 screen you see 428
columns of the landscape instead of the game's 320 (up to 640 in a wider window), with nothing stretched.
The game itself still plays in its own 320 columns in the middle of the view: the clock, the messages, the
weapon panel and the in-game menu are where the game puts them in those columns, the status strip below
stays 320 wide, and the camera moves as it always did. With HD zoom on, the menus, the landscape preview
and the zoom between turns are as wide as the window too (as far as the world reaches); videos keep their 4:3
picture, with bars at the sides. The window opens 16:9; give it any shape you like.

**HD zoom** (Windows). When the game zooms out (between turns, the landscape preview, the menus' backdrop) it
squeezes the world into its 320x168 picture and drops up to half of its pixels. HD zoom draws those views at the
window's resolution instead, from the game's full-detail landscape, worms and objects, so the landscape stays
sharp and every world pixel the same size at every zoom level. The rest of the game is not touched.

The game reads the mouse as motion, so the window holds the mouse while it is active. Its pointer is drawn by
the port at the display's pace from the latest motion, not at the game's 25 frames a second, so it follows the
hand without lag. Ctrl+F10 or Alt+Tab lets it go; a click on the picture takes it again. The window's system menu
(Alt+Space, or a click on the icon in the title bar) has the same commands and the About box. The title bar
and menus follow the Windows light or dark setting.

## Playing on macOS

1. Download `Worms64-macOS.dmg` (or `Worms64-macOS.zip`) from the [latest release](../../releases/latest) and
   copy `Worms64.app` wherever you like. It is one program for Apple silicon and Intel Macs (macOS 11 or later),
   signed and notarized by Apple.
2. Start it. As on Windows it asks for the game's folder the first time (none is asked for when the files are in
   a `GAMEDATA` folder next to `Worms64.app`); saves go to a `Save` folder next to the app, or to
   `~/Library/Application Support/Worms64`.

| Key | |
|---|---|
| Ctrl+Cmd+F | full screen on and off |
| Cmd+Shift+S | CRT scanline filter on and off (remembered) |
| Cmd+Shift+A | 4:3 aspect correction on and off (on at first, remembered) |
| Cmd+Shift+W | widescreen on and off (on at first, remembered), as Alt+W on Windows |
| Ctrl+F10 | let the mouse go / take it again (Fn+Ctrl+F10 where F10 is a media key) |
| Cmd+Q | quit |

Option is the game's Alt and Control+click the right button. The View menu has the same commands, the app
menu the About box; the window follows the system's light or dark appearance.

Everything of the original is there: the introduction and in-game videos, the CD music, the sound effects,
the landscape generator, teams, options and the league.

## Playing through a launcher

Two launchers can install and start the program for you. Neither contains or downloads the game: both ask for
the folder of your own Worms United installation (GOG.com: the one with `WORMS.GOG` and `BIN`; Steam: the game's
`DriveC\WORMS` folder, in `steamapps\common\Worms`).

- **[RecompLauncher](https://recomplauncher.com)**: install *Worms United 64bit* there, pick your game folder
  once and press Play. It starts `Worms64.exe --game-dir <folder>`; its page for the game has the full screen,
  scanline, aspect, widescreen and introduction settings and opens the saves, which are in `Save` beside the program.
- **[sp00nznet's recomp-launcher](https://github.com/sp00nznet/recomp-launcher)** (Windows): it reads this
  repository's `launcher/launcher.json`. Its setup downloads the newest Windows release into `play\` and writes
  `Worms United (recomp).cmd`, which starts it with your game folder. Without the launcher, in a checkout of
  this repository, `launcher\setup.ps1 -Game "<folder>"` does the same by hand.

## Building it yourself

You need Windows 10 or 11 (x64), Visual Studio 2022 with the C++ tools, CMake, Python 3 with Capstone
(`pip install capstone`), and your copy of the game.

```
git clone https://github.com/Buyukcaglar/worms-united
cd worms-united
python tools\gen_all.py --game-dir "C:\GOG Games\Worms United"
.\build.cmd
```

(For the Steam release: `--game-dir "<Steam>\steamapps\common\Worms"`.)
`gen_all.py` reads `BIN\WRMS.EXE` from the game folder and the video player `FMV\PLAY.EXE` out of the CD image,
and writes their translation to `gen\` (about 20 MB of C). `build.cmd` then builds `build\Worms64.exe` and
`build\worms_headless.exe`, a windowless runner for tests (`--help` lists its options).

On a Mac (Xcode or its command line tools, CMake, Python 3 with Capstone) the same `gen_all.py` step is followed
by `./build.sh`, which builds a universal `build/Worms64.app` and `build/worms_headless`.

## How it works

| | |
|---|---|
| `tools/le.py`, `discover.py`, `recomp.py` | the recompiler: reads the LE executable, finds its code, writes C |
| `tools/gen_all.py` | runs it for both programs of the game |
| `tools/iso.py` | reads files out of the CD image |
| `src/rt` | the runtime: memory and CPU state, DOS, DPMI, VGA, keyboard, mouse, timer, Sound Blaster, MSCDEX with CD audio, x87 |
| `src/game` | which DOS program is which translated module, and the start sequence |
| `src/platform/win32` | the window, input, sound output, About box |
| `src/video/crt.c` | the scanline filter |
| `src/platform/macos` | the macOS front end: window, input, sound output, About box |

Some things the game does that a translator has to deal with: it patches its own code while running
(constants and even opcodes inside its landscape and sound mixing loops; the translation reads those
fields from memory at run time), it calls over data, it starts the video player as a second program through the
DOS extender, and it talks to the CD drive through MSCDEX.

## Licence

The port's own code is under the [MIT License](LICENSE). Worms, Worms Reinforcements and Worms United are
(c) 1995-96 Team17 Software Ltd; the game and everything in it belong to their owners. This project is not
affiliated with or endorsed by them.

64bit version by Onur BUYUKCAGLAR, with Anthropic Claude AI assistance.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="40"></picture></a> <a href="https://recompstore.com/dev/buyukcaglar"><img alt="Verified developer on RecompStore" src="https://recompstore.com/assets/press/verified-dark.svg" height="40"></a>
