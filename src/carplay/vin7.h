/* vin7.h: the last 7 characters of the car's VIN, for the car's name in CarPlay, "BMW " and the last 5 of them.
 * The HMI plugin gets the VIN from iDrive's car data (CDS vehicle.VIN) and leaves only these 7 in VIN7_FILE; nbt_carplay
 * keeps them in VIN7_KEPT (vin7_keep), so from the second start on the name is known at once (the file name is the one the
 * removed Wi-Fi program used, so a car keeps what it had). Host test: test_car_id_host.c.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 */
#ifndef NBT_VIN7_H
#define NBT_VIN7_H

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define VIN7_FILE "/fs/ram3/nbt-aa-vin7"                                  /* the plugin, RAM */
#define VIN7_KEPT "/var/opt/hmi/data/rw/BimmerConnectLiteRT/wifi.vin7"       /* nbt_carplay, written only when it changes */

/* text: a CDS value ({"VIN":"WBA..."}), a whole VIN or its last 7 characters. The last run of exactly 17 or 7 letters and
 * digits with at least 4 digits in its last 7 (a BMW serial number; never a key's name): 1 and out, capitals; else 0 */
static inline int vin7_from(const char* text, char out[8])
{
    int found = 0;
    while (*text) {
        size_t n = 0, i;
        unsigned digits = 0;
        while ((text[n] >= '0' && text[n] <= '9') || (text[n] >= 'A' && text[n] <= 'Z') || (text[n] >= 'a' && text[n] <= 'z'))
            ++n;
        if (n == 17 || n == 7) {
            const char* p = text + n - 7;
            for (i = 0; i < 7; ++i)
                digits += p[i] >= '0' && p[i] <= '9';
            if (digits >= 4) {
                for (i = 0; i < 7; ++i)
                    out[i] = (char)(p[i] >= 'a' && p[i] <= 'z' ? p[i] - 32 : p[i]);
                out[7] = 0;
                found = 1;
            }
        }
        text += n ? n : 1;
    }
    return found;
}

/* what the car is called in CarPlay, the same as its Bluetooth: "BMW " and the VIN's last 5 (user 2026-12-17);
 * vin7 empty or 0: "BMW NBT" */
static inline void car_name(const char* vin7, char* out, size_t size)
{
    snprintf(out, size, "BMW %s", vin7 && strlen(vin7) == 7 ? vin7 + 2 : "NBT");
}

/* the 7 characters in one of the two files: 1, 0 */
static inline int vin7_read(const char* path, char out[8])
{
    char b[64];
    size_t n;
    FILE* f = fopen(path, "r");
    if (!f)
        return 0;
    n = fread(b, 1, sizeof(b) - 1, f);
    fclose(f);
    b[n] = 0;
    return vin7_from(b, out);
}

/* VIN7_KEPT, written only when it differs (a flash write): 1 = written */
static inline int vin7_keep(const char vin7[8])
{
    char kept[8] = "";
    FILE* f;
    if (strlen(vin7) != 7 || (vin7_read(VIN7_KEPT, kept) && !strcmp(kept, vin7)))
        return 0;
    f = fopen(VIN7_KEPT ".tmp", "w");
    if (!f)
        return 0;
    if (fprintf(f, "%s\n", vin7) != 8) {
        fclose(f);
        remove(VIN7_KEPT ".tmp");
        return 0;
    }
    if (fclose(f) || chmod(VIN7_KEPT ".tmp", 0600) || rename(VIN7_KEPT ".tmp", VIN7_KEPT)) {
        remove(VIN7_KEPT ".tmp");
        return 0;
    }
    return 1;
}

#endif
