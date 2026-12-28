#!/usr/bin/env python3
"""make_art.py [--font GARAMOND.ttf] [--preview DIR]

Draws the Geomys+ artwork and writes it as resources:

  resources/geomys.r     the application icon, id 128: ICON, ICN#, icl4,
                         icl8, ics#, ics4, ics8 (blocks replaced in place)
  resources/about_art.r  'PICT' 200, the brushed-metal About panel

The icon is Micheal Waltz's compact Mac, in six colours and with a plus
on its screen. The panel follows the About box of Classic Media Center.
Its lettering is EB Garamond (SIL Open Font License); the font is only
needed to run this script. Needs Pillow.
"""
import argparse
import os
import random
import re
import struct

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
GEOMYS_R = os.path.join(ROOT, "resources", "geomys.r")
ABOUT_R = os.path.join(ROOT, "resources", "about_art.r")

# ---- the two system palettes ------------------------------------------

_V = [255, 204, 153, 102, 51, 0]
CLUT8 = [(r, g, b) for r in _V for g in _V for b in _V][:215]
_R = [0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11]
CLUT8 += [(x, 0, 0) for x in _R] + [(0, x, 0) for x in _R]
CLUT8 += [(0, 0, x) for x in _R] + [(x, x, x) for x in _R] + [(0, 0, 0)]
CLUT4 = [(255, 255, 255), (252, 243, 5), (255, 100, 2), (221, 8, 6),
         (242, 8, 132), (70, 0, 165), (0, 0, 212), (2, 171, 234),
         (31, 183, 20), (0, 100, 17), (86, 44, 5), (144, 113, 58),
         (192, 192, 192), (128, 128, 128), (64, 64, 64), (0, 0, 0)]
WHITE, BLACK = (255, 255, 255), (0, 0, 0)

# ---- icon --------------------------------------------------------------

# '#' outline, '.' case, ':' shaded case, ' ' screen, '-' outside
BIG = """
------##################--------
-----#..................#-------
----#....................#------
----#::                ::#------
----#:                  :#------
----#:                  :#------
----#:                  :#------
----#:                  :#------
----#:                  :#------
----#:                  :#------
----#:                  :#------
----#:                  :#------
----#:                  :#------
----#:                  :#------
----#::                ::#------
----#::::::::::::::::::::#------
----#....................#------
----#....................#------
----#....................#------
----#.............::::::.#------
----#....................#------
----#....................#------
----######################------
-----#..................#-------
------##################--------
""".split("\n")[1:-1]
BIG = ["-" * 32] + BIG + ["-" * 32] * 6      # as in the original: row 0 empty

SMALL = """
--#########-----
-#.........#----
#:         :#---
#:         :#---
#:         :#---
#:         :#---
#:         :#---
#:         :#---
#:::::::::::#---
#...........#---
#......::::.#---
#...........#---
#############---
-#.........#----
--#########-----
----------------
""".split("\n")[1:-1]

# green yellow orange red purple blue: plain, shaded, glow on the screen
CASE8 = [(0x66, 0xCC, 0x33), (0xFF, 0xCC, 0), (0xFF, 0x99, 0),
         (0xEE, 0, 0), (0x99, 0x33, 0x99), (0, 0x99, 0xFF)]
DARK8 = [(0x33, 0x99, 0), (0xCC, 0x99, 0), (0xCC, 0x66, 0),
         (0x99, 0, 0), (0x66, 0, 0x66), (0, 0x66, 0xCC)]
GLOW8 = [(0xCC, 0xFF, 0x99), (0xFF, 0xFF, 0x99), (0xFF, 0xCC, 0x99),
         (0xFF, 0x99, 0x99), (0xCC, 0x99, 0xCC), (0x99, 0xCC, 0xFF)]
CASE4 = [CLUT4[i] for i in (8, 1, 2, 3, 5, 7)]
DARK4 = [CLUT4[i] for i in (9, 11, 10, 3, 5, 6)]


