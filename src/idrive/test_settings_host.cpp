// Host test of settings.hpp against BimmerConnectLite.xml: every checkbox of the list is in the menu with its action and
// model, every checkbox of the menu has its entry, and a flag's file goes and comes. Until 2026-12-24 the web server's
// test (src/remote/test_remote_host.cpp) covered settings.hpp; the wired-only branch has no web server.
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
//   g++ -Wall -Wextra -Isrc/idrive src/idrive/test_settings_host.cpp -o /tmp/tset && /tmp/tset src/idrive/BimmerConnectLite.xml
#include "settings.hpp"
#include <stdio.h>
#include <stdlib.h>
#include <string>

using namespace settings;

static int g_fail = 0, g_n = 0;
static void check(const char* what, bool ok) { ++g_n; if (!ok) { ++g_fail; printf("FAIL %s\n", what); } }

static std::string attr(const std::string& tag, const char* name) {
    const std::string key = std::string(" ") + name + "=\"";
    const size_t i = tag.find(key);
    if (i == std::string::npos) return "";
    const size_t j = tag.find('"', i + key.size());
    return tag.substr(i + key.size(), j - i - key.size());
}

int main(int argc, char** argv) {
    const char* xmlPath = argc > 1 ? argv[1] : "src/idrive/BimmerConnectLite.xml";
    FILE* f = fopen(xmlPath, "rb");
    if (!f) { printf("FAIL no %s\n", xmlPath); return 1; }
    std::string xml;
    char b[4096];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) xml.append(b, n);
    fclose(f);
    check("one file name for every flag", sizeof(kFlagFile) / sizeof(kFlagFile[0]) == (size_t)kFlags);
    for (int i = 0; i < kBoxCount; ++i) {
        char a[64], m[64], c[96];
        snprintf(a, sizeof(a), "<raAction id=\"%u\"/>", kBoxes[i].action);
        snprintf(m, sizeof(m), "<raBoolModel id=\"%u\"/>", kBoxes[i].model);
        snprintf(c, sizeof(c), "action=\"%u\" model=\"%u\"", kBoxes[i].action, kBoxes[i].model);
        char what[96];
        snprintf(what, sizeof(what), "box %u / %u is in the menu", kBoxes[i].action, kBoxes[i].model);
        check(what, xml.find(a) != std::string::npos && xml.find(m) != std::string::npos && xml.find(c) != std::string::npos);
    }
    for (size_t at = xml.find("<checkbox "); at != std::string::npos; at = xml.find("<checkbox ", at + 1)) {
        const std::string tag = xml.substr(at, xml.find('>', at) - at);
        const unsigned action = (unsigned)atoi(attr(tag, "action").c_str());
        bool known = action == 703;   // "Listen to ...": not a flag, the plugin asks nbt_knob (aa_entry_plugin.cpp)
        for (int i = 0; i < kBoxCount; ++i) known = known || kBoxes[i].action == action;
        std::string what = "the menu's checkbox \"" + attr(tag, "text") + "\" has its entry";
        check(what.c_str(), known);
    }
    check("no web server or SSH box on wired-only", xml.find("port 8000") == std::string::npos);
    char dir[] = "/tmp/tsetXXXXXX";
    if (!mkdtemp(dir)) { printf("FAIL no temporary folder\n"); return 1; }
    g_top = dir;
    std::string pkg = std::string(dir) + kPkgDir;
    std::string mk = "mkdir -p '" + pkg + "'";
    if (system(mk.c_str()) != 0) { printf("FAIL mkdir\n"); return 1; }
    flagWrite(kFlagSessionLogs, true);
    check("a flag's file is written", flagSet(kFlagSessionLogs) && access((pkg + "session-logs").c_str(), F_OK) == 0);
    flagWrite(kFlagSessionLogs, false);
    check("... and removed", !flagSet(kFlagSessionLogs) && access((pkg + "session-logs").c_str(), F_OK) != 0);
    std::string rm = "rm -rf '" + std::string(dir) + "'";
    if (system(rm.c_str()) != 0) {}
    printf("%d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
