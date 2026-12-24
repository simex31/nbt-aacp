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
#define GEAR_FILE "/fs/ram3/nbt-aa-gear"
#define PDC_FILE "/fs/ram3/nbt-aa-pdc"
#define GEAR_REVERSE 2
#define PDC_ON 1
/* cp_screen -> nbt_decoder's FIFO, at each of the iPhone's empty screen messages (one a second; a still screen sends no
 * frames, car 2026-11-23): the phone is there, its last picture stands (nbt_decoder keeps its window for it, the stale
 * rule counts from it as from a picture). A filler NAL unit (type 12) with nothing after its header: an encoder's fillers
 * carry their 0xff bytes, and FFmpeg skips fillers in any case (owner 2026-12-19: on a still screen the picture blinked
 * off whenever the key frame asked for to keep it took over 5 s, 6 times in 7 minutes) */
#define CP_ALIVE "\0\0\0\1\x0c"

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
