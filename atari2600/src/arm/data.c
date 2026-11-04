/* data.c - reading the packed mansions: room table, range decoder, grid and
 * object streams (format: tools/build_data.py). */
#include "game.h"

#define TOTAL (1u << RC_TOT_BITS)
#define TOP   (1u << 24)
#define BOT   (1u << 16)

typedef struct {
    u32 low, range, code;
    const u8 *p, *end;
} RC;

static inline u32 rc_byte(RC *r)
{
    u32 b = r->p < r->end ? *r->p : 0;
    r->p++;
    return b;
}

static void rc_init(RC *r, const u8 *p, unsigned len)
{
    r->p = p;
    r->end = p + len;
    r->low = 0;
    r->range = 0xFFFFFFFFu;
    r->code = 0;
    for (int i = 0; i < 4; i++)
        r->code = (r->code << 8) | rc_byte(r);
}

static unsigned rc_decode(RC *r, unsigned model)
{
    unsigned first = g_modelFirst[model], last = g_modelFirst[model + 1];
    unsigned i = first, cum, freq;

    r->range >>= RC_TOT_BITS;
    if (last - first > 1) {
        /* v = (code - low) / range, at most TOTAL-1: a shift-and-subtract
         * loop over RC_TOT_BITS bits instead of a full 32-bit divide */
        u32 x = r->code - r->low, v = 0;
        for (int b = RC_TOT_BITS - 1; b >= 0; b--) {
            u32 t = r->range << b;
            if (x >= t) { x -= t; v |= 1u << b; }
        }
        /* binary search for the last pair with cum <= v */
        unsigned lo = first, hi = last - 1;
        while (lo < hi) {
            unsigned mid = (lo + hi + 1) >> 1;
            if (g_pairCum[mid] <= v) lo = mid; else hi = mid - 1;
        }
        i = lo;
    }
    cum = g_pairCum[i];
    freq = (i + 1 < last ? g_pairCum[i + 1] : TOTAL) - cum;
    r->low += cum * r->range;
    r->range *= freq;
    for (;;) {
        if ((r->low ^ (r->low + r->range)) >= TOP) {
            if (r->range >= BOT)
                break;
            r->range = (0u - r->low) & (BOT - 1);
        }
        r->code = (r->code << 8) | rc_byte(r);
        r->low <<= 8;
        r->range <<= 8;
    }
    return g_pairSym[i];
}

/* ------------------------------------------------------------ room table */

const u8 *room_rec(unsigned mansion, unsigned index)
{
    return g_roomBytes + (unsigned)(g_mansions[mansion].firstRoom + index) * ROOM_REC_SIZE;
}

unsigned mansion_count(unsigned m)
{
    return g_mansions[m].count;
}

/* rooms are sorted by (row, col) */
int room_find(unsigned mansion, unsigned row, unsigned col)
{
    int lo = 0, hi = g_mansions[mansion].count - 1;
    unsigned key = (row << 8) | col;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        const u8 *r = room_rec(mansion, mid);
        unsigned k = ((unsigned)r[0] << 8) | r[1];
        if (k == key) return mid;
        if (k < key) lo = mid + 1; else hi = mid - 1;
    }
    return -1;
}

static void room_offsets(unsigned mansion, unsigned index, u32 *gOff, u32 *oOff)
{
    u32 g = g_mansions[mansion].gridBase, o = g_mansions[mansion].objBase;
    const u8 *r = room_rec(mansion, 0);
    for (unsigned i = 0; i < index; i++, r += ROOM_REC_SIZE) {
        g += r[3] | (r[4] << 8);
        o += r[5] | (r[6] << 8);
    }
    *gOff = g;
    *oOff = o;
}

/* ------------------------------------------------------------ decoding */

/* context lookup: an open-addressing hash table made by build_data.py
 * (a binary search per cell was too slow: ~2,000 cells per room load) */
#define CTX_HASH_SIZE (1u << CTX_HASH_BITS)

static inline unsigned ctx_hash(u32 key)
{
    return (key * 2654435761u) >> (32 - CTX_HASH_BITS);
}

