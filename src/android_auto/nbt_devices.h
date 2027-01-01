/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * nbt_devices.h - the devices of Settings > Connections (owner 2026-12-21): which USB devices CarPlay / Android Auto
 * may use (this build is wired only). For native_service, nbt_carplay, the Android Auto capture and
 * nbt_knob: plain C that is also C++, static inline, no state. Host test: test_nbt_devices_host.c.
 *
 * In the package (NBT_DEV_DIR):
 *   usb/<id>        a USB device seen once. Line 1: its name (UTF-8, may be empty); line 2: "iphone", "android" or
 *                   empty. Written by native_service only (tmp file + rename).
 *   usb/<id>.on     ticked in the menu: CarPlay / Android Auto over USB with it. Without it the device is the car's.
 *   bt/<addr>.on    an older install's wireless tick; nothing reads or writes it in this build, and "Reset" removes
 *                   the folder.
 * The ticks are the menu's (plugin); nothing here writes them. */
#ifndef NBT_DEVICES_H
#define NBT_DEVICES_H

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define NBT_DEV_DIR "/var/opt/hmi/data/rw/BimmerConnectLiteRT"
#define NBT_USB_DIR NBT_DEV_DIR "/usb"
#define NBT_USB_ID_MAX 64
#define NBT_NAME_MAX 64

/* a USB device's <id>: its serial string, every character outside [A-Za-z0-9._-] as '_', 64 at most; without a serial
 * ("", "N/A") "v<vid>p<pid>". An id never ends in ".on" or ".tmp" (that dot becomes '_'): those are the tick and
 * the file being written. out: NBT_USB_ID_MAX + 1 bytes */
static inline void nbt_usb_id(const char* serial, unsigned vid, unsigned pid, char* out)
{
    size_t n = 0, len;
    if (!serial)
        serial = "";
    while (*serial == ' ' || *serial == '\t')
        ++serial;
    len = strlen(serial);
    while (len && (serial[len - 1] == ' ' || serial[len - 1] == '\t' || serial[len - 1] == '\r' || serial[len - 1] == '\n'))
        --len;
    if (len == 3 && (serial[0] == 'N' || serial[0] == 'n') && serial[1] == '/' && (serial[2] == 'A' || serial[2] == 'a'))
        len = 0;
    for (; n < len && n < NBT_USB_ID_MAX; ++n) {
        const unsigned char c = (unsigned char)serial[n];
        out[n] = (isalnum(c) && c < 0x80) || c == '.' || c == '_' || c == '-' ? (char)c : '_';
    }
    out[n] = 0;
    if (!n) {
        snprintf(out, NBT_USB_ID_MAX + 1, "v%04xp%04x", vid & 0xffffu, pid & 0xffffu);
        return;
    }
    if (n >= 3 && !strcmp(out + n - 3, ".on"))
        out[n - 3] = '_';
    if (n >= 4 && !strcmp(out + n - 4, ".tmp"))
        out[n - 4] = '_';
}

/* a name for the menu: no control characters, no spaces at its ends, NBT_NAME_MAX bytes at most, cut between
 * characters (UTF-8) */
static inline void nbt_name_clean(char* s)
{
    size_t n = 0, i;
    for (i = 0; s[i]; ++i) {
        const unsigned char c = (unsigned char)s[i];
        if (c >= 0x20 && c != 0x7f && !(c == ' ' && !n))
            s[n++] = (char)c;
    }
    s[n] = 0;
    if (n > NBT_NAME_MAX)
        for (n = NBT_NAME_MAX; n && ((unsigned char)s[n] & 0xc0) == 0x80;)
            --n;
    while (n && s[n - 1] == ' ')
        --n;
    s[n] = 0;
}

static inline int nbt_usb_on(const char* dir, const char* id)
{
    char p[256];
    snprintf(p, sizeof(p), "%s/%s.on", dir, id);
    return access(p, F_OK) == 0;
}

