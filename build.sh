#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build MINO-LAB: fm1-dock (the submodule, pinned) as a solo app with module/ as its one synth.
#   ./build.sh                 -> build/mino-lab.fwsc
#   ./build.sh --release 0.1   -> build/mino-lab-0.1.fwsc (the version on the screen)
# Needs JieLi's Linux toolchain ($JIELI_TOOLCHAIN) and the AC79 SDK ($AC79_SDK), as fm1-dock does
# (fm1-dock/tools/get_toolchain.sh). The GitHub release workflow (.github/workflows/release.yml) brings both.
set -e
cd "$(dirname "$0")"
REL=""
if [ "$1" = "--release" ]; then REL="$2"; fi
# fm1-dock, pinned (no submodule needed: a plain copy of this folder builds too)
FM1_DOCK_COMMIT=b3e87ec4423fd5ee58821a9bbdc4764727a022bd
if [ ! -f fm1-dock/tools/build.py ]; then
    rm -rf fm1-dock
    git clone -q https://github.com/joakimeriksson/fm1-dock fm1-dock
    git -C fm1-dock checkout -q "$FM1_DOCK_COMMIT"
fi
# every short FM-1_9NN identity is taken on the Firmware Hub: let fm1-dock's build.py accept FM-1_9 + 2-7 digits
sed -i.orig 's/FM-1_9\\d\\d", a.identity)/FM-1_9\\d{2,7}", a.identity)/' fm1-dock/tools/build.py
grep -q 'FM-1_9\\d{2,7}' fm1-dock/tools/build.py || { echo "build.sh: could not widen the identity check"; exit 1; }
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
python3 fm1-dock/tools/build.py --modules "$PWD/module" --name mino-lab --app-name MINO-LAB \
    --identity FM-1_96410 ${REL:+--release "$REL"}
mkdir -p build
cp fm1-dock/build/mino-lab*.fwsc build/
ls -l build/*.fwsc
