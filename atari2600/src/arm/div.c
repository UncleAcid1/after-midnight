/* div.c - integer division in Thumb code. libgcc's versions are ARM-state code,
 * which the CDFJ+ ARM emulation in Stella (Thumb only) cannot run. */
typedef unsigned int u32;
typedef unsigned long long u64;

static u32 udivmod(u32 n, u32 d, u32 *rem)
{
    u32 q = 0, r = 0;
    if (d == 0) { *rem = 0; return 0xFFFFFFFFu; }
    if (n < d) { *rem = n; return 0; }
    int bit = 31;
    while (!((n >> bit) & 1)) bit--;
    for (; bit >= 0; bit--) {
        r = (r << 1) | ((n >> bit) & 1);
        if (r >= d) { r -= d; q |= 1u << bit; }
    }
    *rem = r;
    return q;
}

u32 __aeabi_uidiv(u32 n, u32 d)
{
    u32 r;
    return udivmod(n, d, &r);
}

u64 __aeabi_uidivmod(u32 n, u32 d)
{
    u32 r, q = udivmod(n, d, &r);
    return ((u64)r << 32) | q;
}

int __aeabi_idiv(int n, int d)
{
    u32 r, q = udivmod(n < 0 ? (u32)-n : (u32)n, d < 0 ? (u32)-d : (u32)d, &r);
    return ((n < 0) != (d < 0)) ? -(int)q : (int)q;
}

u64 __aeabi_idivmod(int n, int d)
{
    u32 r, q = udivmod(n < 0 ? (u32)-n : (u32)n, d < 0 ? (u32)-d : (u32)d, &r);
    int qs = ((n < 0) != (d < 0)) ? -(int)q : (int)q;
    int rs = n < 0 ? -(int)r : (int)r;
    return ((u64)(u32)rs << 32) | (u32)qs;
}
