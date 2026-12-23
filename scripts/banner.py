#!/usr/bin/env python3
"""Builds the banner images in banner/: screenshots from banner/shots/ in a grid, usually
with the mod's title and tagline in a box. banner/shots/ is gitignored; copy the screenshots there
yourself. The banners are committed.

Usage: scripts/banner.py [name ...]   (run from anywhere; paths are relative to the
repository; a name is a mod's title without spaces, such as NoPenalty, or a finished
banner, such as NoPenalty-banner; with no names, builds every banner)

packaging/banner.json holds mods, a list. Each mod has title, tagline, and banners, a list
of layouts. Each layout has name (saved as banner/<title without spaces>-<name>.jpg), size
[width, height], grid [columns, rows], and shots. To show the title and tagline, add
title_size and tagline_size (the largest point sizes tried; text shrinks to fit) and either
box [width, height], a title box over the center of the grid, or band, the height of a title
strip below the grid. A box covers the corners of the tiles nearest the center, so crop so
that nothing important sits there. With neither, the banner has no title or tagline.
Optional: gap between tiles, bar (width of the red bar), pad (space beside the text),
line_gap (space between the title and the tagline), caption_size, and inset (pixels that the
site trims from each side: the tiles look equally wide after the trim, and captions stay
clear of it).

The 1300x372 banners are Nexus Mods page headers. Nexus trims about 30 pixels from each side
and puts the mod's name and stats over everything below about y 215, so they have no title,
and the subjects and captions sit above that line.

shots is a list in reading order. Each shot has file, a name in banner/shots/, and crop,
[left, top, right, bottom] in screenshot pixels, which should be close to the tile's shape.
A crop may run past the bottom of the screenshot, which then fades to black; use this to
lift a low subject clear of the text Nexus Mods puts over the bottom of a wide banner.
Optional: caption; caption_at ("top left", "top right", "bottom left" or "bottom right";
by default left, at the top in the upper half of the grid and in a single row, else at the
bottom); and brightness (default 0.82, which makes the title stand out; 1 is unchanged).
"""

import json
import os
import sys

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:
    sys.exit("Pillow is required: python3 -m pip install Pillow")

DARK = (14, 14, 16)
BACKGROUND = (12, 12, 14)
FADE = 110  # screenshot pixels over which a crop past the bottom fades out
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