/* usb/<id>: 0 and its name (NBT_NAME_MAX + 1 bytes) and kind (16 bytes), -1 = not learned yet */
static inline int nbt_usb_read(const char* dir, const char* id, char* name, char* kind)
{
    char p[256], line[2][NBT_NAME_MAX + 32];
    FILE* f;
    int i;
    snprintf(p, sizeof(p), "%s/%s", dir, id);
    f = fopen(p, "r");
    name[0] = kind[0] = 0;
    if (!f)
        return -1;
    for (i = 0; i < 2; ++i) {
        if (!fgets(line[i], (int)sizeof(line[i]), f))
            line[i][0] = 0;
        line[i][strcspn(line[i], "\r\n")] = 0;
    }
    fclose(f);
    nbt_name_clean(line[0]);
    snprintf(name, NBT_NAME_MAX + 1, "%s", line[0]);
    snprintf(kind, 16, "%s", !strcmp(line[1], "iphone") || !strcmp(line[1], "android") ? line[1] : "");
    return 0;
}

/* usb/<id> with this name and kind: 1 = written (tmp + rename), 0 = it said so already, -1 = could not */
static inline int nbt_usb_write(const char* dir, const char* id, const char* name, const char* kind)
{
    char p[256], t[256], clean[NBT_NAME_MAX * 2], old_name[NBT_NAME_MAX + 1], old_kind[16];
    FILE* f;
    int ok;
    snprintf(clean, sizeof(clean), "%s", name ? name : "");
    nbt_name_clean(clean);
    if (!kind || (strcmp(kind, "iphone") && strcmp(kind, "android")))
        kind = "";
    if (!nbt_usb_read(dir, id, old_name, old_kind) && !strcmp(old_name, clean) && !strcmp(old_kind, kind))
        return 0;
    mkdir(dir, 0755);
    snprintf(p, sizeof(p), "%s/%s", dir, id);
    snprintf(t, sizeof(t), "%s/%s.tmp", dir, id);
    f = fopen(t, "w");
    if (!f)
        return -1;
    ok = fprintf(f, "%s\n%s\n", clean, kind) > 0;
    ok = fclose(f) == 0 && ok;
    if (!ok || rename(t, p) != 0) {
        unlink(t);
        return -1;
    }
    return 1;
}

/* Until 2026-12-30 no serial number was found, and all phones of one vendor and product shared an entry: it goes to the
 * first one plugged in since, with its name and tick */
static inline void nbt_usb_adopt(const char* dir, unsigned vid, unsigned pid, const char* id)
{
    char shared[NBT_USB_ID_MAX + 1], from[256], to[256];
    nbt_usb_id("", vid, pid, shared);
    snprintf(to, sizeof(to), "%s/%s", dir, id);
    snprintf(from, sizeof(from), "%s/%s", dir, shared);
    rename(from, to);
    snprintf(from, sizeof(from), "%s/%s.on", dir, shared);
    snprintf(to, sizeof(to), "%s/%s.on", dir, id);
    rename(from, to);
}

/* the text between <tag> and </tag> of the car's info.xml for an iPod / iPhone (/fs/ipod0/.FS_info./info.xml, car
 * 2026-12-21: <name>, and <serno> = the USB serial string), the usual entities decoded: 0, -1 = not there */
static inline int nbt_xml_text(const char* xml, const char* tag, char* out, size_t size)
{
    char open_[32], close_[32];
    const char *a, *b;
    size_t n = 0;
    snprintf(open_, sizeof(open_), "<%s>", tag);
    snprintf(close_, sizeof(close_), "</%s>", tag);
    a = strstr(xml, open_);
    b = a ? strstr(a, close_) : 0;
    out[0] = 0;
    if (!b || !size)
        return -1;
    for (a += strlen(open_); a < b && n + 1 < size; ++a) {
        static const char* const ent[5] = {"&amp;", "&lt;", "&gt;", "&apos;", "&quot;"};
        static const char chr[5] = {'&', '<', '>', '\'', '"'};
        int k, hit = 0;
        for (k = 0; k < 5 && !hit; ++k) {
            const size_t l = strlen(ent[k]);
            if ((size_t)(b - a) >= l && !strncmp(a, ent[k], l)) {
                out[n++] = chr[k];
                a += l - 1;
                hit = 1;
            }
        }
        if (!hit)
            out[n++] = *a;
    }
    out[n] = 0;
    return 0;
}

#endif
