#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Firmware Hub card picture: docs/card.png (480 x 480), the minotaur (assets/mino-lab.png) over the maze
(docs/screen.png, darkened) and the title as the FM-1 draws it (docs/splash.png)."""
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from gen_sprites import load_art  # noqa: E402

S = 480
shot = Image.open(ROOT / "docs" / "screen.png").convert("RGB")
m = shot.crop((12, 26, 228, 152))                                      # the maze alone (216 x 126), no panel
k0 = 4                                                                  # walls 4x: a 864 x 504 maze, its middle
m = m.resize((m.width * k0, m.height * k0), Image.NEAREST)
m = m.crop(((m.width - S) // 2, (m.height - S) // 2, (m.width - S) // 2 + S, (m.height - S) // 2 + S))
maze = Image.eval(m, lambda v: int(v * 0.42))                          # the maze, in the dark
card = maze.convert("RGBA")

shade = Image.new("L", (S, S), 0)                                       # a pool of shadow under the minotaur
ImageDraw.Draw(shade).ellipse((70, 40, 410, 400), fill=150)
card = Image.composite(Image.new("RGBA", (S, S), (6, 4, 8, 255)), card, shade.filter(ImageFilter.GaussianBlur(40)))

w, h, _, rgb = load_art(ROOT / "assets" / "mino-lab.png")
k = 11                                                                   # 32 px -> 352 px
art = Image.new("RGBA", (w * k, h * k), (0, 0, 0, 0))
for y in range(h):
    for x in range(w):
        if rgb[y][x]:
            art.paste(rgb[y][x] + (255,), (x * k, y * k, x * k + k, y * k + k))
glow = Image.new("RGBA", art.size, (236, 176, 60, 0))                    # a faint torch glow round its edge
glow.putalpha(art.getchannel("A").filter(ImageFilter.MaxFilter(9)).filter(ImageFilter.GaussianBlur(10)).point(lambda a: a * 45 // 255))
ax, ay = (S - art.width) // 2, 6
card.alpha_composite(glow, (ax, ay))
card.alpha_composite(art, (ax, ay))

splash = Image.open(ROOT / "docs" / "splash.png").convert("RGB")       # the title, in the FM-1's own font
title = splash.crop((40, 150, 200, 186)).resize((320, 72), Image.NEAREST).convert("RGBA")
title.putalpha(title.convert("L").point(lambda v: 255 if v > 60 else 0))
band = Image.new("RGBA", (S, 92), (8, 6, 10, 215))
card.alpha_composite(band, (0, S - 96))
card.alpha_composite(title, ((S - 320) // 2, S - 86))
card.convert("RGB").save(ROOT / "docs" / "card.png", optimize=True)
print("docs/card.png", (ROOT / "docs" / "card.png").stat().st_size, "bytes")
