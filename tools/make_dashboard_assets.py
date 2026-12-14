#!/usr/bin/env python3
"""
Makes the lobby dashboard's pictures and fonts (server/dashboard/) from the game's own data, so
the dashboard looks like the game: the title screen's night sky, moon and logo, the wooden
dialog boards, the game's fonts, and the four pictures the game gives players who haven't
chosen one (made exactly as MakeDefaults in src/game/MMPictures.c does).

    python3 tools/make_dashboard_assets.py

Needs Pillow. Run it again after the game's art changes.
"""

import os
import shutil
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DATA = os.path.join(ROOT, "original", "Midnight Mansion HD.app", "Contents", "Resources", "Game Data")
EXTRAS = os.path.join(ROOT, "extras")
OUT = os.path.join(ROOT, "server", "dashboard")

    # GetCharacterColor and kCharacterFolders (src/game/MMMultiplayer.c): Jack, Clover, Ember, Frost
COLORS = [(1.00, 0.82, 0.35), (0.55, 0.95, 0.40), (1.00, 0.52, 0.30), (0.82, 0.80, 1.00)]
FOLDERS = [None, "player2", "player3", "player4"]
PICTURE_SIZE = 100


def screen(*parts):
    return os.path.join(DATA, "Screens", *parts)


def default_picture(character):
    """MakeDefaults: the hero's frame 68 (front on), head and shoulders, on a glow of their colour."""
    if FOLDERS[character]:
        path = os.path.join(EXTRAS, "Sprites", FOLDERS[character], "00128.png")
    else:
        path = os.path.join(DATA, "Sprites", "00128.png")
    sheet = Image.open(path).convert("RGBA")
    px = sheet.load()
    r0, g0, b0 = COLORS[character]
    out = Image.new("RGBA", (PICTURE_SIZE, PICTURE_SIZE))
    o = out.load()
    for y in range(PICTURE_SIZE):
        for x in range(PICTURE_SIZE):
            dx, dy = (x - 50) / 70.0, (y - 38) / 70.0
            glow = max(0.0, 1.0 - (dx * dx + dy * dy))
            r = 0.10 + r0 * 0.55 * glow
            g = 0.07 + g0 * 0.45 * glow
            b = 0.12 + b0 * 0.55 * glow
            if sheet.width >= 1024 and sheet.height >= 1152:
                sr, sg, sb, sa = px[4 * 128 + 24 + x * 80 // PICTURE_SIZE, 8 * 128 + 6 + y * 80 // PICTURE_SIZE]
                a = sa / 255.0
                r, g, b = r * (1 - a) + sr / 255 * a, g * (1 - a) + sg / 255 * a, b * (1 - a) + sb / 255 * a
            o[x, y] = (int(min(r, 1) * 255), int(min(g, 1) * 255), int(min(b, 1) * 255), 255)
    return out


def main():
    if not os.path.isdir(DATA):
        sys.exit("The game's data isn't at %s" % DATA)
    if os.path.isdir(OUT):
        shutil.rmtree(OUT)
    os.makedirs(OUT)

        # the night sky behind everything, and the moon over the clouds and the tower for the top
    Image.open(screen("titleScreen", "starBackground.jpg")).convert("RGB").save(
        os.path.join(OUT, "sky.jpg"), quality=78, optimize=True)
    moon = Image.open(screen("moonback.jpg")).convert("RGB")
    moon = moon.crop((0, 180, 1280, 780)).resize((1280, 600), Image.LANCZOS)
    moon.save(os.path.join(OUT, "moonback.jpg"), quality=80, optimize=True)
    for name in ("logo.png", "foreground_fog.png"):
        Image.open(screen("titleScreen", name)).save(os.path.join(OUT, name), optimize=True)

        # the wooden dialog: the whole board (frames), and a plank strip (title bars, buttons)
    board = Image.open(screen("custom dialog.png")).convert("RGBA")
    board.save(os.path.join(OUT, "board.png"), optimize=True)
    plank = board.crop((40, 40, board.width - 40, 200)).convert("RGB")
    plank.save(os.path.join(OUT, "plank.jpg"), quality=82, optimize=True)

        # the players' default pictures, rounded like the game's
    for c in range(4):
        pic = default_picture(c)
        mask = Image.new("L", pic.size, 0)
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, PICTURE_SIZE - 1, PICTURE_SIZE - 1), 12, fill=255)
        pic.putalpha(mask)
        pic.save(os.path.join(OUT, "player%d.png" % c), optimize=True)

        # the game's fonts
    shutil.copyfile(os.path.join(DATA, "Fonts", "BlackChancery.TTF"), os.path.join(OUT, "blackchancery.ttf"))
    shutil.copyfile(os.path.join(DATA, "Fonts", "Action Man.ttf"), os.path.join(OUT, "actionman.ttf"))

    total = sum(os.path.getsize(os.path.join(OUT, f)) for f in os.listdir(OUT))
    print("server/dashboard: %d files, %d kB" % (len(os.listdir(OUT)), total // 1024))


if __name__ == "__main__":
    main()
