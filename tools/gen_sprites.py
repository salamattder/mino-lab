#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""MINO-LAB's pixel art -> module/sprites.h (RGB565 palettes + index maps), and docs/sprites.png to look at.
Every sprite is drawn here as text: one character a pixel, '.' transparent."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

PAL = {
    'H': (236, 222, 184), 'h': (168, 148, 108),             # horn, its shade
    'D': (34, 18, 12), 'B': (122, 64, 32), 'b': (84, 42, 20),  # outline, fur, dark fur
    'E': (235, 32, 20), 'W': (255, 226, 120),              # eye, its glint
    'N': (176, 112, 82), 'n': (48, 24, 14),                # muzzle, nostril
    'R': (242, 192, 44),                                    # the nose ring
    'S': (232, 182, 140), 'T': (64, 112, 204), 't': (40, 70, 140),  # Theseus: skin, tunic
    'G': (206, 156, 62), 'C': (210, 42, 40), 'L': (96, 62, 30),     # helmet, crest, sandals/torch
    'F': (255, 150, 30), 'Y': (255, 236, 100),             # the torch's flame
}

MINO_BIG = [                                            # 24 x 24, the splash (drawn x5)
    "H......................H",
    "Hh....................hH",
    "HHh..................hHH",
    ".HHh................hHH.",
    ".hHHh..............hHHh.",
    "..hHHh............hHHh..",
    "...hHHhDDDDDDDDDDhHHh...",
    "....hHDBBBBBBBBBBDHh....",
    ".bb..DBBBBBBBBBBBBD..bb.",
    "bbbbDBBBBBBBBBBBBBBDbbbb",
    ".bbbDBBbbBBBBBBbbBBDbbb.",
    "..bbDBEEWbBBBBbEEWBDbb..",
    "....DBbEEbBBBBbEEbBD....",
    "....DBBBBBBbbBBBBBBD....",
    "....DBBBBBBbbBBBBBBD....",
    ".....DBBBBNNNNBBBBD.....",
    ".....DBBBNNNNNNBBBD.....",
    ".....DBBNNNNNNNNBBD.....",
    "......DNNnNNNNnNND......",
    "......DNnnNNNNnnND......",
    "......DNNNNNNNNNND......",
    ".......DNNRRRRNND.......",
    "........DDRDDRDD........",
    "..........RRRR..........",
]

MINO = [                                                # 14 x 14, the minotaur in the maze
    "H............H",
    "Hh..........hH",
    ".HhDDDDDDDDhH.",
    "..DBBBBBBBBD..",
    "bbDBBBBBBBBDbb",
    ".bDBEWBBEWBDb.",
    "..DBBBBBBBBD..",
    "..DBBNNNNBBD..",
    "...DNnNNnND...",
    "...DNNNNNND...",
    "....DRRRRD....",
    ".....R..R.....",
    "......RR......",
    "..............",
]

HERO = [                                                # 14 x 14, Theseus with his torch
    "....CCC.....Y.",
    "...GGGGG...YF.",
    "...GSSSG...FY.",
    "...GSSSG...F..",
    "....SSS....L..",
    "..TTTTTTT.SL..",
    ".STTTTTTTS.L..",
    ".S.TTTTT......",
    "...tTTTt......",
    "...TTtTT......",
    "...S...S......",
    "...S...S......",
    "..LL...LL.....",
    "..............",
]


def check(name, art):
    w = len(art[0])
    for i, r in enumerate(art):
        assert len(r) == w, f"{name} row {i}: {len(r)} != {w}"
        for ch in r:
            assert ch == '.' or ch in PAL, f"{name}: '{ch}'"
    return w, len(art)


def rgb565(c):
    r, g, b = c
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)


