#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build MINO-LAB: fm1-dock (fm1-dock/, from a pinned commit) as a solo app with module/ as its one synth.
#   ./build.sh                 -> build/mino-lab.fwsc
#   ./build.sh --release 0.1   -> build/mino-lab-0.1.fwsc (the version on the screen)
# Needs JieLi's Linux toolchain ($JIELI_TOOLCHAIN) and the AC79 SDK ($AC79_SDK), as fm1-dock does
# (fm1-dock/tools/get_toolchain.sh). The GitHub release workflow (.github/workflows/release.yml) brings both.
set -e
cd "$(dirname "$0")"
REL=""
if [ "$1" = "--release" ]; then REL="$2"; fi
# fm1-dock/: the parts of fm1-dock the build uses, in this repository (fm1-dock/VENDORED.md); its build.py takes
# MINO-LAB's long identity (every short FM-1_9NN one is taken on the Firmware Hub)
grep -q 'FM-1_9\\d{2,7}' fm1-dock/tools/build.py || { echo "build.sh: fm1-dock/tools/build.py lacks the identity change"; exit 1; }
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
python3 fm1-dock/tools/build.py --modules "$PWD/module" --name mino-lab --app-name MINO-LAB \
    --identity FM-1_96410 ${REL:+--release "$REL"}
mkdir -p build
cp fm1-dock/build/mino-lab*.fwsc build/
ls -l build/*.fwsc
