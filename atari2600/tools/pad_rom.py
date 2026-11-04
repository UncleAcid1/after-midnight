#!/usr/bin/env python3
"""Pads the ROM to the next CDFJ+ size (64/128/256/512 KB) and checks it."""
import sys
d = open(sys.argv[1], 'rb').read()
for size in (64, 128, 256, 512):
    if len(d) <= size * 1024:
        break
else:
    sys.exit('ROM is %d bytes: over 512 KB' % len(d))
assert d[0x17F4:0x17F8] == bytes([0xDC, 0x7F, 0x00, 0x40]), 'C stack word missing'
out = d + b'\xff' * (size * 1024 - len(d))
open(sys.argv[2], 'wb').write(out)
print('%s: %d KB ROM, %d bytes used, %d free' % (sys.argv[2], size, len(d), size * 1024 - len(d)))
