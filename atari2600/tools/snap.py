#!/usr/bin/env python3
"""Runs the ROM in Stella's debugger with a script and saves screenshots.

  tools/snap.py ROM OUTDIR "frame 120" "savesnap" "joy0right" ... 

The script commands are Stella debugger commands. Stella is started with its
own settings folder so the player's settings are untouched."""
import os, sys, subprocess, shutil, time, glob, tempfile

rom = os.path.abspath(sys.argv[1])
out = os.path.abspath(sys.argv[2])
cmds = sys.argv[3:]
os.makedirs(out, exist_ok=True)
base = tempfile.mkdtemp(prefix='mm26stella_')
snaps = os.path.join(base, 'snaps')
os.makedirs(snaps)
with open(os.path.join(base, 'autoexec.script'), 'w') as f:
    f.write('\n'.join(cmds + ['exitrom']) + '\n')
DEVARGS = (['-dev.settings', '1', '-dev.thumb.trapfatal', '1'] if os.environ.get('DEV') else ['-dev.settings', '0'])
cmd = ['stella', '-basedir', base, '-debug', *DEVARGS,
       '-snapsavedir', snaps, '-sssingle', '0', '-ss1x', '1', rom]
p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
try:
    p.wait(timeout=float(os.environ.get('SNAP_TIMEOUT', '60')))
except subprocess.TimeoutExpired:
    p.kill()
    print('timeout')
log = p.stdout.read().decode('utf8', 'replace')
for f in glob.glob(os.path.join(base, '**', '*.txt'), recursive=True) + glob.glob(os.path.join(base, '*ses*'), recursive=True):
    print('=== ' + f)
    print(open(f, errors='replace').read()[-4000:])
for i, s in enumerate(sorted(glob.glob(os.path.join(snaps, '*.png')), key=os.path.getmtime)):
    dst = os.path.join(out, 'shot%02d.png' % i)
    shutil.copy(s, dst)
    print(dst)
print(log[-3000:])
shutil.rmtree(base, ignore_errors=True)
