# Status

Updated 2026-12-23. All runs were muted, on two netlab VMs without a GPU. The
window was tested on a VM's desktop, by scripted keys, mouse and controller.

| | |
|---|---|
| Boots | Intro video, credits, main menu, every menu tried |
| Thrash Mode | All five courses raced to the finish, results screen and back. The game's own AI rode (`--autoride`, at 4x speed) |
| Big Game | Rider choice, street, Klub, Schmooze, Bulletin Board, the bike shop, a race with prize money, a save, and a load in a new process |
| Race resolutions | 640x480, 320x240 and 320x240 inset, from Graphics Options |
| Window | F9, F10, F11, F12, mouse, closing it, `--classic`, the dialogs |
| Controller | Every default input seen in the race, through netlab's stand-in XInput |
| Speed on the VM | 60.0 ticks a second always; 53 frames a second at 640x480, 37 to 45 at 1704x960, 6.6 at 3408x1920 |
| Sound | The meter sees a signal in the menus and the race. Not listened to |
| Setup | `Setup.cmd -Yes -Cue` from a clean clone on a VM: 215 s, and the game it built races |
| Lift | 3,243 functions, 0 errors, nothing unimplemented, 33 files |

A Big Game race: 11th place, 70 dollars, and $800 has become $870.

![Finish, results, back at the Klub](img/biggame-race.png)

After another race (busted, so $400) the game was saved, closed, started again
and loaded; the save file holds the same 400:

![Loaded](img/biggame-loaded.png)

The two 320x240 modes:

![320x240 full screen and inset](img/320x240.png)

Every image is the game's own surface or the presenter's own picture
(`PRESENT_SHOT`), never a screen read.

## Not done or not tested

- Sound has not been heard by anyone.
- No race was won, so the winner's screens and level 2 were not seen. No bike
  was bought.
- Nobody has played it by hand, or on a real GPU or controller.
- 2560x1920 is heavy: the lifted rasterizer runs on one core.
- Closing the window ends the game at once. It does not ask about an unsaved
  Big Game; Go Home does.
- Multiplayer is off.

## More pixels, and a wider view

The race is a software rasterizer. It projects in 16.16 fixed point into a view
320 units wide and 240 high, and shifts to pixels only at the end: by 16 in the
320x240 mode and by 15 in the 640x480 one (`0x481FA8`, its mask at `0x481FF4`,
the clip rectangle at `0x4B7EB0`). `src/runtime/raster.c` shifts by 14 or 13
instead, so roads, buildings and sprites land on two or four times as many
pixels in each direction. Nothing is scaled up afterwards.

- The edge tables hold 480 rows, so a taller picture is drawn in bands of 480.
- The width of the view is one number (`0x46667C`, 320), which the projection
  centers on and the culling uses. 16:9 makes it 426: more at the sides.
- The horizon is a bitmap 640 wide. It is drawn again on each side.
- The dashboard, the horizon and the textures are 1996 bitmaps, doubled. The
  text is GDI's and is really drawn at the higher resolution.
- The two 320x240 modes, the menus and the videos are left alone.

## The gap figure

The figure by the arrow on the dashboard was nearly black in the first builds.
That was our bug. The code at `0x446F92` asks for red (behind) or green (ahead)
and GDI picks the nearest palette entry, but softdd's 8-bit DCs kept the
palette of the moment the surface was made. They now get the current one.

## The window

The game wants a topmost 640x480 popup, and its menus are child windows that
paint in `WM_PAINT`. So it always runs on a private desktop, as under
`--headless`, and `src/runtime/window.c` runs pcrecomp's presenter on a thread
of the player's desktop. Keys, mouse and controller come back as the messages
Windows would have sent.

Its dialogs are Windows' own and must open where the player is. Boxes and dialog
templates run on a thread of the player's desktop; the file dialogs run in a
second `roadrash.exe --file-dialog`, because the shell's own threads start on
the process's desktop, and picking a file hung.

## What the player does in a race

`--fps` logs the word at `0x4B7ED0` as `[ride]`: 1 throttle, 2 brake, 4 and 8
turn and lean left, 0x200 and 0x400 the same right, 0x10 nitro, 0x20 swing, 0x40
kick, 0x80 backhand, 0x100 off the bike, 0x800 to 0x4000 walking. The default keys
are at `0x466618`, one byte per action, in codes that a table for the keyboard's
language (`0x465FE8` for US English) gives each Windows key.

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
skip the start video. `tools/box.sh` runs this on a test VM, in a scheduled task
of the logged-on session, because the menus draw in `WM_PAINT` and a program
started over SSH never gets one. `--windowed` in the arguments shows the
player's window there, and `STEPS=` plays netlab's steps against it.