static int ctx_find(u32 key)
{
    unsigned h = ctx_hash(key);
    for (;;) {
        unsigned e = g_ctxHash[h];
        if (!e) return -1;
        if (g_ctxKeys[e - 1] == key) return (int)e - 1;
        h = (h + 1) & (CTX_HASH_SIZE - 1);
    }
}

static void decode_grid(u8 *g, const u8 *ref, const u8 *code, unsigned len)
{
    RC r;
    rc_init(&r, code, len);
    for (int i = 0, row = 0; row < ROWS; row++) {
        for (int col = 0; col < COLS; col++, i++) {
            u32 u = row > 0 ? g[i - COLS] : EDGE;
            u32 l = col > 0 ? g[i - 1] : EDGE;
            u32 ul = (row > 0 && col > 0) ? g[i - COLS - 1] : EDGE;
            u32 rf = ref ? ref[i] : NOREF;
            int m = ctx_find(((u * 32 + l) * 32 + ul) * 32 + rf);
            if (m < 0)
                m = ctx_find(BACKOFF_BIT | ((u * 32 + l) * 32 + rf));
            g[i] = m < 0 ? 0 : (u8)rc_decode(&r, m);
        }
    }
}

static u8 s_refRecs[MAX_OBJ][10];
static u8 s_refGrid[NCELLS];

static unsigned decode_objects(u8 (*out)[10], const u8 *code, unsigned len,
                               u8 (*ref)[10], unsigned nref)
{
    RC r;
    unsigned n = 0, refpos = 0, left = nref, prevOp = 0, prevType = 0;
    rc_init(&r, code, len);
    for (;;) {
        unsigned op = rc_decode(&r, MODEL_OP_BASE + prevOp * 2 + (left > 0 ? 1 : 0));
        prevOp = op;
        if (op == 0 || n >= MAX_OBJ)
            break;
        if (op == 1) {              /* copy */
            mem_copy(out[n++], ref[refpos++], 10);
            left--;
        } else if (op == 2) {       /* skip */
            refpos++;
            left--;
        } else {                    /* new */
            unsigned t = rc_decode(&r, MODEL_TYPE_BASE + prevType);
            unsigned base = t & 0x7F, fb = g_fieldBase[base], np = g_fieldParams[base];
            u8 *o = out[n++];
            mem_set(o, 0, 10);
            prevType = base;
            o[0] = (u8)t;
            unsigned xc = rc_decode(&r, fb), xs = rc_decode(&r, fb + 1);
            unsigned yr = rc_decode(&r, fb + 2), ys = rc_decode(&r, fb + 3);
            o[1] = (u8)((xc << 2) | xs);
            o[2] = (u8)((yr << 3) | ys);
            for (unsigned k = 0; k < np && k < 7; k++)
                o[3 + k] = (u8)rc_decode(&r, fb + 4 + k);
        }
    }
    return n;
}

void room_decode(unsigned mansion, unsigned index, u8 *grid, u8 (*recs)[10], u8 *nrec)
{
    const u8 *rr = room_rec(mansion, index);
    u32 gOff, oOff;
    unsigned nref = 0;
    const u8 *refGrid = 0;
    unsigned refm = g_mansions[mansion].refMansion;

    if (refm != 0xFF) {
        int ri = room_find(refm, rr[0], rr[1]);
        if (ri >= 0) {
            const u8 *q = room_rec(refm, ri);
            u32 g2, o2;
            room_offsets(refm, ri, &g2, &o2);
            decode_grid(s_refGrid, 0, g_gridBlob + g2, q[3] | (q[4] << 8));
            nref = decode_objects(s_refRecs, g_objBlob + o2, q[5] | (q[6] << 8), 0, 0);
            refGrid = s_refGrid;
        }
    }
    room_offsets(mansion, index, &gOff, &oOff);
    if ((rr[2] & RF_SAME) && refGrid)
        mem_copy(grid, refGrid, NCELLS);
    else
        decode_grid(grid, refGrid, g_gridBlob + gOff, rr[3] | (rr[4] << 8));
    *nrec = (u8)decode_objects(recs, g_objBlob + oOff, rr[5] | (rr[6] << 8), s_refRecs, nref);
}
