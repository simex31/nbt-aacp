/* nbt_carplay: the audio format bits of CarPlay's SETUP.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * Format bits (APAudioFormatIndex): LPCM 2-11 (8-44.1 kHz mono / stereo), 14 / 15 (48 kHz), AAC-LC 22 (44.1 kHz
 * stereo) / 23 (48 kHz stereo), Opus 28 / 29 / 30 (16 / 24 / 48 kHz mono); AAC-ELD (24-27, 31, 32, 43) not taken.
 * A wired iPhone sends LPCM: the AAC-LC and Opus it used over Wi-Fi are named here (for the log) but not taken by
 * cp_audio.c / cp_mic.c on this wired-only branch, which has no FAAD2 and no libopus (CHANGELOG-wired.md).
 */
#include <stdlib.h>
#include <string.h>
#include "cp.h"

int audio_format(unsigned long long format, int* codec, int* rate, int* channels)
{
    static const int rates[5] = {8000, 16000, 24000, 32000, 44100};
    int bit;
    for (bit = 0; bit < 64; ++bit)
        if (format >> bit & 1)
            break;
    *codec = CODEC_NONE;
    *rate = *channels = 0;
    if (bit >= 2 && bit <= 11) {
        *codec = CODEC_LPCM;
        *channels = bit % 2 ? 2 : 1;
        *rate = rates[(bit - 2) / 2];
    } else if (bit == 14 || bit == 15) {
        *codec = CODEC_LPCM;
        *channels = bit == 15 ? 2 : 1;
        *rate = 48000;
    } else if (bit == 22 || bit == 23) {
        *codec = CODEC_AAC_LC;
        *channels = 2;
        *rate = bit == 22 ? 44100 : 48000;
    } else if (bit >= 28 && bit <= 30) {
        *codec = CODEC_OPUS;
        *channels = 1;
        *rate = bit == 28 ? 16000 : bit == 29 ? 24000 : 48000;
    }
    return *codec == CODEC_NONE ? -1 : 0;
}

const char* codec_name(int codec)
{
    return codec == CODEC_LPCM ? "LPCM" : codec == CODEC_AAC_LC ? "AAC-LC" : codec == CODEC_OPUS ? "Opus" : "?";
}
