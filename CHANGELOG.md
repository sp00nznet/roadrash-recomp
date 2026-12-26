# Changelog

## [0.1.0] - 2026-12-25

- 2026-12-25: Setup takes an `.iso`, or a folder with an image in it.
  `launcher/launcher.json` for the recomp launcher.
- 2026-12-23: a window of the player's own: F11 fullscreen, F12 scaling, F9
  vivid color, F10 settings, `roadrash.ini`. `--classic` is the original look.
- The race is drawn at 1280x960 or 2560x1920 and in 16:9 by the game's own
  renderer.
- An Xbox controller, remappable in `controller.ini`.
- Loading, saving and the game's other dialogs open over the window.
- Fixed: the gap figure on the dashboard was nearly black. It is red behind and
  green ahead.
- All five courses finished; Big Game mode, a save and a load; both 320x240
  modes; `Setup.cmd` end to end.
- 2026-12-22: first lift and boot. `ROADRASH.EXE` (Visual C++ 4, linker 3.0):
  3,243 functions, 0 lift errors, 0 unresolved imports, built at /O1.
- The intro, credits, main menu, Thrash Mode track select and a race in The
  City run. Holding Up drives the bike and Left steers it.
- Videos: the game hands its Cinepak AVIs to Windows MCI. `src/runtime/avi.c`
  answers those commands with Video for Windows and draws into softdd.
- The CD check is answered from the player's own disc at a temporary CD-ROM
  letter. `tools/disc.py` unpacks a BIN/CUE.
- Settings live in `work\registry.reg` through pcrecomp's private registry.
- The modem, COM ports, Winsock and `CreateProcess` are refused.
