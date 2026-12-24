/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * Host test of nbt_devices.h (the USB ids, the per-device files):
 *   gcc -std=gnu99 -Wall -Wextra src/android_auto/test_nbt_devices_host.c -o /tmp/test_nbt_devices && /tmp/test_nbt_devices
 * (exit 0 = every check passed; it writes into /tmp/nbt-tests/devices) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "nbt_devices.h"

static int g_checks, g_failed;
static void check(const char* what, int ok)
{
    ++g_checks;
    if (!ok) {
        ++g_failed;
        printf("FAIL %s\n", what);
    }
}

static void touch(const char* path)
{
    FILE* f = fopen(path, "w");
    if (f)
        fclose(f);
}

int main(void)
{
    char id[NBT_USB_ID_MAX + 1], name[NBT_NAME_MAX + 1], kind[16], a[13], text[512], long_name[200];
    const char* dir = "/tmp/nbt-tests/devices";
    const char* bt = "/tmp/nbt-tests/devices/bt";
    size_t n;

    mkdir("/tmp/nbt-tests", 0755);
    if (system("rm -rf /tmp/nbt-tests/devices") != 0)
        return 2;

    nbt_usb_id("0123456789ABCDEF01234567", 0x05ac, 0x12a8, id);
    check("id: a serial as it is", !strcmp(id, "0123456789ABCDEF01234567"));
    nbt_usb_id("  ab/cd ef:g\n", 1, 2, id);
    check("id: other characters as _", !strcmp(id, "ab_cd_ef_g"));
    nbt_usb_id("N/A", 0x18d1, 0x4ee1, id);
    check("id: no serial: vendor and product", !strcmp(id, "v18d1p4ee1"));
    nbt_usb_id("", 0x18d1, 0x2d00, id);
    check("id: empty serial: vendor and product", !strcmp(id, "v18d1p2d00"));
    memset(long_name, 'x', 100);
    long_name[100] = 0;
    nbt_usb_id(long_name, 1, 2, id);
    check("id: 64 characters at most", strlen(id) == 64);
    nbt_usb_id("phone.on", 1, 2, id);
    check("id: never ends in .on", !strcmp(id, "phone_on"));
    nbt_usb_id("phone.tmp", 1, 2, id);
    check("id: never ends in .tmp", !strcmp(id, "phone_tmp"));

    check("usb: not learned yet", nbt_usb_read(dir, "abc", name, kind) < 0 && !nbt_usb_on(dir, "abc"));
    check("usb: learned", nbt_usb_write(dir, "abc", " Phone A\t", "iphone") == 1 && !nbt_usb_read(dir, "abc", name, kind) &&
                              !strcmp(name, "Phone A") && !strcmp(kind, "iphone"));
    check("usb: the same again writes nothing", nbt_usb_write(dir, "abc", "Phone A", "iphone") == 0);
    check("usb: a new name", nbt_usb_write(dir, "abc", "Phone B", "iphone") == 1 && !nbt_usb_read(dir, "abc", name, kind) &&
                                 !strcmp(name, "Phone B"));
    check("usb: an unknown kind is none", nbt_usb_write(dir, "def", "", "tablet") == 1 &&
                                              !nbt_usb_read(dir, "def", name, kind) && !name[0] && !kind[0]);
    check("usb: no tmp file left", access("/tmp/nbt-tests/devices/abc.tmp", F_OK) != 0);
    touch("/tmp/nbt-tests/devices/abc.on");
    check("usb: ticked", nbt_usb_on(dir, "abc") && !nbt_usb_on(dir, "def"));

    memset(long_name, 0, sizeof(long_name));
    for (n = 0; n < 40; ++n)
        memcpy(long_name + 2 * n, "\xc3\xa9", 2);   /* 40 two-byte characters: 80 bytes */
    nbt_name_clean(long_name);
    check("name: cut between characters", strlen(long_name) == 64 && (unsigned char)long_name[63] == 0xa9);
    memset(long_name, 0, sizeof(long_name));
    long_name[0] = 'a';
    for (n = 0; n < 40; ++n)
        memcpy(long_name + 1 + 2 * n, "\xc3\xa9", 2);
    nbt_name_clean(long_name);
    check("name: never half a character", strlen(long_name) == 63);

    check("bt: with colons", !nbt_bt_hex("02:11:22:AA:bb:0C", a) && !strcmp(a, "021122aabb0c"));
    check("bt: plain", !nbt_bt_hex("021122AABB0C\n", a) && !strcmp(a, "021122aabb0c"));
    check("bt: not an address", nbt_bt_hex("02:11:22:AA:bb", a) < 0 && nbt_bt_hex("02:11:22:AA:bb:0C:0D", a) < 0 &&
                                    nbt_bt_hex("no address at all", a) < 0);
    check("bt: nothing ticked (no folder)", !nbt_bt_any(bt) && !nbt_bt_on(bt, "021122aabb0c"));
    mkdir(bt, 0755);
    touch("/tmp/nbt-tests/devices/bt/readme.on");
    check("bt: another file is no tick", !nbt_bt_any(bt));
    touch("/tmp/nbt-tests/devices/bt/021122aabb0c.on");
    check("bt: ticked", nbt_bt_any(bt) && nbt_bt_on(bt, "021122aabb0c") && !nbt_bt_on(bt, "021122aabb0d"));

    check("xml: name and serial", !nbt_xml_text("<info><media><name>Tom &amp; Co&apos;s</name></media><usb><serno>00AB</serno>"
                                                "</usb></info>", "name", text, sizeof(text)) && !strcmp(text, "Tom & Co's") &&
                                      !nbt_xml_text("<a><serno>00AB</serno></a>", "serno", text, sizeof(text)) &&
                                      !strcmp(text, "00AB"));
    check("xml: not there", nbt_xml_text("<a><name>x</a>", "name", text, sizeof(text)) < 0 &&
                                nbt_xml_text("", "serno", text, sizeof(text)) < 0);

    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
