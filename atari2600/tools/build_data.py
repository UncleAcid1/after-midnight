#!/usr/bin/env python3
"""Converts every original mansion into compact data for the Atari 2600 (CDFJ+) ROM.

Output: build/gen/mansion_data.c and build/gen/mansion_data.h

Per room:
  * a 40x27 cell grid (walls, ladders, vines, poles, lava, conveyors, special floors,
    coins, gems, torches...), range-coded with a static 2D context model
    (up, left, up-left neighbours and the same cell in the Normal version of the room);
  * an object list (enemies, levers, zappers, keys, doors, platforms, treasure...).
"""
import os, sys, struct, re, glob, pickle
from collections import Counter, defaultdict

sys.path.insert(0, os.path.dirname(__file__))
from mmdata import Mansion, mansion_names, orig_tile, MANSIONS
import rangecoder as rc

# ---------------------------------------------------------------------------
# Cell classes (must match src/arm/game.h)
(C_EMPTY, C_WALL, C_LADDER, C_VINE, C_POLE, C_LAVA, C_CONVL, C_CONVR, C_DISAP, C_GOLD,
 C_SILVER, C_SABER, C_FRONT, C_WEB, C_VINETOP, C_COIN50, C_COIN25, C_GEM100, C_GEM200,
 C_TORCH, C_GEMPART) = range(21)
NSYM = 21
EDGE = NSYM          # neighbour outside the room
NOREF = NSYM + 1     # no reference room
ROWS, COLS = 27, 40


def solid_class(t):
    if 1 <= t <= 0x1a2: return C_WALL
    if 0x1af <= t <= 0x1b2: return C_SILVER
    if 0x1bd <= t <= 0x1c0: return C_GOLD
    if 0x1e7 <= t <= 0x1f8: return C_POLE
    if 0x1fb <= t <= 0x1fc: return C_VINETOP
    if 0x1f9 <= t <= 0x20a: return C_VINE
    if 0x20b <= t <= 0x240: return C_LADDER
    if 0x241 <= t <= 0x243: return C_CONVL
    if 0x249 <= t <= 0x24b: return C_CONVR
    if 0x2c1 <= t <= 0x2c3: return C_DISAP
    if 0x2e9 <= t <= 0x2eb: return C_SABER
    if 0x309 <= t <= 0x330: return C_LAVA
    if t in (0x5a0, 0x5a1): return C_WEB
    return None


def room_grid(L):
    g = [[C_EMPTY] * COLS for _ in range(ROWS)]
    for r in range(ROWS):
        for c in range(COLS):
            cls = None
            t4 = L[4][r][c]
            if t4 >= 0:
                cls = solid_class(orig_tile(t4))
            if cls is None and L[5][r][c] >= 0:
                k = solid_class(orig_tile(L[5][r][c]))
                if k in (C_LADDER, C_VINE, C_VINETOP, C_POLE, C_WEB):
                    cls = k
            if cls is None and L[6][r][c] >= 0:
                k = solid_class(orig_tile(L[6][r][c]))
                if k == C_WALL: cls = C_FRONT
                elif k in (C_LAVA, C_LADDER, C_VINE, C_POLE, C_WEB): cls = k
            if cls is None:
                for li in (3, 2, 1):
                    t = L[li][r][c]
                    if t >= 0 and 0x309 <= orig_tile(t) <= 0x330:
                        cls = C_LAVA
                        break
            g[r][c] = cls if cls is not None else C_EMPTY
    return g


# ---------------------------------------------------------------------------
# Object types (must match src/arm/game.h)
OT = dict(
    SKULLSPIDER=1, SCORPION=2, EYEBALL=3, BLUERAVEN=4, REDRAVEN=5, SNAKE1=6, SNAKE2=7,
    MEDUSA1=8, MEDUSA2=9, SMALLSPIDER=10, BIGSPIDER=11, FISH=12, SKELETON=13,
    LEVER=14, SWITCH=15, ZAPH=16, ZAPV=17, SHIELD=18, BACKPACK=19, LANTERN=20, MAP=21,
    SIGN=22, KEY=23, DOOR=24, PLATFORM=25, BLOCKER=26, FALLPLAT=27, TRAPDOOR=28,
    PEDESTAL=29, TREASURE=30, EXIT=31, SECRET=32, GEM=33, COIN=34)

def clamp(v, lo, hi):
    return max(lo, min(hi, int(v)))


