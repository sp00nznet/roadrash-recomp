# Contributing

Issues and pull requests are welcome.

- Never commit game files: nothing from `game\`, `cd\` or `work\`, and no
  lifted C (`src/recomp/gen/`). `.gitignore` covers them; check `git status`
  anyway.
- Screenshots come from the game's own surface (`--shot`), never from the screen.
- No IDA or other commercial tools; pcrecomp's own pipeline only.
- Fixes that help other recomps go to pcrecomp, not here.
- Contributions must be your own work or MIT-compatible.

Before a pull request:

1. `py -3 run_lift.py` reports 0 lift errors.
2. `build\roadrash.exe` (dry run) prints 0 unresolved imports.
3. The race run in docs/STATUS.md still drives.
