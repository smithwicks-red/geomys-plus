#!/usr/bin/env python3
"""Render a contact sheet PNG and one GIF per animation into out/."""
import os
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "out")
NAMES = ["gopher", "gemini", "finger", "spartan", "nex", "pint", "star"]
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
# Monaco 9 cells are 6 x 11; drawn here at twice that.
CW, CH = 12, 22


def frames():
    subprocess.run(["make", "-s", "-C", HERE, "test_loadanim"], check=True)
    text = subprocess.run([os.path.join(HERE, "test_loadanim"), "dump"],
                          check=True, capture_output=True, text=True).stdout
    lines = text.splitlines()
    anims = [[] for _ in NAMES]
    i = 0
    while i < len(lines):
        kind, _, rows = (int(v) for v in lines[i][1:].split())
        anims[kind].append(lines[i + 1:i + 1 + rows])
        i += 1 + rows
    return anims


def render(rows, font):
    img = Image.new("L", (40 * CW + 16, len(rows) * CH + 10), 255)
    d = ImageDraw.Draw(img)
    for r, row in enumerate(rows):
        for c, ch in enumerate(row):
            d.text((8 + c * CW, 5 + r * CH), ch, font=font, fill=0)
    d.rectangle([0, 0, img.width - 1, img.height - 1], outline=0)
    return img


def main():
    os.makedirs(OUT, exist_ok=True)
    font = ImageFont.truetype(FONT, 19)
    anims = frames()
    for name, anim in zip(NAMES, anims):
        imgs = [render(f, font) for f in anim]
        # GIF delays are whole 10 ms units: 120 ms is about 8 a second
        imgs[0].save(os.path.join(OUT, name + ".gif"), save_all=True,
                     append_images=imgs[1:], duration=120, loop=0)
        sheet = Image.new("L", (imgs[0].width * 3 + 20,
                                (imgs[0].height + 20) *
                                ((len(imgs) + 2) // 3)), 200)
        d = ImageDraw.Draw(sheet)
        for i, im in enumerate(imgs):
            x = (i % 3) * (im.width + 10)
            y = (i // 3) * (im.height + 20)
            d.text((x + 4, y + 2), "%s %d" % (name, i), font=font, fill=0)
            sheet.paste(im, (x, y + 20))
        sheet.save(os.path.join(OUT, name + "-frames.png"))

    # overview: four moments of each animation
    w, h = render(anims[1][0], font).size
    over = Image.new("L", (w * 4 + 30, len(NAMES) * (h + 26)), 255)
    d = ImageDraw.Draw(over)
    for k, (name, anim) in enumerate(zip(NAMES, anims)):
        y = k * (h + 26)
        d.text((4, y + 2), name, font=font, fill=0)
        picks = [0, 1, 2, 3] if name == "gopher" else \
            [len(anim) * i // 8 for i in (0, 1, 2, 7)]
        if name == "gopher":
            picks = [8, 9, 10, 11]
        for i, n in enumerate(picks):
            over.paste(render(anim[n], font), (i * (w + 10), y + 22))
    over.save(os.path.join(OUT, "contact-sheet.png"))
    print(OUT)


if __name__ == "__main__":
    sys.exit(main())
