#!/usr/bin/env python3
"""src/layout.h -> build/gen/layout.inc (DASM)."""
import re, sys
out = []
for line in open(sys.argv[1]):
    m = re.match(r'#define\s+(\w+)\s+(0x[0-9A-Fa-f]+|\d+)\b', line)
    if m:
        v = m.group(2)
        out.append('%s = %s' % (m.group(1), '$' + v[2:] if v.startswith('0x') else v))
open(sys.argv[2], 'w').write('; Generated from src/layout.h\n' + '\n'.join(out) + '\n')
