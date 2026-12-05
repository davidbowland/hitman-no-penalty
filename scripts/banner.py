#!/usr/bin/env python3
"""Builds banner/<title>-banner.jpg, the image for the README and the mod page: four
screenshots from banner/shots/ in a 2x2 grid with the title and tagline in a box at the
center. banner/shots/ is gitignored; copy the screenshots there yourself. The banner is
committed.

Usage: scripts/banner.py   (run from anywhere; paths are relative to the repository)

packaging/banner.json holds title, tagline, and shots, a list of four {file, crop, note}
in grid order (top-left, top-right, bottom-left, bottom-right). file is a name in
banner/shots/; crop is [left, top, right, bottom] in screenshot pixels and should be
close to 16:9; note says what the shot shows and isn't drawn. The title box covers each
tile's corner nearest the center, so crop so that nothing important sits there.
"""

import json
import os
import sys

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit("Pillow is required: python3 -m pip install Pillow")

WIDTH, HEIGHT = 1920, 1080
GAP = 6
BOX_W, BOX_H = 700, 250
RED = (250, 0, 12)  # the title bar of the mod windows in the screenshots
FONTS = [
    ("/System/Library/Fonts/Avenir Next Condensed.ttc", 8, 2),  # Heavy, Demi Bold
    ("/usr/share/fonts/truetype/dejavu/DejaVuSansCondensed-Bold.ttf", 0, 0),
]


def font(size, weight):
    for path, heavy, demi in FONTS:
        if os.path.exists(path):
            return ImageFont.truetype(path, size, index=heavy if weight == "heavy" else demi)
    sys.exit("No bold font found; add one to FONTS in scripts/banner.py")


def cover(image, size):
    """Scales image to fill size, cropping the overflow evenly."""
    tw, th = size
    scale = max(tw / image.width, th / image.height)
    image = image.resize((round(image.width * scale), round(image.height * scale)),
                         Image.LANCZOS)
    left, top = (image.width - tw) // 2, (image.height - th) // 2
    return image.crop((left, top, left + tw, top + th))


def fit_text(draw, text, max_width, size, weight):
    while size > 10:
        face = font(size, weight)
        if draw.textlength(text, font=face) <= max_width:
            return face
        size -= 2
    return font(size, weight)


def compose(config, shots_dir):
    if len(config["shots"]) != 4:
        sys.exit("The config needs exactly four shots")
    canvas = Image.new("RGB", (WIDTH, HEIGHT), (12, 12, 14))
    tile_w, tile_h = (WIDTH - GAP) // 2, (HEIGHT - GAP) // 2
    for i, shot in enumerate(config["shots"]):
        image = Image.open(os.path.join(shots_dir, shot["file"])).convert("RGB")
        tile = cover(image.crop(tuple(shot["crop"])), (tile_w, tile_h))
        tile = Image.eval(tile, lambda v: int(v * 0.82))  # dim so the title stands out
        canvas.paste(tile, ((i % 2) * (tile_w + GAP), (i // 2) * (tile_h + GAP)))

    overlay = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(overlay)
    box = ((WIDTH - BOX_W) // 2, (HEIGHT - BOX_H) // 2,
           (WIDTH + BOX_W) // 2, (HEIGHT + BOX_H) // 2)
    draw.rectangle(box, fill=(14, 14, 16, 235))
    draw.rectangle((box[0], box[1], box[0] + 12, box[3]), fill=RED)
    canvas = Image.alpha_composite(canvas.convert("RGBA"), overlay)

    draw = ImageDraw.Draw(canvas)
    inner = BOX_W - 120
    title = fit_text(draw, config["title"], inner, 128, "heavy")
    tagline = fit_text(draw, config["tagline"], inner, 44, "demi")
    # Center the visible ink of both lines as one block, measured from each baseline, so
    # the padding above the title matches the padding below the tagline.
    gap = 26
    _, t_top, _, t_bottom = draw.textbbox((0, 0), config["title"], font=title, anchor="ms")
    _, g_top, _, g_bottom = draw.textbbox((0, 0), config["tagline"], font=tagline,
                                          anchor="ms")
    block = (t_bottom - t_top) + gap + (g_bottom - g_top)
    cx = (box[0] + 12 + box[2]) // 2  # center of the box right of the red bar
    top = (box[1] + box[3] - block) // 2
    title_base = top - t_top
    tagline_base = title_base + t_bottom + gap - g_top
    draw.text((cx, title_base), config["title"], font=title, fill="white", anchor="ms")
    draw.text((cx, tagline_base), config["tagline"], font=tagline, fill=(210, 210, 214),
              anchor="ms")
    return canvas.convert("RGB")


def main():
    if len(sys.argv) != 1:
        sys.exit(__doc__)
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    with open(os.path.join(root, "packaging", "banner.json")) as f:
        config = json.load(f)
    out_dir = os.path.join(root, "banner")
    shots_dir = os.path.join(out_dir, "shots")
    missing = [s["file"] for s in config["shots"]
               if not os.path.exists(os.path.join(shots_dir, s["file"]))]
    if missing:
        sys.exit(f"Missing from banner/shots/: {', '.join(missing)}")
    out = os.path.join(out_dir, f"{config['title']}-banner.jpg")
    compose(config, shots_dir).save(out, quality=90, optimize=True)
    print(f"Saved {os.path.relpath(out, root)}")


if __name__ == "__main__":
    main()
