# Road Rash (1996) — Static Recompilation

Static recompilation of **Road Rash** for Windows 95 (Papyrus / Electronic
Arts, 1996) from its shipping `ROADRASH.EXE` to C, linked into one 32-bit host
on [pcrecomp](https://github.com/sp00nznet/pcrecomp)'s `native32` runtime.
DirectDraw is softdd, a software DirectDraw. No emulator, and the binary is not
patched.

![In a race in The City](docs/img/race-after.png)

## Status

**Work in progress. It boots through the intro and the menus into a Thrash Mode
race, and the bike drives and steers.** See **[docs/STATUS.md](docs/STATUS.md)**.

| Module | Base | Functions | What it is |
|---|---|---|---|
| `ROADRASH.EXE` | `0x00400000` | 3,243 | the whole game (Visual C++ 4, static CRT) |

0 lift errors, 0 unresolved imports. Multiplayer is switched off: the host
answers "not there" for the modem, the COM ports and Winsock.

## Build

You need your own Road Rash disc for Windows 95: the CD, its files, or a
BIN/CUE. This repository contains no game files and no generated source.

Double-click `Setup.cmd`. It checks the tools (Python, pefile, capstone, Visual
Studio 2022 C++) and finds the disc or asks for it (`-Disc E:\` or `-Cue
<file.cue>`). It copies `ROADRASH\` to `game\`, lifts, builds and makes a
shortcut. To do it by hand:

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

Until its changes reach main, this needs pcrecomp branch `roadrash`
(`native32_input_cursor`, and `RegFlushKey` in the private registry).

The default keys seen working are Up (throttle), Left (steer) and any key or
click to skip a video. `--headless` runs the game on a desktop of its own,
`--watchdog S` stops it after S seconds, `--shot S FILE.bmp` saves the game's
own frame, and `--click X,Y@S`, `--key VK@S` and `--hold VK@S:D` script input.
`--help` lists the rest.

## License

This repository's own code is MIT ([LICENSE](LICENSE)). Road Rash is
© Electronic Arts. None of its files, and nothing generated from them, is in
this repository ([NOTICE.md](NOTICE.md)).