def u8(v):
    return clamp(v, 0, 255)


def xpos(h):
    return clamp(round(h / 4), 0, 255)


def ypos(v):
    return clamp(round(v / 2), 0, 255)


def dirspeed(s, default):
    d = s['p3']
    if d == -1: d = 2
    sp = s['p4']
    if sp == -1: sp = default
    return ((d & 3) << 6) | clamp(sp * 2, 0, 63)


DEFAULT_SPEED = {1: 3, 2: 2, 3: 3, 4: 4, 5: 2, 8: 4, 9: 4, 13: 2}


def encode_objects(m, rid, sprites, grid, sign_ids):
    """Returns (bytes, hero_start, list of objects)."""
    out = bytearray()
    hero = None
    objs = []            # (orig index in sprites, encoded bytes)
    idmap = {}           # objectID -> local index
    pending_targets = [] # (position in out, target objectID)
    zapnodes = [s for s in sprites if 26 <= s['type'] <= 29]
    used_zap = set()

    def add(sp, data, ref_id=None):
        if sp is not None and sp['id'] != -1:
            idmap[sp['id']] = len(objs)
        objs.append(bytes(data))

    for s in sprites:
        t = s['type']
        x, y = xpos(s['h']), ypos(s['v'])
        if t == 0:
            hero = (s['h'], s['v'])
            continue
        # coins, gems and torches aligned to the grid go into the grid
        if t in (32, 33, 30, 31, 158, 160):
            r, c = round(s['v'] / 16), round(s['h'] / 16)
            if 0 <= r < ROWS and 0 <= c < COLS and grid[r][c] == C_EMPTY and (t in (32, 33) or (s['v'] % 16 == 0 and s['h'] % 16 == 0)):
                if t in (30, 31):
                    if c + 1 < COLS and r + 1 < ROWS and grid[r][c + 1] == C_EMPTY:
                        grid[r][c] = C_GEM100 if t == 30 else C_GEM200
                        continue
                elif t in (32, 33):
                    grid[r][c] = C_COIN50 if t == 32 else C_COIN25
                    continue
                else:
                    grid[r][c] = C_TORCH
                    continue
            if t in (30, 31):
                add(s, [OT['GEM'], x, y, t - 30]); continue
            if t in (32, 33):
                add(s, [OT['COIN'], x, y, t - 32]); continue
            continue  # unaligned torch: decor only
        if 1 <= t <= 13:
            if t == 5:
                ds = dirspeed(s, 2)
                add(s, [t, x, y, ds, u8(s['p4']), u8(max(1, s['p5'] // 5)), 1 if s['p10'] == 1 else 0])
            elif t in (8, 9):
                sp = s['p4']
                add(s, [t, x, y, u8(4 if sp < 1 else sp)])
            elif t == 10:
                add(s, [t, x, y, u8(s['p3']), u8(s['p4']), u8(s['p5']), u8(s['p10']), u8(s['p8']), u8(s['p9'])])
            elif t == 12:
                add(s, [t, x, y, u8(s['p3'] // 2), u8(s['p4'] // 2), u8(s['p5']), u8(s['p10'])])
            elif t == 13:
                add(s, [t, x, y, u8(s['p3'] // 4), u8(s['p4'] // 4), u8(s['p5']), u8(s['p10'])])
            else:
                add(s, [t, x, y, dirspeed(s, DEFAULT_SPEED.get(t, 0))])
        elif 14 <= t <= 25:
            target = ((s['p9'] & 0xffff) << 16) | (s['p8'] & 0xffff)
            flags = (1 if s['p4'] == 1 else 0) | (2 if s['p5'] == 1 else 0) | (4 if s['p10'] == 1 else 0)
            kind = OT['LEVER'] if t <= 17 else OT['SWITCH']
            pending_targets.append((len(objs), target))
            add(s, [kind, x, y, u8(s['p3']), 0xFF, flags])
        elif 26 <= t <= 29:
            if t not in (26, 29) or id(s) in used_zap:
                continue
            # pair the right (26) / up (29) node with its partner along the beam
            r0, c0 = (s['v'] + 8) // 16, (s['h'] + 8) // 16
            dr, dc = (0, 1) if t == 26 else (-1, 0)
            partner = None
            r, c, dist = r0, c0, 0
            while True:
                r += dr; c += dc
                if not (0 <= r < ROWS and 0 <= c < COLS): break
                hit = [z for z in zapnodes if (z['v'] + 8) // 16 == r and (z['h'] + 8) // 16 == c]
                if hit:
                    if abs(hit[0]['type'] - t) == 2: partner = hit[0]
                    break
                dist += 1
            if partner is None:
                continue
            used_zap.add(id(partner))
            if s['p3'] == -1:
                timer, on, off = 0xFF, 120, 120
            else:
                timer, on, off = s['p3'], s['p4'], s['p5']
            start_on = 1 if s['p3'] in (0, -1) else 0
            if t == 26:   # beam to the right from node at (r0,c0)
                add(s, [OT['ZAPH'], c0, r0, dist, u8(timer // 2), u8(max(1, on // 2)), u8(max(1, off // 2)) | 0, start_on])
            else:         # beam upward from node at (r0,c0) to partner row
                add(s, [OT['ZAPV'], c0, r0 - dist - 1, dist, u8(timer // 2), u8(max(1, on // 2)), u8(max(1, off // 2)), start_on])
            if partner['id'] != -1:
                idmap[partner['id']] = len(objs) - 1
        elif t == 34:
            add(s, [OT['SHIELD'] | (0x80 if s['p3'] == 1 else 0), x, y])
        elif t == 35:
            add(s, [OT['BACKPACK'] | (0x80 if s['p3'] == 1 else 0), x, y])
        elif t == 36:
            add(s, [OT['LANTERN'], x, y])
        elif t == 37:
            add(s, [OT['MAP'], x, y, u8(s['p3']), u8(s['p4'])])
        elif t == 38:
            tid = sign_ids.get(s['p3'], 0xFF)
            add(s, [OT['SIGN'], x, y, tid, (1 if s['p5'] == 1 else 0) | (2 if s['p10'] == 1 else 0)])
        elif 39 <= t <= 44:
            add(s, [OT['KEY'] | (0x80 if s['p3'] == 1 else 0), x, y, t - 39])
        elif 45 <= t <= 68:
            add(s, [OT['DOOR'], x, y, (t - 45) | (0x80 if s['p3'] == 1 else 0)])
        elif 69 <= t <= 78:
            add(s, [OT['PLATFORM'], x, y, t - 69, dirspeed(s, 2), 1 if s['p5'] == 1 else 0])
        elif t == 79:
            add(s, [OT['BLOCKER'], x, y])
        elif 80 <= t <= 94:
            add(s, [OT['FALLPLAT'], x, y, t - 80])
        elif t in (95, 96):
            add(s, [OT['TRAPDOOR'], x, y, t - 95])
        elif t == 101:
            add(s, [OT['PEDESTAL'], x, y])
        elif 177 <= t <= 182:
            add(s, [OT['TREASURE'], x, y, t - 177])
        elif t == 183:
            add(s, [OT['EXIT'], x, y])
        elif t == 184:
            add(s, [OT['SECRET'], x, y])
    # resolve lever targets to local indices
    for oi, target in pending_targets:
        b = bytearray(objs[oi])
        b[4] = idmap.get(target, 0xFF)
        objs[oi] = bytes(b)
    return objs, hero


# ---------------------------------------------------------------------------
# Sign text

KEY_WORDS = [
    (r'SPACE ?BAR', 'FIRE'), (r'space ?bar', 'fire'), (r'the arrow keys', 'the joystick'),
    (r'arrow keys', 'joystick'), (r'arrow key', 'joystick'), (r'UP arrow', 'UP'),
    (r'DOWN arrow', 'DOWN'), (r'LEFT and RIGHT', 'LEFT and RIGHT'), (r'RETURN key', 'FIRE button'),
    (r'the [Mm] key', 'the SELECT switch'), (r'press M\b', 'press SELECT'),
]
FONT_CHARS = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.,!?'-:/()"


def clean_text(s):
    s = s.replace('\r', ' ').replace('\n', ' ').replace('’', "'").replace('“', '"').replace('”', '"')
    for a, b in KEY_WORDS:
        s = re.sub(a, b, s)
    s = s.upper().replace('"', "'").replace(';', ',').replace('&', 'AND')
    s = ''.join(ch if ch in FONT_CHARS else ' ' for ch in s)
    s = re.sub(' +', ' ', s).strip()
    return s


def read_text(m, tid):
    for ext in ('.txt', ''):
        p = os.path.join(m.path, "'TEXT'", '%05d%s' % (tid, ext))
        if os.path.exists(p):
            return clean_text(open(p, 'rb').read().decode('mac_roman', 'replace'))
    return None


# ---------------------------------------------------------------------------
# Mansion order, references, models, coding, C output

FAMILY_ORDER = ['Hint House', 'House of Baron Garneau', 'Castle Doom', 'Tomb of Princes',
                'Knight Mansion', 'Chateau de Medusa', 'Falcon Manor', 'Cathedral Towers',
                'Nightmare Mansion', 'The Great Escape', 'Spider Palace']
DIFFS = ['Easy', 'Normal', 'Hard']
BACKOFF_T = 64          # full grid contexts seen fewer times than this use the backoff context
BACKOFF_BIT = 0x80000000
CTX_HASH_BITS = 12


def family_of(name):
    for d in DIFFS:
        if name.endswith(' ' + d):
            return name[:-len(d) - 1], d
    return name, 'Normal'


def cget(g, r, c):
    if r < 0 or c < 0 or c >= COLS:
        return EDGE
    return g[r][c]


def full_key(g, R, r, c):
    return (((cget(g, r - 1, c) * 32 + cget(g, r, c - 1)) * 32 + cget(g, r - 1, c - 1)) * 32
            + (R[r][c] if R is not None else NOREF))


def back_key(g, R, r, c):
    return BACKOFF_BIT | ((cget(g, r - 1, c) * 32 + cget(g, r, c - 1)) * 32
                         + (R[r][c] if R is not None else NOREF))


class Encoder(rc.Encoder):
    def finish(self):
        """Shortest flush: the fewest bytes that pin a value inside [low, low + range);
        the decoder reads zeros past the end."""
        for k in range(1, 5):
            sh = 32 - 8 * k
            v = ((self.low + (1 << sh) - 1) >> sh) << sh if sh else self.low
            if v - self.low < self.range and v <= rc.M32:
                for i in range(k):
                    self.out.append((v >> (24 - 8 * i)) & 0xFF)
                return bytes(self.out)
        raise AssertionError


class ModelPool:
    """Static distributions, each a sorted list of (symbol, freq) summing to rc.TOTAL."""
    def __init__(self):
        self.counts = []

    def new(self):
        self.counts.append(Counter())
        return len(self.counts) - 1

    def finalize(self):
        self.dists = [rc.quantize(c) if c else [(0, rc.TOTAL)] for c in self.counts]

    def encode(self, enc, mi, sym):
        cum = 0
        for s, f in self.dists[mi]:
            if s == sym:
                enc.encode(cum, f)
                return
            cum += f
        raise KeyError((mi, sym))

    def decode(self, dec, mi):
        v = dec.get_freq()
        cum = 0
        for s, f in self.dists[mi]:
            if cum + f > v:
                dec.decode(cum, f)
                return s
            cum += f
        raise AssertionError


def lcs_ops(ref, cur):
    """Edit script turning ref into cur: list of ('copy'|'skip'|'new', item)."""
    n, m = len(ref), len(cur)
    L = [[0] * (m + 1) for _ in range(n + 1)]
    for i in range(n - 1, -1, -1):
        for j in range(m - 1, -1, -1):
            L[i][j] = L[i + 1][j + 1] + 1 if ref[i] == cur[j] else max(L[i + 1][j], L[i][j + 1])
    ops, i, j = [], 0, 0
    while i < n or j < m:
        if i < n and j < m and ref[i] == cur[j]:
            ops.append(('copy', None)); i += 1; j += 1
        elif j < m and (i >= n or L[i][j + 1] >= L[i + 1][j]):
            ops.append(('new', cur[j])); j += 1
        else:
            ops.append(('skip', None)); i += 1
    return ops


OP_END, OP_COPY, OP_SKIP, OP_NEW = range(4)


def object_symbols(ops, ref_len):
    """Yields (model_kind, context, symbol) for one room's object ops."""
    prev_op, prev_type, left = 0, 0, ref_len
    for op, item in ops + [('end', None)]:
        code = {'copy': OP_COPY, 'skip': OP_SKIP, 'new': OP_NEW, 'end': OP_END}[op]
        yield ('op', prev_op * 2 + (1 if left > 0 else 0), code)
        prev_op = code
        if op in ('copy', 'skip'):
            left -= 1
        if op == 'new':
            t = item[0]
            base = t & 0x7F
            yield ('type', prev_type, t)
            prev_type = base
            x, y = item[1], item[2]
            yield (('f', base, 0), 0, x >> 2)
            yield (('f', base, 1), 0, x & 3)
            yield (('f', base, 2), 0, y >> 3)
            yield (('f', base, 3), 0, y & 7)
            for k, p in enumerate(item[3:]):
                yield (('f', base, 4 + k), 0, p)


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    gen = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'build', 'gen')
    os.makedirs(gen, exist_ok=True)

    names = mansion_names()
    order = [f + ' ' + d for f in FAMILY_ORDER for d in DIFFS if (f + ' ' + d) in names]
    assert len(order) == len(names)
    mansions = {n: Mansion(n) for n in order}

    texts, text_index = [], {}
    def text_id(s):
        if s not in text_index:
            text_index[s] = len(texts)
            texts.append(s)
        return text_index[s]

    rooms = {}
    for n in order:
        m = mansions[n]
        lst = []
        for rid in m.room_ids:
            g = room_grid(m.layers(rid))
            sprites = m.sprites(rid)
            sign_ids = {}
            for s in sprites:
                if s['type'] == 38 and s['p3'] >= 0:
                    t = read_text(m, s['p3'])
                    if t:
                        sign_ids[s['p3']] = text_id(t)
            objs, hero = encode_objects(m, rid, sprites, g, sign_ids)
            levl = m.levl(rid) or bytes(0x2c)
            bg = m.res('BGND', rid)
            bgi = (struct.unpack('>h', bg[:2])[0] - 10000) if bg else 0
            r, c = m.rowcol(rid)
            music = struct.unpack('>h', levl[2:4])[0]
            lst.append(dict(rid=rid, row=r, col=c, grid=g, objs=objs, hero=hero,
                            dark=levl[0], outdoor=levl[0x15], bg=max(0, min(7, bgi)),
                            music=max(0, min(3, music))))
        lst.sort(key=lambda x: (x['row'], x['col']))
        rooms[n] = lst

    def ref_room(n, rr):
        f, d = family_of(n)
        if d == 'Normal' or (f + ' Normal') not in rooms:
            return None
        for x in rooms[f + ' Normal']:
            if x['rid'] == rr['rid']:
                return x
        return None

    # ---- grid model
    full_counts = Counter()
    for n in order:
        for rr in rooms[n]:
            R = ref_room(n, rr)
            rr['ref'] = R
            Rg = R['grid'] if R else None
            rr['same'] = Rg is not None and Rg == rr['grid']
            if rr['same']:
                continue
            for r in range(ROWS):
                for c in range(COLS):
                    full_counts[full_key(rr['grid'], Rg, r, c)] += 1
    keep = {k for k, v in full_counts.items() if v >= BACKOFF_T}

    def grid_key(g, Rg, r, c):
        k = full_key(g, Rg, r, c)
        return k if k in keep else back_key(g, Rg, r, c)

    pool = ModelPool()
    grid_counts = defaultdict(Counter)
    for n in order:
        for rr in rooms[n]:
            if rr['same']:
                continue
            Rg = rr['ref']['grid'] if rr['ref'] else None
            g = rr['grid']
            for r in range(ROWS):
                for c in range(COLS):
                    grid_counts[grid_key(g, Rg, r, c)][g[r][c]] += 1
    ctx_keys = sorted(grid_counts)
    ctx_model = {}
    for k in ctx_keys:
        mi = pool.new()
        pool.counts[mi] = grid_counts[k]
        ctx_model[k] = mi

    # ---- object models
    for n in order:
        for rr in rooms[n]:
            refobjs = rr['ref']['objs'] if rr['ref'] else []
            rr['ops'] = lcs_ops(refobjs, rr['objs'])
    obj_model = {}
    def om(kind, ctxv):
        key = (kind, ctxv)
        if key not in obj_model:
            obj_model[key] = pool.new()
        return obj_model[key]
    # fixed model layout so the C side can compute indices
    OP_BASE = len(pool.counts)
    for c in range(8):
        om('op', c)
    TYPE_BASE = len(pool.counts)
    for c in range(64):
        om('type', c)
    nparams = {}
    for n in order:
        for rr in rooms[n]:
            for op, item in rr['ops']:
                if op == 'new':
                    b = item[0] & 0x7F
                    assert nparams.setdefault(b, len(item) - 3) == len(item) - 3, (b, item)
    FIELD_BASE = {}
    for b in sorted(nparams):
        FIELD_BASE[b] = len(pool.counts)
        for k in range(4 + nparams[b]):
            om(('f', b, k), 0)
    for n in order:
        for rr in rooms[n]:
            for kind, cv, sym in object_symbols(rr['ops'], len(rr['ref']['objs']) if rr['ref'] else 0):
                pool.counts[om(kind, cv)][sym] += 1
    pool.finalize()

    # ---- encode and verify
    for n in order:
        for rr in rooms[n]:
            if rr['same']:
                rr['gcode'] = b''
            else:
                Rg = rr['ref']['grid'] if rr['ref'] else None
                g = rr['grid']
                enc = Encoder()
                for r in range(ROWS):
                    for c in range(COLS):
                        pool.encode(enc, ctx_model[grid_key(g, Rg, r, c)], g[r][c])
                rr['gcode'] = enc.finish()
                dec = rc.Decoder(rr['gcode'])
                d = [[0] * COLS for _ in range(ROWS)]
                for r in range(ROWS):
                    for c in range(COLS):
                        d[r][c] = pool.decode(dec, ctx_model[grid_key(d, Rg, r, c)])
                assert d == g, (n, rr['rid'])
            enc = Encoder()
            for kind, cv, sym in object_symbols(rr['ops'], len(rr['ref']['objs']) if rr['ref'] else 0):
                pool.encode(enc, om(kind, cv), sym)
            rr['ocode'] = enc.finish()
            if len(rr['ops']) == 0:
                pass

    write_c(gen, order, rooms, mansions, ctx_keys, ctx_model, pool, texts,
            OP_BASE, TYPE_BASE, FIELD_BASE, nparams)


def c_array(ctype, name, vals, per=20, fmt='%d'):
    body = []
    for i in range(0, len(vals), per):
        body.append('  ' + ','.join(fmt % v for v in vals[i:i + per]) + ',')
    if not vals:
        body = ['  0']
    return 'const %s %s[%d] = {\n%s\n};\n' % (ctype, name, max(1, len(vals)), '\n'.join(body))


def write_c(gen, order, rooms, mansions, ctx_keys, ctx_model, pool, texts,
            OP_BASE, TYPE_BASE, FIELD_BASE, nparams):
    model_first, pair_sym, pair_cum = [], [], []
    for d in pool.dists:
        model_first.append(len(pair_sym))
        cum = 0
        for s, f in d:
            pair_sym.append(s)
            pair_cum.append(cum)
            cum += f
    model_first.append(len(pair_sym))
    assert [ctx_model[k] for k in ctx_keys] == list(range(len(ctx_keys)))

    grid_blob, obj_blob, room_bytes, mrecs = bytearray(), bytearray(), bytearray(), []
    total = 0
    for n in order:
        lst = rooms[n]
        m = mansions[n]
        gbase, obase = len(grid_blob), len(obj_blob)
        start, hx, hy = 0, 320, 300
        for i, rr in enumerate(lst):
            if rr['rid'] == m.start_room:
                start = i
                if rr['hero']:
                    hx, hy = rr['hero']
            flags = ((1 if rr['dark'] else 0) | (2 if rr['outdoor'] else 0) |
                     (4 if rr['same'] else 0) | (rr['bg'] << 3) | (rr['music'] << 6))
            room_bytes += struct.pack('<BBBHH', rr['row'], rr['col'], flags,
                                      len(rr['gcode']), len(rr['ocode']))
            grid_blob += rr['gcode']
            obj_blob += rr['ocode']
        fam, diff = family_of(n)
        ref_m = order.index(fam + ' Normal') if diff != 'Normal' else 0xFF
        mrecs.append((fam.upper(), DIFFS.index(diff), total, len(lst), start, hx, hy,
                      gbase, obase, ref_m, m.total_secrets))
        total += len(lst)

    text_blob, text_off = bytearray(), []
    for t in texts:
        text_off.append(len(text_blob))
        text_blob += bytes(FONT_CHARS.index(ch) for ch in t) + b'\xff'

    field_base = [FIELD_BASE.get(b, 0xFFFF) for b in range(64)]
    field_np = [nparams.get(b, 0) for b in range(64)]

    with open(os.path.join(gen, 'mansion_data.h'), 'w') as f:
        f.write('/* Generated by tools/build_data.py. Do not edit. */\n#ifndef MANSION_DATA_H\n#define MANSION_DATA_H\n\n')
        for k, v in [('NUM_MANSIONS', len(order)), ('NUM_ROOMS', total), ('NUM_CTX', len(ctx_keys)),
                     ('NUM_MODELS', len(pool.dists)), ('NUM_PAIRS', len(pair_sym)), ('NUM_TEXTS', len(texts)),
                     ('MODEL_OP_BASE', OP_BASE), ('MODEL_TYPE_BASE', TYPE_BASE),
                     ('BACKOFF_BIT', '0x80000000u'), ('CTX_HASH_BITS', CTX_HASH_BITS), ('RC_TOT_BITS', rc.TOT_BITS)]:
            f.write('#define %s %s\n' % (k, v))
        f.write('\nextern const unsigned int g_ctxKeys[];\nextern const unsigned short g_ctxHash[];\nextern const unsigned short g_modelFirst[];\n'
                'extern const unsigned char g_pairSym[];\nextern const unsigned short g_pairCum[];\n'
                'extern const unsigned char g_gridBlob[];\nextern const unsigned char g_objBlob[];\n'
                'extern const unsigned char g_roomBytes[];\nextern const unsigned char g_textBlob[];\n'
                'extern const unsigned short g_textOff[];\nextern const unsigned short g_fieldBase[64];\n'
                'extern const unsigned char g_fieldParams[64];\n')
        f.write('\n#endif\n')

    with open(os.path.join(gen, 'mansion_data.c'), 'w') as f:
        f.write('/* Generated by tools/build_data.py from the original Midnight Mansion HD mansions. */\n')
        f.write('#include "game.h"\n\n')
        f.write(c_array('unsigned int', 'g_ctxKeys', ctx_keys, 8, '0x%x'))
        # open-addressing hash table over the keys (data.c ctx_find), entries are index+1
        hbits = CTX_HASH_BITS; hsize = 1 << hbits; table = [0] * hsize
        for i, k in enumerate(ctx_keys):
            h = ((k * 2654435761) & 0xFFFFFFFF) >> (32 - hbits)
            while table[h]:
                h = (h + 1) & (hsize - 1)
            table[h] = i + 1
        f.write(c_array('unsigned short', 'g_ctxHash', table, 16, '%d'))
        f.write(c_array('unsigned short', 'g_modelFirst', model_first))
        f.write(c_array('unsigned char', 'g_pairSym', pair_sym, 32))
        f.write(c_array('unsigned short', 'g_pairCum', pair_cum))
        f.write(c_array('unsigned char', 'g_gridBlob', list(grid_blob), 32))
        f.write(c_array('unsigned char', 'g_objBlob', list(obj_blob), 32))
        f.write(c_array('unsigned char', 'g_roomBytes', list(room_bytes), 28))
        f.write(c_array('unsigned char', 'g_textBlob', list(text_blob), 32))
        f.write(c_array('unsigned short', 'g_textOff', text_off))
        f.write(c_array('unsigned short', 'g_fieldBase', field_base, 16))
        f.write(c_array('unsigned char', 'g_fieldParams', field_np, 32))
        f.write('const MansionRec g_mansions[%d] = {\n' % len(mrecs))
        for r in mrecs:
            f.write('  { "%s", %d, %d, %d, %d, %d, %d, %u, %u, %d, %d },\n' % r)
        f.write('};\n')

    model_bytes = len(ctx_keys) * 4 + len(model_first) * 2 + len(pair_sym) * 3
    print('mansions %d, rooms %d' % (len(order), total))
    print('models %d bytes (%d grid contexts, %d models, %d pairs)' % (model_bytes, len(ctx_keys), len(pool.dists), len(pair_sym)))
    print('grids %d, objects %d, room table %d, text %d (%d strings)' % (
        len(grid_blob), len(obj_blob), len(room_bytes), len(text_blob), len(texts)))
    print('TOTAL %d bytes' % (model_bytes + len(grid_blob) + len(obj_blob) + len(room_bytes) + len(text_blob)))
    maxobj = max(len(rr['objs']) for n in order for rr in rooms[n])
    maxcoin = max(sum(1 for row in rr['grid'] for v in row if v in (C_COIN50, C_COIN25, C_GEM100, C_GEM200)) for n in order for rr in rooms[n])
    print('max objects/room %d, max coins/room %d, params %s' % (maxobj, maxcoin, sorted(nparams.items())))


if __name__ == '__main__':
    main()
