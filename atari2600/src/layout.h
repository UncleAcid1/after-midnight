/*
 * layout.h - memory map shared by the 6507 kernel and the ARM code.
 * tools/gen_layout.py turns the #defines into build/gen/layout.inc for DASM.
 * One "#define NAME value" per line; values are decimal or 0x hex.
 */
#ifndef LAYOUT_H
#define LAYOUT_H

/* ---- ARM addresses ---- */
#define DD_BASE_ARM     0x40000800   /* display data: offset 0 of every datastream */
#define DS_PTR_ARM      0x40000098   /* datastream pointers (4 bytes each) */
#define DS_INC_ARM      0x40000124   /* datastream increments (4 bytes each) */

/* ---- comms (6507 writes these with DSPTR/DSWRITE) ---- */
#define DD_IN_FUNC      0x000        /* 1 = game update (overscan), 2 = build the frame (VBLANK) */
#define DD_IN_SWCHA     0x001
#define DD_IN_INPT4     0x002
#define DD_IN_INPT5     0x003
#define DD_IN_SWCHB     0x004

/* ---- tables (byte offsets in display data) ---- */
#define DD_HDR          0x0100       /* frame header, read in VBLANK (stream S_HDR) */
#define DD_LINE_BASE    0x0200       /* 14 line tables, 0x100 bytes each */
#define DD_JMP          0x1000       /* kernel routine per line, 2 bytes each */
#define DD_TEXT         0x1200       /* 8 text tables, 0x40 bytes each */

/* ---- datastreams ---- */
#define S_COLUPF        0
#define S_GRP0          1
#define S_GRP1          2
#define S_COLUP0        3
#define S_PF2L          4
#define S_COLUP1        5
#define S_PF0R          6
#define S_PF1R          7
#define S_PF2R          8
#define S_HMP0          9
#define S_HMP1          10
#define S_PF0L          11           /* next line's left PF0, written at the end of a line */
#define S_PF1L          12           /* next line's left PF1 */
#define S_X             13           /* next line's COLUBK (routine KG) or NUSIZ1 (routine KGN) */
#define S_T0            14           /* text: 6 glyph columns, then COLUP0, COLUP1 */
#define S_T1            15
#define S_T2            16
#define S_T3            17
#define S_T4            18
#define S_T5            19
#define S_TC0           20
#define S_TC1           21
#define S_HDR           22
#define NUM_LINE_TABLES 14

/* header byte order (S_HDR) */
#define HDR_P0X         0
#define HDR_P1X         1
#define HDR_CTRLPF      2
#define HDR_NUSIZ0      3
#define HDR_NUSIZ1      4
#define HDR_AUDC0       5
#define HDR_AUDF0       6
#define HDR_AUDV0       7
#define HDR_AUDC1       8
#define HDR_AUDF1       9
#define HDR_AUDV1       10
#define HDR_HUDBK       11
#define HDR_SIZE        12

/* frame timing */
#define VBLANK_TIM      44
#define OVERSCAN_TIM    35

#endif
