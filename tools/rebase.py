#!/usr/bin/env python3
"""Copy the module Road Rash runs into work/rebased/, where the lift reads it.

Road Rash is one exe (ROADRASH.EXE, Visual C++ 4, linked at 0x00400000).
Nothing is relocated: the step exists so the layout matches the multi-module
recomps.

    py -3 tools/rebase.py            # game/ -> work/rebased/
"""
import os
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

# module -> base. Keep in step with src/runtime/host.c.
MODULES = {'ROADRASH.EXE': 0x00400000}


def main():
    out = os.path.join(ROOT, 'work', 'rebased')
    os.makedirs(out, exist_ok=True)
    for name in MODULES:
        shutil.copyfile(os.path.join(ROOT, 'game', name), os.path.join(out, name))
        print(name)


if __name__ == '__main__':
    main()
