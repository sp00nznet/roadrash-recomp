# Road Rash (1996) — Static Recompilation

Static recompilation of **Road Rash** for Windows 95 (Papyrus / Electronic
Arts, 1996) from its shipping `ROADRASH.EXE` to C, linked into one 32-bit host
on [pcrecomp](https://github.com/sp00nznet/pcrecomp)'s `native32` runtime.
DirectDraw is softdd, a software DirectDraw. No emulator, and the binary is not
patched.

![The Pacific Highway, 16:9 at 1704x960](docs/img/pacific-wide.png)

## Status

**Playable, unreleased.** All five courses run to the finish line, Big Game mode
races, pays out, saves and loads, and the three race resolutions work. All of
it was done by script, on test machines without a graphics card: nobody has
played it by hand or listened to it yet. See **[docs/STATUS.md](docs/STATUS.md)**.

| Module | Base | Functions | What it is |
|---|---|---|---|
| `ROADRASH.EXE` | `0x00400000` | 3,243 | the whole game (Visual C++ 4, static CRT) |

0 lift errors, 0 unresolved imports. Multiplayer is switched off: the host
answers "not there" for the modem, the COM ports and Winsock.

## Build

You need your own Road Rash disc for Windows 95: the CD, its files, or an
image of it (`.cue` with its `.bin`, or `.iso`). This repository contains no game
files and no generated source.

Double-click `Setup.cmd`. It checks the tools (Python, pefile, capstone, Visual
Studio 2022 C++) and finds the disc or asks for it (`-Disc` with
the drive, the image, or a folder with either in it). It copies `ROADRASH\` to
`game\`, lifts, builds and makes a shortcut. To do it by hand:

```
py -3 tools\disc.py "X:\Road Rash.cue" work\disc
mklink /J cd\disc work\disc
robocopy cd\disc\ROADRASH game /E
py -3 tools\rebase.py        # game\ -> work\rebased\
py -3 tools\catalog.py       # work\ROADRASH.EXE.functions.json
py -3 run_lift.py            # src\recomp\gen\, 0 errors expected
build.cmd                    # build\roadrash.exe
build\roadrash.exe --run
```

This needs an up-to-date pcrecomp `main` (23 December 2026 or later); Setup
checks, and says so if yours is older.

## Playing

| | Keyboard (the game's defaults) | Controller |
|---|---|---|
| Accelerate, brake | Up, Down | right, left trigger |
| Turn | Left, Right | left stick, D-pad |
| Lean left, right | Home, Page Up | left, right bumper |
| Nitro | N | B |
| Kick, backhand, swing | Enter, Space, Insert | A, Y, X |
| Get off the bike | D | press the left stick |
| Pause | Pause | Start |
| Leave the race (it asks; again for yes) | Escape | Back |
| The menus | the mouse | right stick, press it to click |

The numeric keypad works too, and Restroom > Configure Input changes the keys.
`controller.ini` (F10 > Edit controller.ini) says which key each part of the
controller presses. Saves are made in the Restroom, in Big Game mode.

The window belongs to [pcrecomp's presenter](https://github.com/sp00nznet/pcrecomp/blob/main/docs/PRESENT.md):
**F11** is fullscreen, **F12** the scaling, **F9** vivid color and **F10** the
settings, kept in `roadrash.ini`. The game has its own F10 (it changes the
dashboard), which is the first line of that menu.

**The race is drawn sharper and wider than in 1996**, by the game's own
renderer: 1280x960 instead of 640x480 and 16:9 instead of 4:3 (more road at the
sides, nothing stretched). F10 has 640x480 and 2560x1920 as well, and turns the
widescreen off; both count from the next race. The textures, bikes and dashboard
are the game's own, so they are as coarse as they were. The menus and videos stay
640x480. `--classic` starts the original look: 640x480, 4:3, whole pixels.

![The original 640x480 beside the 16:9 race](docs/img/classic-and-wide.png)

## For testing

`--headless` runs the game on a desktop of its own,
`--watchdog S` stops it after S seconds, `--shot S FILE.bmp` saves the game's
own frame, and `--click X,Y@S`, `--key VK@S` and `--hold VK@S:D` script input.
`--help` lists the rest.

## Contributors

See [CONTRIBUTORS.md](CONTRIBUTORS.md) for who did what, and
[CONTRIBUTING.md](CONTRIBUTING.md) before you send something.

## License

This repository's own code is MIT ([LICENSE](LICENSE)). Road Rash is
© Electronic Arts. None of its files, and nothing generated from them, is in
this repository ([NOTICE.md](NOTICE.md)).
