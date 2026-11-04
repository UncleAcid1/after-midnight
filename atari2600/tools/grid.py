"""Cell classes for the Atari grid (40x27 per room, 4 bits per cell)."""
from mmdata import orig_tile
EMPTY, WALL, LADDER, VINE, POLE, LAVA, CONVL, CONVR, DISAP, GOLD, SILVER, SABER, FRONT, WEB, VINETOP, BACK = range(16)

def solid_class(t):
    if 1 <= t <= 0x1a2: return WALL
    if 0x1af <= t <= 0x1b2: return SILVER
    if 0x1bd <= t <= 0x1c0: return GOLD
    if 0x1e7 <= t <= 0x1f8: return POLE
    if 0x1fb <= t <= 0x1fc: return VINETOP
    if 0x1f9 <= t <= 0x20a: return VINE
    if 0x20b <= t <= 0x240: return LADDER
    if 0x241 <= t <= 0x243: return CONVL
    if 0x249 <= t <= 0x24b: return CONVR
    if 0x2c1 <= t <= 0x2c3: return DISAP
    if 0x2e9 <= t <= 0x2eb: return SABER
    if 0x309 <= t <= 0x330: return LAVA
    if t in (0x5a0, 0x5a1): return WEB
    return None

def room_grid(L):
    rows, cols = len(L[0]), len(L[0][0])
    g = [[EMPTY] * cols for _ in range(rows)]
    for r in range(rows):
        for c in range(cols):
            cls = None
            t4 = L[4][r][c]
            if t4 >= 0:
                cls = solid_class(orig_tile(t4))
            if cls is None:
                t5 = L[5][r][c]
                if t5 >= 0:
                    k = solid_class(orig_tile(t5))
                    if k in (LADDER, VINE, VINETOP, POLE, WEB):
                        cls = k
            if cls is None:
                t6 = L[6][r][c]
                if t6 >= 0:
                    k = solid_class(orig_tile(t6))
                    if k == WALL: cls = FRONT
                    elif k == LAVA: cls = LAVA
                    elif k in (LADDER, VINE, POLE, WEB): cls = k
            if cls is None:
                for li in (3, 2, 1):
                    t = L[li][r][c]
                    if t >= 0 and 1 <= orig_tile(t) <= 0x1a2:
                        cls = BACK; break
                    if t >= 0 and 0x309 <= orig_tile(t) <= 0x330:
                        cls = LAVA; break
            g[r][c] = cls if cls is not None else EMPTY
    return g
