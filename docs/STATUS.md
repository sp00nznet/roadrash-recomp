# Status

Updated 2026-12-22. All runs were muted and headless on a netlab VM.

| | |
|---|---|
| Boots | Intro video, credits, main menu, Thrash Mode track select, start video, then a race in The City |
| Input | Scripted. Clicks work the menus; Up drives, Left steers. The rider crashed into a wall, got up and remounted |
| Speed | 60 fps and 60.0 simulation ticks a second in a race (640x480, /O1) |
| Video | All the intro and start AVIs seen so far play at 15 fps |
| Sound | Buffers are created and the meter sees a signal once at the race start. Not listened to |
| Build | netlab farm, `--slot roadrash`, clang-cl /O1 |
| Lift | 3,243 functions, 0 errors, 36 without a terminator, 10 with catch resumes, 33 files |

Track select, then the same race 19 s apart with the throttle held:

![Track select](img/thrash-menu.png)
![Race start](img/race-before.png) ![19 s later](img/race-after.png)

The control run: the same script without the throttle, at the same moment as the
second picture. The bike is still on the start line.

![No throttle](img/race-no-throttle.png)

Left held for 1.2 s from 20 s: before, then 1 s later; below, the crash and the remount.

![Steering](img/steer-left.png)

Every image is the game's own surface (softdd's `--shot`), never a screen read.

## Not done or not tested

- No race has been finished. Big Game mode, saves and the other four courses
  have not been tried.
- Sound has not been heard by anyone.
- Every run was headless, so the visible window has not been tried.
- `Setup.cmd` has not been run end to end. `tools/disc.py` has: its output
  matched a separate unpack of the same disc, all 849 files.
- Of the driving keys only Up and Left were tried.
- The gap figure beside the up arrow on the dashboard is drawn very dark. We
  have not checked whether the original does the same.
- `fnstenv`/`fldenv` are not lifted (2 each). They sit in the C runtime's
  workaround for the Pentium FDIV bug, next to `fprem`.

## Speed

The race does not depend on the CPU's speed. The loop at `0x4163D0` reads
`QueryPerformanceCounter`, works out how many 1/60 s ticks are due, and runs up
to 20 of them for each frame it draws. `0x482B6C` counts the ticks, and `--fps`
prints their rate:

| `ROADRASH_FPS` (our cap on frames) | Frames a second | Ticks a second |
|---|---|---|
| 60 (default) | 60.0 | 60.0 |
| 20 | 20.0 | 60.0 |
| 0 (no cap) | 60.0 | 60.0 |

With our cap off the game still stops at 60, because it waits for the next tick.

## The CD check

`0x4497C0` tries A: to Z: for a drive where `GetDriveTypeA` says CD-ROM and
`\RoadRash\Text\enu.dll` exists. The host gives the player's disc folder a
free letter (R: and up) with `DefineDosDevice` for the run, answers
`DRIVE_CDROM` for it, and removes it on the way out. Nothing is patched.

`RASHME.EXE`, the disc's launcher, only finds the install folder and starts
`RoadRash.exe`, passing on `-s <save file>` if it was given one. It is not needed.

## Videos and music

- `VIDEO\*.AVI` are Cinepak, 320x192 at 15 fps, with IMA ADPCM stereo sound.
  **The game does not decode them itself**: it sends MCI `avivideo` commands.
  MCI's own window never finished under `--headless`, so `src/runtime/avi.c`
  answers the commands with Video for Windows.
- `*.RRA` music is 8-bit stereo 22,050 Hz WAV, streamed through DirectSound.
  Race music is MIDI through `midiStream`.
- `AWEMAN32.dll` ordinal 2 loads AWE32 SoundFonts. The disc has the DLL, but it
  needs a Windows 9x 16-bit driver, so the host answers "failed".

## Registry

Settings are under `HKLM\SOFTWARE\Electronic Arts\RoadRash 95`. The host serves
them from `work\registry.reg` through pcrecomp's private registry, so the real
one is never touched. `CheckDialup` is seeded with 0 to skip the dial-up
networking check.

## Running it

```
build\roadrash.exe --run --headless --watchdog 50 --fps ^
  --click 320,240@3 --click 320,240@5 --click 80,450@7 --click 80,435@10 ^
  --click 320,240@12 --hold 0x26@14:30 --shot 17 a.bmp --shot 36 b.bmp
```

The clicks skip the intro and the credits, choose Thrash Mode and The City, and
skip the start video. `tools/box.sh` runs this on the test VM. It uses a
scheduled task in the logged-on session, because the menus draw in `WM_PAINT`
and a program started over SSH never gets one.
