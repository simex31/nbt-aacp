// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//
// bt_start.hpp - when the driver's phone gets its Bluetooth back at the car's start. A drive that ended during CarPlay
// (Maintain Bluetooth off) leaves the phone's selection at 00 in the car, nothing ticked, so iDrive does not connect it
// by itself at the next start; nbt_knob sets it again and connects the phone. That waits 1 min, for CarPlay to come
// first (car 2026-12-04, with the bridge board: the iPhone refused CarPlay's iAP2 while the car's Bluetooth had it).
// The wired-only branch keeps that minute as it was (owner 2026-12-24); the wait for wireless CarPlay on the car's
// own Bluetooth (nbt-cp-bt-wait) is gone with the wireless modes.
// Pure, host-tested (test_bt_start_host.cpp).
#pragma once

namespace btstart {

const long long kHoldMs = 60000;      // CarPlay first (Maintain Bluetooth off)

// /fs/ram3/nbt-aa-step says "ready" once the first picture has arrived (both CarPlay and Android Auto)
inline bool stepIsReady(const char* line) {
    return line && line[0] == 'r' && line[1] == 'e' && line[2] == 'a' && line[3] == 'd' && line[4] == 'y' &&
           (line[5] == '\0' || line[5] == '\n' || line[5] == '\r');
}

}   // namespace btstart
