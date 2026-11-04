#!/usr/bin/env python3
"""Writes build/gen/autoplay.h from a script like "60:F 70: 100:R 140:RF".
Keys: U D L R (joystick), F (fire), S (select switch)."""
import sys
bits = {'U': 1, 'D': 2, 'L': 4, 'R': 8, 'F': 16, 'S': 32}
vals = [0, 0]
for tok in sys.argv[2].split():
    f, k = tok.split(':')
    vals += [int(f), sum(bits[c] for c in k)]
open(sys.argv[1], 'w').write('static const u16 g_autoplay[] = {%s};\n' % ','.join(map(str, vals)))