def crop_shot(image, crop):
    """Crops image. A crop that runs past the bottom fades into the background color."""
    tile = image.crop(crop)
    end = image.height - crop[1]  # where the screenshot stops, in the tile
    if end >= tile.height:
        return tile
    mask = Image.new("L", tile.size, 0)
    draw = ImageDraw.Draw(mask)
    for y in range(end):
        draw.line((0, y, tile.width, y), fill=min(255, 255 * (end - y) // FADE))
    return Image.composite(tile, Image.new("RGB", tile.size, BACKGROUND), mask)


def fit_text(draw, text, max_width, size, weight):
    while size > 10:
        face = font(size, weight)
        if draw.textlength(text, font=face) <= max_width:
            return face
        size -= 2
    return font(size, weight)


def draw_caption(draw, text, tile, at, size):
    x, y, w, h = tile
    face = font(size, "demi")
    bar = max(3, size // 6)
    pad = size // 2
    box_w = bar + 2 * pad + round(draw.textlength(text, font=face))
    box_h = round(size * 1.5)
    left = x + w - box_w if at.endswith("right") else x
    top = y + h - box_h if at.startswith("bottom") else y
    draw.rectangle((left, top, left + box_w - 1, top + box_h - 1), fill=DARK)
    draw.rectangle((left, top, left + bar - 1, top + box_h - 1), fill=RED)
    draw.text((left + bar + pad, top + box_h // 2), text, font=face, fill="white", anchor="lm")


def compose(mod, layout, shots_dir):
    width, height = layout["size"]
    cols, rows = layout["grid"]
    gap = layout.get("gap", 6)
    bar = layout.get("bar", 12)
    pad = layout.get("pad", 60)
    line_gap = layout.get("line_gap", 26)
    band = layout.get("band", 0)
    inset = layout.get("inset", 0)
    if len(layout["shots"]) != cols * rows:
        sys.exit(f"{output_name(mod, layout)} needs exactly {cols * rows} shots")

    canvas = Image.new("RGB", (width, height), BACKGROUND)
    tile_w = (width - 2 * inset - (cols - 1) * gap) // cols
    grid_h = height - band - gap if band else height
    tile_h = (grid_h - (rows - 1) * gap) // rows
    captions = []
    for i, shot in enumerate(layout["shots"]):
        col, row = i % cols, i // cols
        # The outer columns extend under the inset. The last column and row take any pixels
        # the division left over.
        x = inset + col * (tile_w + gap) if col else 0
        y = row * (tile_h + gap)
        right = width if col == cols - 1 else inset + col * (tile_w + gap) + tile_w
        w = right - x
        h = grid_h - y if row == rows - 1 else tile_h
        image = Image.open(os.path.join(shots_dir, shot["file"])).convert("RGB")
        tile = cover(crop_shot(image, tuple(shot["crop"])), (w, h))
        brightness = shot.get("brightness", 0.82)
        tile = Image.eval(tile, lambda v: min(255, int(v * brightness)))
        canvas.paste(tile, (x, y))
        if "caption" in shot:
            default = "bottom left" if row >= rows / 2 else "top left"
            left = max(x, inset)
            visible = (left, y, min(right, width - inset) - left, h)
            captions.append((shot["caption"], visible, shot.get("caption_at", default)))

    draw = ImageDraw.Draw(canvas)
    for text, tile, at in captions:
        draw_caption(draw, text, tile, at, layout.get("caption_size", 26))

    if not band and "box" not in layout:
        return canvas
    if band:
        box_w = width
        box = (0, height - band, width, height)
    else:
        box_w, box_h = layout["box"]
        box = ((width - box_w) // 2, (height - box_h) // 2,
               (width + box_w) // 2, (height + box_h) // 2)
    overlay = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    draw = ImageDraw.Draw(overlay)
    draw.rectangle(box, fill=DARK + (235,))
    draw.rectangle((box[0], box[1], box[0] + bar, box[3]), fill=RED)
    canvas = Image.alpha_composite(canvas.convert("RGBA"), overlay)

    draw = ImageDraw.Draw(canvas)
    inner = box_w - bar - 2 * pad
    title = fit_text(draw, mod["title"], inner, layout["title_size"], "heavy")
    tagline = fit_text(draw, mod["tagline"], inner, layout["tagline_size"], "demi")
    # Center the visible ink of both lines as one block, measured from each baseline, so
    # the padding above the title matches the padding below the tagline.
    _, t_top, _, t_bottom = draw.textbbox((0, 0), mod["title"], font=title, anchor="ms")
    _, g_top, _, g_bottom = draw.textbbox((0, 0), mod["tagline"], font=tagline,
                                          anchor="ms")
    block = (t_bottom - t_top) + line_gap + (g_bottom - g_top)
    cx = (box[0] + bar + box[2]) // 2  # center of the box right of the red bar
    top = (box[1] + box[3] - block) // 2
    title_base = top - t_top
    tagline_base = title_base + t_bottom + line_gap - g_top
    draw.text((cx, title_base), mod["title"], font=title, fill="white", anchor="ms")
    draw.text((cx, tagline_base), mod["tagline"], font=tagline, fill=(210, 210, 214),
              anchor="ms")
    return canvas.convert("RGB")


def slug(mod):
    return mod["title"].replace(" ", "")


def output_name(mod, layout):
    return f"{slug(mod)}-{layout['name']}"


def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    with open(os.path.join(root, "packaging", "banner.json")) as f:
        mods = json.load(f)["mods"]
    banners = [(mod, layout) for mod in mods for layout in mod["banners"]]
    wanted = set(sys.argv[1:])
    unknown = wanted - {slug(mod) for mod in mods} - {output_name(*b) for b in banners}
    if unknown:
        sys.exit(f"No mod or banner named {', '.join(sorted(unknown))}\n\n{__doc__}")
    out_dir = os.path.join(root, "banner")
    shots_dir = os.path.join(out_dir, "shots")
    for mod, layout in banners:
        name = output_name(mod, layout)
        if wanted and not wanted & {slug(mod), name}:
            continue
        missing = [s["file"] for s in layout["shots"]
                   if not os.path.exists(os.path.join(shots_dir, s["file"]))]
        if missing:
            sys.exit(f"Missing from banner/shots/: {', '.join(missing)}")
        out = os.path.join(out_dir, name + ".jpg")
        compose(mod, layout, shots_dir).save(out, quality=90, optimize=True)
        print(f"Saved {os.path.relpath(out, root)}")


if __name__ == "__main__":
    main()
