# Midnight Mansion 2600: handoff notes

A port of *Midnight Mansion HD* (Vern Jensen, ActionSoft 2011) to the **Atari 2600** as a
**CDFJ+** cartridge: the ARM coprocessor (Harmony/Melody/Encore) runs the game in C, and the
6507 runs a display-list kernel. Requests from the owner: all 31 mansions (10 houses × Easy/Normal/Hard,
plus Hint House), 2-player co-op from *After Midnight* (take turns, shared lives), "visually super
pretty", ROM limit **512 KB** (Harmony Encore). Use homebrew techniques: bank switching, the ARM, CDFJ+.

## Status (about 45%)

Working and verified in Stella:
- Build pipeline (`make`) → `build/MidnightMansion.bin`, 256 KB CDFJ+ ROM (214 KB used).
- Data converter: all 3,003 rooms packed into 169 KB. The C decoder matches Python on every room
  (host test: `build-host/host_test.c`).
- Kernel: the title screen renders correctly (sky gradient, big lettering, mansion silhouette, moon,
  bats, Jack, lightning), the 48-pixel text is correct, and sprite positioning/drift are calibrated.
- Mansion select screen with the mansion's blueprint map; autoplay input works.

Written but **not yet seen running**: gameplay (`hero.c`, `objects.c`, `room.c`), HUD, signs, map,
co-op swap, win/game over, sound (`sound.c`).

## Current blocker (start here)

Starting a mansion faults in the ARM code. Cause: **Stella's Thumbulator throws after 500,000 ARM
instructions in one CALLFN** (`Thumbulator.cxx:186`). `room_load` decodes the Normal reference room
(grid plus objects), then the room itself: 2 × 1,080 cells × (binary search over 1,767 contexts +
range decode), which is probably well over the limit. Real hardware would also stall.
Fix options (do one or both):
1. Faster context lookup: a direct index, e.g. a hash table built at power-on in RAM, or a
   two-level table keyed by (up, left) → small sorted list. Use shifts instead of the 32-bit
   divide in `rc_decode`: freq totals are 4096, but `(code-low)/range` still divides, so a
   Thumb divide routine (`src/arm/div.c`) runs per symbol, which is slow.
2. Decode incrementally over several frames (state machine: N rows per call; screen black or fading
   meanwhile). Cache the decoded reference grid when moving between rooms.
Then confirm with: `DEV=1 tools/test.sh OUT "0:" "frame 30" "saveSnap" -DSTART_MANSION=0 -DSTART_DIFF=1`.

## Layout

```
atari2600/
  Makefile               make / make run / make clean (B= and GEN= overridable)
  src/layout.h           shared memory map (→ build/gen/layout.inc for DASM)
  src/6502/main.asm      driver include, bank 0: kernel routines KG/KGN/KTX/KBL/KHUD/KEND,
                         frame loop, CallArm, PosObject (POS_ADJ=3, loop must not cross a page)
  src/arm/               boot.S, link.ld, cdfj.h, game.h, data.c (decoder), room.c, render.c,
                         hero.c, objects.c, screens.c, sound.c, main.c, div.c (Thumb divide)
  art/sprites.txt        all sprite art (8 px wide, a colour per line) → tools/art2c.py
  tools/                 build_data.py (converter), mmdata.py, rangecoder.py, art2c.py,
                         gen_layout.py, gen_ksyms.py, pad_rom.py, snap.py, test.sh, autoplay.py
  vendor/cdfjplus/       CDFJ+ 48-pin driver pieces (community template, Aganarr/CDFJplus-template)
```

## Key design facts

- ROM: driver $0000-$07FF, 6507 bank 0 $0800-$17FF (C stack/entry words at $17F4/$17F8),
  ARM code and data from $1800. RAM: driver 2 KB, display data 8 KB at $40000800, C .bss
  from $40002800, stack top $40007FDC (assumes 32 KB RAM, as Stella gives CDFJ+).
- Each frame: overscan CALLFN fn=1 (update), VBLANK CALLFN fn=2 (build display list).
  Inputs are written to DD offset 0 (func, SWCHA, INPT4, INPT5, SWCHB).
