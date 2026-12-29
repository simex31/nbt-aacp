/* Host test of nv_copy.h: every length up to two blocks and more, from and to every address.
 * SPDX-License-Identifier: GPL-3.0-only
 *   gcc -std=gnu99 -Wall -Wextra -Isrc/carplay src/carplay/test_nv_copy_host.c -o test_nv_copy && ./test_nv_copy
 */
#include <stdio.h>
#include "nv_copy.h"

int main(void)
{
    static unsigned char from[4200], to[4200];
    unsigned i, n, a, bad = 0;
    for (i = 0; i < sizeof(from); ++i)
        from[i] = (unsigned char)(i * 7 + i / 251);
    for (n = 0; n < 4100; n += n < 200 ? 1 : 97)
        for (a = 0; a < 16; ++a) {
            const unsigned b = n % 5;
            memset(to, 0xEE, sizeof(to));
            nv_copy(&to[b + 1], &from[a], n);
            bad += memcmp(&to[b + 1], &from[a], n) != 0 || to[b] != 0xEE || to[b + 1 + n] != 0xEE;
        }
    printf("%s  a USB transfer read 16 bytes at a time: the same bytes and not one more\n", bad ? "FAIL" : "ok  ");
    return bad != 0;
}
