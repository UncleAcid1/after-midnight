"""Reads Midnight Mansion HD mansion folders (classic Mac resources split into files)."""
import os, struct, glob

GAME_DATA = os.path.join(os.path.dirname(__file__), '..', '..', 'original',
                         'Midnight Mansion HD.app', 'Contents', 'Resources', 'Game Data')
MANSIONS = os.path.join(GAME_DATA, 'Mansions')
LAYER_TYPES = ["TMAP", "TMAQ", "TMAR", "TMAS", "TMAT", "TMAU", "TMAV"]

def orig_tile(t):
    if t >= 0x5a2:
        return (t - 0x5a2) % 0xd2 + 1
    return t

class Mansion:
    def __init__(self, name):
        self.name = name
        self.path = os.path.join(MANSIONS, name)
        self.room_ids = sorted(int(os.path.basename(f)) for f in glob.glob(os.path.join(self.path, "'TMAP'", '*')))
        g = self.res('GAME', 128)
        self.start_room = struct.unpack('>h', g[0:2])[0]
        self.total_secrets = struct.unpack('>i', g[12:16])[0]
        n = g[0x30]
        self.title = g[0x31:0x31 + n].decode('mac_roman')

    def res(self, typ, rid):
        p = os.path.join(self.path, "'%s'" % typ, '%05d' % rid)
        if not os.path.exists(p):
            c = glob.glob(p + '.*')
            if not c:
                return None
            p = c[0]
        return open(p, 'rb').read()

    def layers(self, rid):
        out = []
        for t in LAYER_TYPES:
            d = self.res(t, rid)
            rows, cols = struct.unpack('>hh', d[:4])
            vals = struct.unpack('>%dh' % (rows * cols), d[4:4 + rows * cols * 2])
            out.append([list(vals[r * cols:(r + 1) * cols]) for r in range(rows)])
        return out

    def sprites(self, rid):
        d = self.res('SPRT', rid)
        if not d:
            return []
        n = struct.unpack('>i', d[:4])[0]
        out = []
        body = d[4:]
        size = 22
        for i in range(n):
            r = body[i * size:(i + 1) * size]
            typ, v, h, p3, p4, p5 = struct.unpack('>hhhhhh', r[0:12])
            oid = struct.unpack('>i', r[12:16])[0]
            p8, p9, p10 = struct.unpack('>hhh', r[16:22])
            out.append(dict(type=typ, v=v, h=h, p3=p3, p4=p4, p5=p5, id=oid, p8=p8, p9=p9, p10=p10))
        return out

    def levl(self, rid):
        return self.res('LEVL', rid)

    @staticmethod
    def rowcol(rid):
        return (rid - 200) // 200, (rid - 200) % 200

def mansion_names():
    return sorted(os.listdir(MANSIONS))
