/* cdfj.h - CDFJ+ datastreams, ARM side. */
#ifndef CDFJ_H
#define CDFJ_H
#include <stdint.h>
#include "layout.h"

#define DS_PTR(n) (*(volatile uint32_t *)(DS_PTR_ARM + 4u * (n)))
#define DS_INC(n) (*(volatile uint32_t *)(DS_INC_ARM + 4u * (n)))
#define DD        ((volatile uint8_t *)DD_BASE_ARM)
#define DDP(off)  ((uint8_t *)(DD_BASE_ARM + (off)))

/* point stream n at display-data offset off; one byte per fetch */
static inline void ds_set(unsigned n, unsigned off)
{
    DS_PTR(n) = (uint32_t)off << 16;
    DS_INC(n) = 0x100;
}
#endif
