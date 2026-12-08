#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# MINO-LAB on this computer (tests/host.c): every factory sound played, the screens as PNG, the sound as WAV.
# Fails on a crash, on undefined behaviour or a bad memory access (the sanitisers), on clipping or on silence.
set -e
cd "$(dirname "$0")/.."
# fm1-dock, pinned (no submodule needed: a plain copy of this folder builds too)
FM1_DOCK_COMMIT=b3e87ec4423fd5ee58821a9bbdc4764727a022bd
if [ ! -f fm1-dock/tools/build.py ]; then
    rm -rf fm1-dock
    git clone -q https://github.com/joakimeriksson/fm1-dock fm1-dock
    git -C fm1-dock checkout -q "$FM1_DOCK_COMMIT"
fi
mkdir -p build/host
FL="-Imodule -Ifm1-dock/firmware/dock -Ifm1-dock/firmware/gen -Wall -Wno-unused-function -Wno-missing-field-initializers -Wdouble-promotion -Werror=double-promotion"
cc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all $FL -o build/host/check tests/host.c -lm
cc -O2 $FL -o build/host/run tests/host.c -lm
build/host/check build/host/demo tests/demo.txt > build/host/demo.log 2>&1
build/host/run build/host/presets tests/presets.txt | tee build/host/presets.log
python3 - <<'PY'
import math, re, struct, sys, wave
from pathlib import Path
log = Path("build/host/presets.log").read_text()
m = re.search(r"clipped samples (\d+)", log)
if not m or int(m.group(1)):
    sys.exit("host: clipping")
w = wave.open("build/host/presets.wav")
n = w.getnframes()
s = struct.unpack("<%dh" % (n * 2), w.readframes(n))[0::2]
for i in range(12):                                     # each factory sound: 8 s, heard from 1 s in
    seg = s[int((1.5 + 8 * i) * 44100): int((7.5 + 8 * i) * 44100)]
    rms = math.sqrt(sum(x * x for x in seg) / len(seg))
    db = 20 * math.log10(rms / 32767 + 1e-12)
    print(f"sound {i + 1:2d}: {db:6.1f} dBFS rms")
    if db < -40:
        sys.exit(f"host: sound {i + 1} is silent")
try:
    from PIL import Image
    for p in sorted(Path("build/host").glob("*.ppm")):
        Image.open(p).save(p.with_suffix(".png"))
        p.unlink()
except ImportError:
    pass
print("host: ok")
PY
