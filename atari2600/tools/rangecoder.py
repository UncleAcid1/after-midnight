"""Carry-less range coder (Subbotin style), matching src/arm/rc.c bit for bit.

Every model distribution sums to TOTAL = 1 << TOT_BITS, so the decoder never divides.
"""
TOT_BITS = 12
TOTAL = 1 << TOT_BITS
TOP = 1 << 24
BOT = 1 << 16
M32 = 0xFFFFFFFF


class Encoder:
    def __init__(self):
        self.low = 0
        self.range = M32
        self.out = bytearray()

    def encode(self, cum, freq):
        r = self.range >> TOT_BITS
        self.low = (self.low + cum * r) & M32
        self.range = (r * freq) & M32
        self._norm()

    def _norm(self):
        while True:
            if (self.low ^ ((self.low + self.range) & M32)) >= TOP:
                if self.range >= BOT:
                    break
                self.range = (-self.low) & (BOT - 1)
            self.out.append((self.low >> 24) & 0xFF)
            self.low = (self.low << 8) & M32
            self.range = (self.range << 8) & M32

    def finish(self):
        for _ in range(4):
            self.out.append((self.low >> 24) & 0xFF)
            self.low = (self.low << 8) & M32
        return bytes(self.out)


class Decoder:
    def __init__(self, data, pos=0):
        self.data = data
        self.pos = pos
        self.low = 0
        self.range = M32
        self.code = 0
        for _ in range(4):
            self.code = ((self.code << 8) | self._byte()) & M32

    def _byte(self):
        b = self.data[self.pos] if self.pos < len(self.data) else 0
        self.pos += 1
        return b

    def get_freq(self):
        self.range >>= TOT_BITS
        v = ((self.code - self.low) & M32) // self.range
        return min(v, TOTAL - 1)

    def decode(self, cum, freq):
        self.low = (self.low + cum * self.range) & M32
        self.range = (self.range * freq) & M32
        while True:
            if (self.low ^ ((self.low + self.range) & M32)) >= TOP:
                if self.range >= BOT:
                    break
                self.range = (-self.low) & (BOT - 1)
            self.code = ((self.code << 8) | self._byte()) & M32
            self.low = (self.low << 8) & M32
            self.range = (self.range << 8) & M32


def quantize(counts):
    """counts: {sym: n} -> sorted [(sym, freq)] with freqs summing to TOTAL, each >= 1."""
    syms = sorted(counts)
    tot = sum(counts.values())
    if len(syms) == 1:
        return [(syms[0], TOTAL)]
    f = {s: max(1, int(counts[s] * TOTAL / tot)) for s in syms}
    diff = TOTAL - sum(f.values())
    order = sorted(syms, key=lambda s: -counts[s])
    i = 0
    while diff != 0:
        s = order[i % len(order)]
        if diff > 0:
            f[s] += 1; diff -= 1
        elif f[s] > 1:
            f[s] -= 1; diff += 1
        i += 1
    return [(s, f[s]) for s in syms]
