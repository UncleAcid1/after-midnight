#!/usr/bin/env python3
"""Makes the player 2, 3 and 4 characters by recolouring Jack's sprites.

    python3 tools/recolor_players.py            # writes extras/Sprites/player2..4/
    python3 tools/recolor_players.py --preview DIR   # also writes side-by-side previews

Only Jack's clothes change colour: the shirt (purple-blue), the bandana (red), the hat (straw)
and the trousers (khaki). Each piece is picked out by its colour range, and only the patches
joined to a piece's main colour count (so skin, hair, eyes, shoes, the belt buckle and the
outlines keep theirs). The skeleton, the yellow electrocuted skeleton, the stone and rubble
frames are left alone, and so is the red yo-yo. Alpha is kept exactly; semi-transparent edge
pixels are recoloured like the rest, so there are no fringes. The same mapping is used for
all three files of a character.

Needs Pillow and numpy. Reads Jack's originals from the game data in original/.
"""

import argparse
import os
import sys
from collections import deque

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
JACK_DIR = os.path.join(ROOT, "original", "Midnight Mansion HD.app", "Contents", "Resources", "Game Data",
                        "Sprites")
OUT_DIR = os.path.join(ROOT, "extras", "Sprites")

# Jack's files: name -> frame size (each file is a grid of frames)
FILES = {"00128.png": (128, 128), "00130.png": (128, 128), "00131.png": (112, 80)}

# Frames of 00128.png left exactly as they are: the grey skeleton (42-50), the yellow electrocuted
# skeleton (57-58), and the stone and rubble (61-67). (55-56 are Jack in his clothes with a cyan
# glow: the clothes change, the glow's colours are outside every range below and stay.)
SKIP_FRAMES = {"00128.png": set(range(42, 51)) | {57, 58} | set(range(61, 68)),
               "00130.png": {1},           # the statue already turned to stone
               "00131.png": set()}
# Frames with the red yo-yo: a red patch away from the neck is the yo-yo, not the bandana.
YOYO_FRAMES = set(range(75, 81))

# Each piece of clothing: the colour range it can be (hue in degrees, saturation 0-1, and value
# above a small floor so pure black outlines don't count), and its main colour (a patch counts
# only if it touches some of that).
PARTS = {
    "shirt": dict(hue=(215, 268), sat=(0.15, 1.0), core=dict(hue=(232, 248), sat=(0.40, 0.60), val=0.45)),
    "bandana": dict(hue=(340, 15), sat=(0.45, 1.0), core=dict(hue=(352, 6), sat=(0.80, 1.0), val=0.40)),
    "hat": dict(hue=(22, 47), sat=(0.45, 0.82), core=dict(hue=(37, 43), sat=(0.60, 0.80), val=0.50)),
    "trousers": dict(hue=(48, 80), sat=(0.12, 0.55), core=dict(hue=(55, 65), sat=(0.25, 0.40), val=0.35)),
}
# Jack's main hue for each piece (the new hue = target + (hue - this), so the shading keeps its
# small variations).
# Hat pixels this bright are Jack's hair (the straw's highlights stay below it).
HAIR_MIN_VALUE = 0.93
# A blue-purple patch smaller than this above the bandana is an eye, not the shirt.
EYE_MAX_PIXELS = 20

BASE_HUE = {"shirt": 240, "bandana": 0, "hat": 40, "trousers": 60}

# The characters: for each piece, the new hue, and how saturation and brightness scale.
# (sat_scale, val_scale; a missing hue keeps Jack's.)
CHARACTERS = {
    # Player 2: green shirt, yellow bandana, dark brown hat, blue denim trousers
    "player2": {
        "shirt": dict(hue=125, sat=1.10, val=0.92),
        "bandana": dict(hue=50, sat=0.90, val=1.30),
        "hat": dict(hue=26, sat=0.85, val=0.50),
        "trousers": dict(hue=212, sat=1.25, val=1.00),
    },
    # Player 3: orange-red shirt, blue bandana, grey hat, brown trousers
    "player3": {
        "shirt": dict(hue=14, sat=1.55, val=1.05),
        "bandana": dict(hue=215, sat=0.90, val=1.15),
        "hat": dict(hue=40, sat=0.06, val=0.88),
        "trousers": dict(hue=28, sat=1.55, val=0.82),
    },
    # Player 4: white shirt, purple bandana, black hat, charcoal trousers
    "player4": {
        "shirt": dict(hue=240, sat=0.10, val=1.20),
        "bandana": dict(hue=285, sat=0.85, val=1.20),
        "hat": dict(hue=30, sat=0.15, val=0.36),
        "trousers": dict(hue=220, sat=0.15, val=0.62),
    },
}


def rgb_to_hsv(rgb):
    """rgb: float array (..., 3) in 0-1. Returns hue in degrees, saturation, value."""
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    mx = rgb.max(-1)
    mn = rgb.min(-1)
    d = mx - mn
    s = np.where(mx > 0, d / np.maximum(mx, 1e-9), 0.0)
    safe = np.maximum(d, 1e-9)
    h = np.where(mx == r, ((g - b) / safe) % 6, np.where(mx == g, (b - r) / safe + 2, (r - g) / safe + 4))
    h = np.where(d > 0, h * 60.0, 0.0)
    return h, s, mx


