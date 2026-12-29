/* nv_copy.h - copying out of memory that is not cached, as fast as it goes. x86 with SSE2.
 * From valinet/nbt-aacp's src/remote/nv_read.h (bfd26ac7), only what the USB reads need.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 */
#ifndef BCL_NV_COPY_H
#define BCL_NV_COPY_H
#include <string.h>

#ifdef __SSE__
#define NV_READ_XMM , "xmm0", "xmm1", "xmm2", "xmm3"
#else   /* the compiler does not know them then, and does not use them (the car's build) */
#define NV_READ_XMM
#endif

/* Each read of such memory goes over the bus by itself, whatever its size: 16 bytes, not 4. from: to 16 bytes, n: to 64 */
static inline void nv_read16(void* to, const void* from, unsigned long n)
{
    for (n /= 64; n; --n) {
        __asm__ __volatile__("movdqa (%1), %%xmm0\n\tmovdqa 16(%1), %%xmm1\n\tmovdqa 32(%1), %%xmm2\n\tmovdqa 48(%1), %%xmm3\n\t"
                             "movdqu %%xmm0, (%0)\n\tmovdqu %%xmm1, 16(%0)\n\tmovdqu %%xmm2, 32(%0)\n\tmovdqu %%xmm3, 48(%0)"
                             : : "r"(to), "r"(from) : "memory" NV_READ_XMM);
        to = (char*)to + 64;
        from = (const char*)from + 64;
    }
}
/* the same from any address and of any length: what a USB transfer brought (usbd_alloc's memory is not cached either) */
static inline void nv_copy(void* to, const void* from, unsigned long n)
{
    unsigned long head = -(unsigned long)from & 15, body;
    if (head > n) head = n;
    body = (n - head) & ~63UL;
    memcpy(to, from, head);
    nv_read16((char*)to + head, (const char*)from + head, body);
    memcpy((char*)to + head + body, (const char*)from + head + body, n - head - body);
}

#endif
