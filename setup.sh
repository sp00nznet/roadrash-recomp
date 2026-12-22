#!/bin/sh
# There is no Linux or macOS build of the Road Rash recomp yet. The host runs
# on pcrecomp's native32, which is MSVC x86 inline assembly. See README.md.
echo "Road Rash recomp: no Linux or macOS build yet (native32 needs MSVC on Windows)." >&2
exit 1