def hsv_to_rgb(h, s, v):
    h = (h % 360) / 60.0
    i = np.floor(h).astype(int) % 6
    f = h - np.floor(h)
    p = v * (1 - s)
    q = v * (1 - s * f)
    t = v * (1 - s * (1 - f))
    choices = [(v, t, p), (q, v, p), (p, v, t), (p, q, v), (t, p, v), (v, p, q)]
    out = np.zeros(h.shape + (3,))
    for k, (a, b, c) in enumerate(choices):
        m = i == k
        out[m, 0], out[m, 1], out[m, 2] = a[m], b[m], c[m]
    return out


def in_hue(h, lo, hi):
    return (h >= lo) & (h <= hi) if lo <= hi else (h >= lo) | (h <= hi)


def components(mask):
    """8-connected patches of a 2D mask: an int array of labels (0 = none) and their count."""
    labels = np.zeros(mask.shape, dtype=np.int32)
    hgt, wid = mask.shape
    n = 0
    for y0, x0 in zip(*np.nonzero(mask)):
        if labels[y0, x0]:
            continue
        n += 1
        labels[y0, x0] = n
        todo = deque([(y0, x0)])
        while todo:
            y, x = todo.popleft()
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    yy, xx = y + dy, x + dx
                    if 0 <= yy < hgt and 0 <= xx < wid and mask[yy, xx] and not labels[yy, xx]:
                        labels[yy, xx] = n
                        todo.append((yy, xx))
    return labels, n


_MASKS = {}


def part_masks(name, frame_index, rgba):
    """Which pixels of one frame belong to each piece of clothing (the same for every character)."""
    key = (name, frame_index)
    if key not in _MASKS:
        _MASKS[key] = find_part_masks(name, frame_index, rgba)
    return _MASKS[key]


def find_part_masks(name, frame_index, rgba):
    h, s, v = rgb_to_hsv(rgba[..., :3].astype(float) / 255.0)
    masks = {}
    for part, spec in PARTS.items():
        rough = in_hue(h, *spec["hue"]) & (s >= spec["sat"][0]) & (s <= spec["sat"][1]) & (v > 0.03)
        core = spec["core"]
        seed = in_hue(h, *core["hue"]) & (s >= core["sat"][0]) & (s <= core["sat"][1]) & (v >= core["val"]) & \
            (rgba[..., 3] > 0)
        labels, n = components(rough)
        keep = np.zeros(n + 1, dtype=bool)
        keep[np.unique(labels[seed & rough])] = True
        keep[0] = False
        if part == "bandana" and n > 0:
            sizes = np.bincount(labels.ravel(), minlength=n + 1)
            sizes[0] = 0
            sizes[~keep] = 0
            main = int(sizes.argmax())
            main_y, main_x = (c.mean() for c in np.nonzero(labels == main))
            for k in range(1, n + 1):
                if k == main or not keep[k]:
                    continue
                ys, xs = np.nonzero(labels == k)
                if ys.mean() < main_y - 5 and abs(xs.mean() - main_x) < 12:
                    keep[k] = False                     # the open mouth, above the knot
                elif name == "00128.png" and frame_index in YOYO_FRAMES and (xs.mean() > 85 or ys.mean() > 70):
                    keep[k] = False                     # the yo-yo
        mask = keep[labels]
        if part == "hat":
            # Jack's hair is the same orange as the straw, only brighter: its bright tips and
            # highlights touching the brim are hair, not hat.
            mask &= ~(v >= HAIR_MIN_VALUE)
            mask = touching(mask, seed)
        masks[part] = fill_small_holes(mask)
    if "shirt" in masks and "bandana" in masks and masks["bandana"].any():
        # The iris is the shirt's blue-purple: a small patch above the bandana is an eye.
        labels, n = components(masks["shirt"])
        top = np.nonzero(masks["bandana"])[0].mean()
        for k in range(1, n + 1):
            ys, xs = np.nonzero(labels == k)
            if len(ys) < EYE_MAX_PIXELS and ys.mean() < top:
                masks["shirt"][ys, xs] = False
    return masks, h, s, v


def touching(mask, seed):
    """The patches of mask that touch some of seed."""
    labels, n = components(mask)
    keep = np.zeros(n + 1, dtype=bool)
    keep[np.unique(labels[seed & mask])] = True
    keep[0] = False
    return keep[labels]


def fill_small_holes(mask, biggest=6):
    """Adds tiny patches (highlights) that the piece surrounds on every side."""
    holes, n = components(~mask)
    if n == 0:
        return mask
    sizes = np.bincount(holes.ravel(), minlength=n + 1)
    out = mask.copy()
    hgt, wid = mask.shape
    for k in np.nonzero((sizes > 0) & (sizes <= biggest))[0]:
        if k == 0:
            continue
        ys, xs = np.nonzero(holes == k)
        if ys.min() == 0 or xs.min() == 0 or ys.max() == hgt - 1 or xs.max() == wid - 1:
            continue
        ring = np.zeros_like(mask)
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                ring[ys + dy, xs + dx] = True
        ring[ys, xs] = False
        if mask[ring].all():
            out[ys, xs] = True
    return out


