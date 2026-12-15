#!/usr/bin/env python3
"""Builds the banner images in banner/: screenshots from banner/shots/ in a grid, with the
title and tagline in a box at the center. banner/shots/ is gitignored; copy the
screenshots there yourself. The banners are committed.

Usage: scripts/banner.py [name ...]   (run from anywhere; paths are relative to the
repository; with no names, builds every banner)

packaging/banner.json holds title, tagline, and banners, a list of layouts. Each layout
has name (saved as banner/<title without spaces>-<name>.jpg), size [width, height],
grid [columns, rows], box [width, height] for the title box, title_size and tagline_size
(the largest point sizes tried; text shrinks to fit), and shots, a list of {file, crop}
in reading order. file is a name in banner/shots/; crop is [left, top, right, bottom] in
screenshot pixels and should be close to the tile's shape. The title box covers the
corners of the tiles nearest the center, so crop so that nothing important sits there.
Optional: gap between tiles, bar (width of the red bar), pad (space beside the text),
and line_gap (space between the title and the tagline).
"""

import json
import os
import sys

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit("Pillow is required: python3 -m pip install Pillow")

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


def compose(config, layout, shots_dir):
    width, height = layout["size"]
    cols, rows = layout["grid"]
    gap = layout.get("gap", 6)
    bar = layout.get("bar", 12)
    pad = layout.get("pad", 60)
    line_gap = layout.get("line_gap", 26)
    if len(layout["shots"]) != cols * rows:
        sys.exit(f"{layout['name']} needs exactly {cols * rows} shots")

    canvas = Image.new("RGB", (width, height), (12, 12, 14))
    tile_w = (width - (cols - 1) * gap) // cols
    tile_h = (height - (rows - 1) * gap) // rows
    for i, shot in enumerate(layout["shots"]):
        col, row = i % cols, i // cols
        x, y = col * (tile_w + gap), row * (tile_h + gap)
        # The last column and row take any pixels the division left over.
        w = width - x if col == cols - 1 else tile_w
        h = height - y if row == rows - 1 else tile_h
        image = Image.open(os.path.join(shots_dir, shot["file"])).convert("RGB")
        tile = cover(image.crop(tuple(shot["crop"])), (w, h))
        tile = Image.eval(tile, lambda v: int(v * 0.82))  # dim so the title stands out
        canvas.paste(tile, (x, y))

    box_w, box_h = layout["box"]
    overlay = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(overlay)
    box = ((width - box_w) // 2, (height - box_h) // 2,
           (width + box_w) // 2, (height + box_h) // 2)
    draw.rectangle(box, fill=(14, 14, 16, 235))
    draw.rectangle((box[0], box[1], box[0] + bar, box[3]), fill=RED)
    canvas = Image.alpha_composite(canvas.convert("RGBA"), overlay)

    draw = ImageDraw.Draw(canvas)
    inner = box_w - bar - 2 * pad
    title = fit_text(draw, config["title"], inner, layout["title_size"], "heavy")
    tagline = fit_text(draw, config["tagline"], inner, layout["tagline_size"], "demi")
    # Center the visible ink of both lines as one block, measured from each baseline, so
    # the padding above the title matches the padding below the tagline.
    _, t_top, _, t_bottom = draw.textbbox((0, 0), config["title"], font=title, anchor="ms")
    _, g_top, _, g_bottom = draw.textbbox((0, 0), config["tagline"], font=tagline,
                                          anchor="ms")
    block = (t_bottom - t_top) + line_gap + (g_bottom - g_top)
    cx = (box[0] + bar + box[2]) // 2  # center of the box right of the red bar
    top = (box[1] + box[3] - block) // 2
    title_base = top - t_top
    tagline_base = title_base + t_bottom + line_gap - g_top
    draw.text((cx, title_base), config["title"], font=title, fill="white", anchor="ms")
    draw.text((cx, tagline_base), config["tagline"], font=tagline, fill=(210, 210, 214),
              anchor="ms")
    return canvas.convert("RGB")


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    with open(os.path.join(root, "packaging", "banner.json")) as f:
        config = json.load(f)
    layouts = config["banners"]
    wanted = sys.argv[1:]
    unknown = set(wanted) - {layout["name"] for layout in layouts}
    if unknown:
        sys.exit(f"No banner named {', '.join(sorted(unknown))}\n\n{__doc__}")
    out_dir = os.path.join(root, "banner")
    shots_dir = os.path.join(out_dir, "shots")
    for layout in layouts:
        if wanted and layout["name"] not in wanted:
            continue
        missing = [s["file"] for s in layout["shots"]
                   if not os.path.exists(os.path.join(shots_dir, s["file"]))]
        if missing:
            sys.exit(f"Missing from banner/shots/: {', '.join(missing)}")
        name = f"{config['title'].replace(' ', '')}-{layout['name']}.jpg"
        out = os.path.join(out_dir, name)
        compose(config, layout, shots_dir).save(out, quality=90, optimize=True)
        print(f"Saved {os.path.relpath(out, root)}")


if __name__ == "__main__":
    main()
