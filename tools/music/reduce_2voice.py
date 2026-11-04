#!/usr/bin/env python3
"""Reduce a multi-track MIDI to 2 voices (melody + bass) for the Atari 2600.

    python3 reduce_2voice.py "Opening Music - MIDI v3.mid" "Opening Music - 2600 v4.mid" [--grid 0.13763 --origin 0.0534]

At every moment: voice 1 = the lowest sounding note (bass/pedal), voice 2 = the
highest (the tune). Inner notes are dropped. Tiny fragments shorter than half a
16th are merged away, and with --quantize note starts snap to the 16th grid
(from --intro on). Also writes a square-wave preview WAV next to the output.
Needs: pip install mido numpy soundfile
"""
import argparse, mido, numpy as np

ap = argparse.ArgumentParser()
ap.add_argument('src'); ap.add_argument('dst')
ap.add_argument('--grid', type=float, default=0.13763)
ap.add_argument('--origin', type=float, default=0.0534)
ap.add_argument('--intro', type=float, default=8.86)
ap.add_argument('--quantize', action='store_true')
ap.add_argument('--bass-max', type=int, default=59, help='highest MIDI note voice 1 may use')
a = ap.parse_args()

# 1. read every note as [start_s, end_s, pitch]
notes, on = [], {}
t = 0.0
for msg in mido.MidiFile(a.src):
    t += msg.time
    if msg.type == 'note_on' and msg.velocity:
        on.setdefault((msg.channel, msg.note), []).append(t)
    elif msg.type in ('note_off', 'note_on') and (msg.channel, msg.note) in on and on[(msg.channel, msg.note)]:
        s = on[(msg.channel, msg.note)].pop(0); notes.append([s, t, msg.note])
end = max(n[1] for n in notes)

# 2. sample on a fine grid (1/4 of a 16th) and pick lowest/highest
step = a.grid / 4
times = np.arange(0, end, step)
def pick(f, ok):
    out = []
    for tm in times:
        c = [n for n in notes if n[0] <= tm + 1e-4 < n[1] and ok(n)]
        out.append((f(c, key=lambda n: n[2]) if c else None))
    return out
lo = pick(min, lambda n: n[2] <= a.bass_max)
hi = pick(max, lambda n: True)

def voice(samples, avoid=None):
    out, cur = [], None
    for i, n in enumerate(samples):
        if avoid is not None and n is not None and avoid[i] is n: n = None
        if cur and (n is None or n is not cur[3]):
            out.append(cur); cur = None
        if n is not None and cur is None: cur = [times[i], times[i] + step, n[2], n]
        elif cur: cur[1] = times[i] + step
    if cur: out.append(cur)
    out = [o[:3] for o in out if o[1] - o[0] >= a.grid / 2]
    if a.quantize:
        q = lambda x: x if x < a.intro else a.origin + round((x - a.origin) / a.grid) * a.grid
        out = [[q(s), q(e), p] for s, e, p in out]
        out = [o for o in out if o[1] > o[0]]
    for x, y in zip(out, out[1:]): x[1] = min(x[1], y[0])   # strictly one note at a time
    return out
v1 = voice(lo); v2 = voice(hi, avoid=lo)

# 3. write MIDI
tempo = mido.bpm2tempo(108.989)
mid = mido.MidiFile(ticks_per_beat=480)
for name, ns, ch in (('Voice 1 (bass)', v1, 0), ('Voice 2 (melody)', v2, 1)):
    tr = mido.MidiTrack(); mid.tracks.append(tr)
    tr += [mido.MetaMessage('track_name', name=name), mido.MetaMessage('set_tempo', tempo=tempo),
           mido.Message('program_change', program=19, channel=ch)]
    ev = sorted([(s, 1, p) for s, e, p in ns] + [(e, 0, p) for s, e, p in ns], key=lambda x: (x[0], x[1]))
    last = 0
    for tm, isOn, p in ev:
        tk = int(round(mido.second2tick(tm, 480, tempo)))
        tr.append(mido.Message('note_on', note=p, velocity=96 if isOn else 0, channel=ch, time=tk - last)); last = tk
mid.save(a.dst)

# 4. square-wave preview (roughly how the TIA will sound)
try:
    import soundfile as sf
    R = 44100; o = np.zeros(int((end + 1) * R))
    for ns in (v1, v2):
        for s, e, p in ns:
            n = np.arange(int(s * R), min(len(o), int(e * R)))
            o[n] += 0.2 * np.sign(np.sin(2 * np.pi * 440 * 2 ** ((p - 69) / 12) * n / R))
    sf.write(a.dst.rsplit('.', 1)[0] + ' preview.wav', o, R)
except ImportError:
    print('soundfile not installed: no preview WAV')
print(f'{len(notes)} notes in -> voice 1: {len(v1)}, voice 2: {len(v2)}')