def recolor_image(name, src, character):
    """Jack's file -> the character's (same size, same alpha)."""
    fw, fh = FILES[name]
    out = src.copy()
    cols, rows = src.shape[1] // fw, src.shape[0] // fh
    for row in range(rows):
        for col in range(cols):
            index = row * cols + col
            if index in SKIP_FRAMES[name]:
                continue
            ys, xs = slice(row * fh, (row + 1) * fh), slice(col * fw, (col + 1) * fw)
            frame = src[ys, xs]
            masks, h, s, v = part_masks(name, index, frame)
            new = frame[..., :3].astype(float) / 255.0
            for part, m in masks.items():
                if not m.any():
                    continue
                t = character[part]
                nh = t.get("hue", BASE_HUE[part]) + (h[m] - BASE_HUE[part])
                ns = np.clip(s[m] * t["sat"], 0, 1)
                nv = np.clip(v[m] * t["val"], 0, 1)
                new[m] = hsv_to_rgb(nh, ns, nv)
            piece = out[ys, xs]
            piece[..., :3] = np.clip(np.round(new * 255), 0, 255).astype(np.uint8)
            piece[..., 3] = frame[..., 3]          # alpha exactly as it was
    return out


def load(path):
    return np.array(Image.open(path).convert("RGBA"))


def make_all(out_dir):
    for who, character in CHARACTERS.items():
        folder = os.path.join(out_dir, who)
        os.makedirs(folder, exist_ok=True)
        for name in FILES:
            src = load(os.path.join(JACK_DIR, name))
            dst = recolor_image(name, src, character)
            assert dst.shape == src.shape and np.array_equal(dst[..., 3], src[..., 3])
            Image.fromarray(dst, "RGBA").save(os.path.join(folder, name), optimize=True)
            print("wrote", os.path.relpath(os.path.join(folder, name), ROOT))


# ---------------------------------------------------------------------------
# Previews (for checking by eye)

def on_background(rgba, color=(84, 84, 104)):
    img = Image.new("RGBA", (rgba.shape[1], rgba.shape[0]), color + (255,))
    img.alpha_composite(Image.fromarray(rgba, "RGBA"))
    return img


def side_by_side(images, gap=8, scale=1, color=(84, 84, 104)):
    tiles = [on_background(i, color).resize((i.shape[1] * scale, i.shape[0] * scale), Image.NEAREST)
             for i in images]
    w = sum(t.width for t in tiles) + gap * (len(tiles) - 1)
    out = Image.new("RGB", (w, max(t.height for t in tiles)), (30, 30, 36))
    x = 0
    for t in tiles:
        out.paste(t.convert("RGB"), (x, 0))
        x += t.width + gap
    return out


def write_previews(out_dir, preview_dir):
    os.makedirs(preview_dir, exist_ok=True)
    who = ["jack"] + list(CHARACTERS)
    files = {}
    for name in FILES:
        files[name] = [load(os.path.join(JACK_DIR, name))] + [load(os.path.join(out_dir, w, name)) for w in CHARACTERS]
    side_by_side(files["00128.png"], gap=16).save(os.path.join(preview_dir, "sheets.png"))
    # close-ups: standing, running, climbing from behind, the yo-yo and the electrocuted frame
    picks = [("standing", 0), ("running", 4), ("climbing", 19), ("yoyo", 77), ("cheering", 52), ("zapped", 55)]
    rows = []
    for label, index in picks:
        x0, y0 = (index % 8) * 128, (index // 8) * 128
        rows.append(side_by_side([f[y0:y0 + 128, x0:x0 + 128] for f in files["00128.png"]], scale=3))
    closeups = Image.new("RGB", (rows[0].width, sum(r.height + 8 for r in rows)), (30, 30, 36))
    y = 0
    for r in rows:
        closeups.paste(r, (0, y))
        y += r.height + 8
    closeups.save(os.path.join(preview_dir, "closeups.png"))
    side_by_side(files["00130.png"], scale=2).save(os.path.join(preview_dir, "statue.png"))
    side_by_side(files["00131.png"], scale=3).save(os.path.join(preview_dir, "web.png"))
    print("previews in", preview_dir, "(left to right:", ", ".join(who) + ")")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--out", default=OUT_DIR, help="where the player2..4 folders go")
    parser.add_argument("--preview", metavar="DIR", help="also write preview pictures here")
    parser.add_argument("--previews-only", action="store_true", help="don't remake the art, just the previews")
    args = parser.parse_args()
    if not os.path.isdir(JACK_DIR):
        sys.exit("Jack's sprites aren't at " + JACK_DIR)
    if not args.previews_only:
        make_all(args.out)
    if args.preview:
        write_previews(args.out, args.preview)


if __name__ == "__main__":
    main()
