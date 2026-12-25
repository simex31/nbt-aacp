/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu. GNU GPL version 3 with the additional permission in NOTICE.md (GPLv3 parts). */
/* nbt_decoder_shared.h: CarPlay's keep-alive in nbt_decoder's FIFO (CP_ALIVE, written by cp_screen.c), and the car's
 * gear and parking assistant files (the camera), which only nbt_decoder.c reads. Until 2026-12-24 this was part of
 * nbt_sn_readback.h, with the speed sign reader that the wired-only branch no longer has. */
#ifndef NBT_DECODER_SHARED_H
#define NBT_DECODER_SHARED_H

#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

/* written by the HMI plugin: gear (2 = reverse) and parking assistant (1 = on screen) */
#define GEAR_FILE "/fs/ram3/bcl-gear"
#define PDC_FILE "/fs/ram3/bcl-pdc"
#define GEAR_REVERSE 2
#define PDC_ON 1
#define PDC_SIDE 100   /* ours, not the car's: iDrive opens its front side cameras (nbt_decoder: side_camera) */
#include "nbt_picture_stale.h"   /* CP_ALIVE (there since valinet 1c2f013: Android Auto writes it too) */

/* first number in the file ('{"gear":2}'), -1 if none */
static inline int car_value(const char* path)
{
    char text[64];
    const int fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;
    const ssize_t n = read(fd, text, sizeof(text) - 1);
    close(fd);
    text[n > 0 ? n : 0] = 0;
    const char* d = text;
    while (*d && (*d < '0' || *d > '9'))
        ++d;
    return *d ? atoi(d) : -1;
}

#endif