def load_art(path, size=None):
    """A pixel-art PNG -> (w, h, RGB565 pixels, 0 transparent). Its flat background (the corners' colour, flooded in
    from the edges) is taken away; with size, it is boxed down to size x size (a pixel shows when most of its box does)."""
    from PIL import Image
    im = Image.open(path).convert("RGBA")
    w, h = im.size
    px = im.load()
    bg = px[0, 0][:3]
    clear = set()
    todo = [(x, y) for x in range(w) for y in (0, h - 1)] + [(x, y) for y in range(h) for x in (0, w - 1)]
    while todo:
        x, y = todo.pop()
        if (x, y) in clear or not (0 <= x < w and 0 <= y < h) or px[x, y][3] < 128:
            if 0 <= x < w and 0 <= y < h and px[x, y][3] < 128 and (x, y) not in clear:
                clear.add((x, y))
                todo += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
            continue
        if max(abs(a - b) for a, b in zip(px[x, y][:3], bg)) > 6:
            continue
        clear.add((x, y))
        todo += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    near = lambda c: max(abs(a - b) for a, b in zip(c[:3], bg)) <= 25  # its enclosed pockets too (between the arms)
    rgb = [[None if (x, y) in clear or near(px[x, y]) else px[x, y][:3] for x in range(w)] for y in range(h)]
    if size:
        f = w // size
        small = []
        for y in range(size):
            row = []
            for x in range(size):
                box = [rgb[y * f + j][x * f + i] for j in range(f) for i in range(f)]
                solid = [c for c in box if c]
                if len(solid) * 2 < len(box):
                    row.append(None)
                else:                                   # the box's darkest solid pixel keeps the outlines
                    row.append(min(solid, key=lambda c: c[0] + c[1] + c[2]) if len(solid) < len(box) else
                               tuple(sum(c[k] for c in solid) // len(solid) for k in range(3)))
            small.append(row)
        rgb, w, h = small, size, size
    data = [0 if c is None else (rgb565(c) or 0x0821) for r in rgb for c in r]
    return w, h, data, rgb


def main():
    keys = sorted(PAL)
    idx = {k: i + 1 for i, k in enumerate(keys)}        # 0: transparent
    out = ["/* SPDX-License-Identifier: GPL-3.0-only */",
           "/* generated by tools/gen_sprites.py: do not edit */",
           "#ifndef MINO_SPRITES_H", "#define MINO_SPRITES_H", "#include <stdint.h>",
           "static const uint16_t SPR_PAL[%d] = {0, %s};" % (len(keys) + 1,
                                                          ", ".join("0x%04X" % rgb565(PAL[k]) for k in keys))]
    sheets = []
    for name, art in (("MINO_BIG", MINO_BIG), ("MINO", MINO), ("HERO", HERO)):
        w, h = check(name, art)
        data = [0 if ch == '.' else idx[ch] for r in art for ch in r]
        out.append(f"#define {name}_W {w}\n#define {name}_H {h}")
        out.append(f"static const uint8_t {name}[{w * h}] = {{" + ",".join(map(str, data)) + "};")
        sheets.append((name, art, w, h))
    arts = []
    for name, size in (("ART", None),):                  # assets/mino-lab.png (the user's): the splash
        w, h, data, rgb = load_art(ROOT / "assets" / "mino-lab.png", size)
        out.append(f"#define {name}_W {w}\n#define {name}_H {h}")
        out.append(f"static const uint16_t {name}[{w * h}] = {{" + ",".join("0x%04X" % v for v in data) + "};")
        arts.append((name, rgb, w, h))
    out.append("#endif")
    (ROOT / "module" / "sprites.h").write_text("\n".join(out) + "\n")

    try:
        from PIL import Image
    except ImportError:
        return
    scale = 8
    W = sum(w for _, _, w, _ in sheets) * scale + 40
    Hh = max(h for _, _, _, h in sheets) * scale + 20
    img = Image.new("RGB", (W, Hh), (20, 18, 26))
    x = 10
    for name, art, w, h in sheets:
        for j, r in enumerate(art):
            for i, ch in enumerate(r):
                if ch != '.':
                    for dy in range(scale):
                        for dx in range(scale):
                            img.putpixel((x + i * scale + dx, 10 + j * scale + dy), PAL[ch])
        x += w * scale + 10
    big = Image.new("RGB", (32 * 8 + 20, 32 * 8 + 20), (20, 18, 26))
    x = 10
    for name, rgb, w, h in arts:
        s = 8
        for j in range(h):
            for i in range(w):
                if rgb[j][i]:
                    for dy in range(s):
                        for dx in range(s):
                            big.putpixel((x + i * s + dx, 10 + j * s + dy), rgb[j][i])
        x += w * s + 10
    (ROOT / "docs").mkdir(exist_ok=True)
    big.save(ROOT / "docs" / "art.png")
    img.save(ROOT / "docs" / "sprites.png")


if __name__ == "__main__":
    main()
