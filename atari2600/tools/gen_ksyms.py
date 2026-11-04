#!/usr/bin/env python3
"""DASM symbol file -> build/gen/kernel_syms.h (addresses of the kernel routines)."""
import sys
want = ['KG', 'KGN', 'KTX', 'KBL', 'KHUD', 'KEND']
syms = {}
for line in open(sys.argv[1]):
    p = line.split()
    if len(p) >= 2 and p[0] in want:
        syms[p[0]] = int(p[1], 16)
with open(sys.argv[2], 'w') as f:
    f.write('/* Generated from the DASM symbols. */\n')
    for k in want:
        f.write('#define ADDR_%s 0x%04x\n' % (k, syms[k]))