def plus(x, y, big):
    """2: the plus itself, 1: its outline, 0: neither"""
    def on(x, y):
        if big:
            dx, dy = abs(x - 14.5), abs(y - 9.5)
            return min(dx, dy) < 1 and max(dx, dy) < 4
        dx, dy = abs(x - 6), abs(y - 4.5)
        return (dx < 1 and dy < 3) or (dy < 1 and dx < 3)
    if on(x, y):
        return 2
    near = any(on(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1))
    return 1 if near else 0


def icon(big, depth):
    """Rows of RGB or None (outside)."""
    art = BIG if big else SMALL
    top, bottom = (2, 24) if big else (1, 14)
    case, dark = (CASE8, DARK8) if depth == 8 else (CASE4, DARK4)
    out = []
    for y, line in enumerate(art):
        s = max(0, min(5, (y - top) * 6 // (bottom - top + 1)))
        row = []
        for x, ch in enumerate(line):
            if ch == "-":
                row.append(None)
            elif ch == "#":
                row.append(BLACK)
            elif ch == " ":
                p = plus(x, y, big)
                if big:
                    c = WHITE if p == 2 else BLACK if p else None
                else:
                    c = BLACK if p == 2 else None
                if c is None:
                    c = GLOW8[s] if depth == 8 else WHITE
                row.append(c)
            elif depth == 1:
                row.append(BLACK if ch == ":" else WHITE)
            else:
                row.append(dark[s] if ch == ":" else case[s])
        out.append(row)
    return out


def pack(rows, depth):
    pal = {1: [WHITE, BLACK], 4: CLUT4, 8: CLUT8}[depth]
    bits = "".join(format(pal.index(c) if c else 0, "0%db" % depth)
                   for r in rows for c in r)
    return int(bits, 2).to_bytes(len(bits) // 8, "big")


def mask(rows):
    return pack([[BLACK if c else WHITE for c in r] for r in rows], 1)


def rez(data, width=16):
    out = []
    for i in range(0, len(data), width):
        h = data[i:i + width].hex().upper()
        out.append('\t$"%s"' % " ".join(h[j:j + 4]
                                        for j in range(0, len(h), 4)))
    return "\n".join(out)


def write_icons():
    s = open(GEOMYS_R, encoding="mac_roman", newline="").read()
    b1, s1 = icon(True, 1), icon(False, 1)
    new = {
        "ICON": pack(b1, 1),
        "ICN#": pack(b1, 1) + mask(b1),
        "icl4": pack(icon(True, 4), 4),
        "icl8": pack(icon(True, 8), 8),
        "ics#": pack(s1, 1) + mask(s1),
        "ics4": pack(icon(False, 4), 4),
        "ics8": pack(icon(False, 8), 8),
    }
    for t, d in new.items():
        pat = re.compile(r"(data '%s' \(128\) \{\n).*?(\n\};)" % re.escape(t),
                         re.S)
        s, n = pat.subn(lambda m: m.group(1) + rez(d) + m.group(2), s)
        assert n == 1, t
    open(GEOMYS_R, "w", encoding="mac_roman", newline="").write(s)


# ---- About panel -------------------------------------------------------

W, H = 400, 296
Z = 4                       # shapes are drawn 4x and scaled down
INK, LINK, LCD_INK = (30, 30, 28), (31, 79, 184), (36, 54, 26)


def metal():
    """Brushed metal in long runs of one grey, so that it packs well."""
    rnd = random.Random(1436)
    im = Image.new("RGB", (W, H))
    d = ImageDraw.Draw(im)
    for y in range(H):
        base = 222 - y * 30 // H
        x = -rnd.randrange(120)
        while x < W:
            n = rnd.randrange(60, 200)
            g = base + rnd.choice((-5, -3, -2, 0, 0, 0, 2, 3, 5))
            d.line((x, y, x + n, y), fill=(g, g, g + 1))
            x += n
    return im


def paste_shape(im, box, radius, top, bottom, edge, shine=False):
    l, t, r, b = box
    w, h = (r - l) * Z, (b - t) * Z
    g = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(g)
    for y in range(h):
        k = y / (h - 1)
        d.line((0, y, w, y), fill=tuple(int(a + (c - a) * k)
                                        for a, c in zip(top, bottom)))
    if shine:
        s = Image.new("L", (w, h), 0)
        ImageDraw.Draw(s).rounded_rectangle(
            (4 * Z, 1.5 * Z, w - 4 * Z, h * 0.48), h * 0.24, fill=130)
        g.paste(Image.new("RGB", (w, h), WHITE), (0, 0), s)
    ImageDraw.Draw(g).rounded_rectangle((0, 0, w - 1, h - 1), radius * Z,
                                        outline=edge, width=Z)
    m = Image.new("L", (w, h), 0)
    ImageDraw.Draw(m).rounded_rectangle((0, 0, w - 1, h - 1), radius * Z,
                                        fill=255)
    size = (r - l, b - t)
    im.paste(g.resize(size, Image.LANCZOS), (l, t),
             m.resize(size, Image.LANCZOS))


def panel(font_path):
    im = metal()
    d = ImageDraw.Draw(im)
    d.rectangle((0, 0, W - 1, H - 1), outline=(84, 84, 84))
    d.line((1, 1, W - 2, 1), fill=(248, 248, 248))
    d.line((1, 1, 1, H - 2), fill=(236, 236, 236))
    d.line((2, 26, W - 3, 26), fill=(180, 180, 180))
    d.line((2, 27, W - 3, 27), fill=(240, 240, 240))
    # round close button
    paste_shape(im, (9, 7, 21, 19), 6, (120, 120, 120), (190, 190, 190),
                (60, 60, 60))
    d.line((13, 11, 17, 15), fill=(40, 40, 40))
    d.line((13, 15, 17, 11), fill=(40, 40, 40))
    # bezel, screws and LCD
    paste_shape(im, (20, 36, 380, 128), 8, (212, 212, 208), (200, 200, 196),
                (107, 107, 104))
    paste_shape(im, (32, 44, 368, 120), 4, (162, 210, 146), (176, 218, 160),
                (110, 143, 85))
    for x in (24, 372):
        for y in (40, 120):
            paste_shape(im, (x, y, x + 4, y + 4), 2, (130, 130, 126),
                        (107, 107, 104), (107, 107, 104))
    def text(s, size, base, color, cx=None, x=None, underline=False):
        f = ImageFont.truetype(font_path, size)
        w = d.textlength(s, font=f)
        if x is None:
            x = cx - w / 2
        x = round(x)
        d.text((x, base), s, font=f, fill=color, anchor="ls")
        if underline:
            d.line((x, base + 2, x + round(w), base + 2), fill=color)
    c = W // 2
    text("About Geomys+", 15, 18, INK, c)
    text("Geomys+", 34, 78, LCD_INK, x=122)
    text("A small-internet browser for old Macs", 15, 149, INK, c)
    text("by smithwicks-red", 15, 168, INK, c)
    text("github.com/smithwicks-red/geomys-plus", 15, 185, LINK, c,
         underline=True)
    text("smithwicks.freeshell.net", 15, 202, LINK, c, underline=True)
    text("Built on Geomys, the Gopher browser by Micheal Waltz", 15, 226,
         INK, c)
    text("github.com/ecliptik/geomys", 15, 243, LINK, c, underline=True)
    text("Built with AI assistance (Claude)", 14, 279, INK, x=20)
    paste_shape(im, (210, 262, 290, 286), 12, (250, 250, 250),
                (206, 206, 206), (110, 110, 110), True)
    paste_shape(im, (300, 262, 380, 286), 12, (60, 120, 220),
                (130, 190, 250), (30, 70, 150), True)
    text("Credits", 15, 279, INK, 250)
    text("OK", 15, 279, INK, 340)
    return im


def packbits(row):
    out = bytearray()
    i = 0
    n = len(row)
    while i < n:
        run = 1
        while i + run < n and run < 128 and row[i + run] == row[i]:
            run += 1
        if run > 2:
            out += bytes((257 - run, row[i]))
            i += run
            continue
        j = i
        while j < n and j - i < 128 and not (
                j + 2 < n and row[j] == row[j + 1] == row[j + 2]):
            j += 1
        out += bytes((j - i - 1,)) + row[i:j]
        i = j
    return bytes(out)


def pict(im):
    # The icon, twice its size, keeps its exact colours: they get their
    # own places at the end of the palette
    rows = icon(True, 8)
    mine = sorted({c for r in rows for c in r if c})
    q = im.quantize(256 - len(mine), Image.MEDIANCUT, dither=Image.NONE)
    n = q.getextrema()[1] + 1
    pal = q.getpalette()[:n * 3]
    for y, r in enumerate(rows):
        for x, c in enumerate(r):
            for k in range(4 if c else 0):
                q.putpixel((42 + x * 2 + k % 2, 57 + y * 2 + k // 2),
                           n + mine.index(c))
    for c in mine:
        pal += c
    n += len(mine)
    q.putpalette(pal)
    w, h = q.size
    rect = struct.pack(">4h", 0, 0, h, w)
    o = rect + b"\0\x11\x02\xFF"
    o += b"\x0C\0" + struct.pack(">hh4lL", -1, -1, 0, 0, w << 16, h << 16, 0)
    o += b"\0\x01" + struct.pack(">h", 10) + rect
    o += b"\0\x98" + struct.pack(">H", w | 0x8000) + rect
    o += struct.pack(">hhlLLhhhhlll", 0, 0, 0, 72 << 16, 72 << 16, 0, 8, 1,
                     8, 0, 0, 0)
    o += struct.pack(">LHH", 0, 0, n - 1)
    for i in range(n):
        o += struct.pack(">4H", i, *(v * 257 for v in pal[i * 3:i * 3 + 3]))
    o += rect + rect + b"\0\0"
    raw = q.tobytes()
    for y in range(h):
        p = packbits(raw[y * w:y * w + w])
        o += struct.pack(">H", len(p)) + p
    if len(o) & 1:
        o += b"\0"
    o += b"\0\xFF"
    return struct.pack(">H", (len(o) + 2) & 0xFFFF) + o, q.convert("RGB")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--font")
    ap.add_argument("--preview")
    a = ap.parse_args()
    write_icons()
    if a.font:
        data, seen = pict(panel(a.font))
        with open(ABOUT_R, "w") as f:
            f.write("/* Made by scripts/art/make_art.py; do not edit. The "
                    "About panel.\n * Lettering: EB Garamond, SIL Open Font "
                    "License 1.1. */\n\ndata 'PICT' (200, \"About\", "
                    "purgeable) {\n%s\n};\n" % rez(data, 32))
        print("PICT 200: %d bytes" % len(data))
    if a.preview:
        if a.font:
            seen.resize((W * 2, H * 2), 0).save(
                os.path.join(a.preview, "about.png"))
        o = Image.new("RGB", (1050, 560), (221, 221, 221))
        x = 5
        for depth in (8, 4, 1):
            for big, px, py in ((True, 8, 5), (False, 8, 290), (True, 2, 440),
                                (False, 1, 520)):
                for j, row in enumerate(icon(big, depth)):
                    for i, c in enumerate(row):
                        if c:
                            o.paste(c, (x + i * px, py + j * px,
                                        x + i * px + px, py + j * px + px))
            x += 350
        o.save(os.path.join(a.preview, "icons.png"))


if __name__ == "__main__":
    main()
