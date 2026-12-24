// Host test of bt_start.hpp: the driver's phone back on the car's Bluetooth at the start.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//   g++ -Wall -Wextra -Isrc/android_auto/knob src/android_auto/knob/test_bt_start_host.cpp -o /tmp/tbs && /tmp/tbs
#include "bt_start.hpp"
#include <stdio.h>

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

int main() {
    check("the start's wait: the minute, as before (owner 2026-12-24)", btstart::kHoldMs == 60000);
    check("stepIsReady: matches ready with newline", btstart::stepIsReady("ready\n") && btstart::stepIsReady("ready"));
    check("stepIsReady: rejects waiting stages", !btstart::stepIsReady("Waiting for the iPhone on the cable\n"));
    check("stepIsReady: rejects empty or null", !btstart::stepIsReady("") && !btstart::stepIsReady(0));
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