- Display list = FASTJMP stream (one routine address per line). KG line: HMOVE, PF ×6
  (asymmetric), COLUPF, GRP0/1, COLUP0/1, HMP0/1, next line's COLUBK; KGN swaps COLUBK for
  NUSIZ1. Exactly 76 cycles, `jmp FASTJMP1`. Fast fetch: `lda #(200+n)` reads stream n
  (FF_OFFSET=200: **never use immediates 200-235 in 6507 code**).
- Room = 27 rows × 6 lines = 162 lines; 40 PF cells of 4 px = the original's 40×27 tiles.
  Physics in original pixels (640×432, 24.8 fixed): walk 2.5, jump -8.5 (+0.55/frame), gravity 1.3,
  max fall 12, climb 2.2, death at a fall of 7 tiles or more. Screen: x/4, y*3/8.
- Sprites: two channels multiplexed by HMOVE drift (`render.c` schedule/emit, flicker on
  overflow); coins are P1 quad-width blocks; Jack on P0 with a colour per line.
- Data: grid cells (21 classes) range-coded with a static context model (up, left,
  up-left, plus the same cell in the Normal room; rare contexts back off); objects coded
  as copy/skip/new edits against the Normal room. `RF_SAME` rooms copy the reference grid.
- Stella testing: `tools/test.sh OUTDIR "autoplay" "frame N" "saveSnap" ... -DFLAGS`.
  Debugger joystick commands are overwritten each frame, so use autoplay (`-DAUTOPLAY`,
  keys U D L R F S). `-DSTART_MANSION=n -DSTART_DIFF=d [-DSTART_ROOM=i]` jumps into play.
  Run with DEV unset; `-dev.settings 1` shifts the picture during start-up.
- macOS make 3.81: no grouped targets. Don't link libgcc (ARM-state code; Thumbulator is Thumb only).

## Next steps after the blocker

1. See a room; tune wall/background palettes and the HUD; check sprite placement against
   the playfield (art bottom on the floor line).
2. Play-test hero physics (ladders, vines, poles, jumps through thin floors, fall damage,
   room exits), then enemies, doors/keys, levers, zappers (PF beams), platforms.
3. Frame line count: aim for 262 (VBLANK_TIM 44, OVERSCAN_TIM 35, TOTAL_LINES 191 in render.c).
4. Co-op check, sound, title polish (map squares need gaps), mansion order/progression.
5. Real hardware: the 48-pin driver suits 32 KB carts. Above 32 KB, the 64-pin CDFJ+ driver
   (AtariAge, needs a login) is needed for Melody/Encore boards; document this in a README.
6. Credit Vern Jensen as creator, and Thom Yorke (UncleAcid1) as owner. Never write the owner's
   real name (see ../CLAUDE.md).


## Update (blocker work)

* `rc_decode` no longer divides: the symbol search compares `cum * range` with `code - low` (one multiply per step).
* Context lookup uses a 4096-entry hash table in ROM (`g_ctxHash`, made by `build_data.py`, 8 KB; RAM had no room)
  instead of a binary search over 1,767 keys.
* Measured with qemu-arm (Thumb, -O2, one instruction per block): the worst room load (mansion 21, room 15,
  the room with the largest reference + own data) went from 1,314,801 to 409,027 ARM instructions; a typical
  room is about 200k. Stella's limit is 500,000 per CALLFN, so the update call that loads a room has ~90k left
  for the rest. Forcing `rc_decode` inline made it slower (511k: Thumb runs out of registers).
* Host check: all 3,003 rooms decode byte-for-byte the same as with the old decoder
  (`gcc -Isrc -Isrc/arm -Ibuild/gen tools/host_test.c src/arm/data.c build/gen/mansion_data.c`).
* Not yet confirmed in Stella: the cloud machine's Ubuntu Stella 6.7.1 shows only black, even on the title
  screen (probably no 32 KB CDFJ+ RAM in that version), so it can't be used; a current Stella (7.x) is needed. If the room load still exceeds the limit,
  do option 2 (decode over several frames, cache the reference grid).
