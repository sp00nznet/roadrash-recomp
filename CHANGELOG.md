# Changelog

## Unreleased

- 2026-12-22: first lift and boot. `ROADRASH.EXE` (Visual C++ 4, linker 3.0):
  3,243 functions, 0 lift errors, 0 unresolved imports, built at /O1 on the
  netlab farm.
- The intro, credits, main menu, Thrash Mode track select and a race in The
  City run. Holding Up drives the bike and Left steers it.
- Videos: the game hands its Cinepak AVIs to Windows MCI. `src/runtime/avi.c`
  answers those commands with Video for Windows and draws into softdd.
- The CD check is answered from the player's own disc at a temporary CD-ROM
  letter. `tools/disc.py` unpacks a BIN/CUE.
- Settings live in `work\registry.reg` through pcrecomp's private registry.
- The modem, COM ports, Winsock and `CreateProcess` are refused.
