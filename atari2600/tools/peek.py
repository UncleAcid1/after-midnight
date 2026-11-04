import sys
from mmdata import *
m = Mansion(sys.argv[1])
print(m.title, 'start', m.start_room, m.rowcol(m.start_room), 'rooms', len(m.room_ids), 'secrets', m.total_secrets)
print([m.rowcol(r) for r in m.room_ids])
rid = int(sys.argv[2]) if len(sys.argv) > 2 else m.start_room
L = m.layers(rid)
for li, lay in enumerate(L):
    s = set(orig_tile(t) for row in lay for t in row if t >= 0)
    print('layer', li, len(lay), 'x', len(lay[0]), 'tiles', sorted(s)[:40], len(s))
def ch(r, c):
    w = orig_tile(L[4][r][c])
    for li in (4, 5, 6, 3, 2, 1):
        t = L[li][r][c]
        if t < 0: continue
        t = orig_tile(t)
        if 1 <= t <= 0x1a2 and li == 4: return '#'
        if 0x20b <= t <= 0x240: return 'H'
        if 0x241 <= t <= 0x24b: return '='
        if 0x2c1 <= t <= 0x2c3: return '~'
        if 0x1fb <= t <= 0x1fc: return 'v'
    return ' '
for r in range(len(L[0])):
    print(''.join(ch(r, c) for c in range(len(L[0][0]))))
for s in m.sprites(rid): print(s)
