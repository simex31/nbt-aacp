/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * Host test of native_service's log limits (log_limit), through spawn and report as the service uses them:
 *   gcc -std=gnu99 -O1 -w src/android_auto/test_ram_logs_host.c -o /tmp/test_ram_logs && /tmp/test_ram_logs
 * (exit 0 = every check passed; it writes into /tmp/nbt-tests/ram_logs) */
#include <sys/statvfs.h>
#include <utime.h>
static int g_free = 0;   /* per cent of the RAM disk */
static int test_statvfs(struct statvfs* v)
{
    v->f_blocks = 100;
    v->f_bavail = g_free;
    return 0;
}
#define statvfs(path, v) test_statvfs(v)
#define main native_service_main
#include "nbt_native_service.c"
#undef main

static int g_failed;
static void check(int ok, const char* what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    g_failed += !ok;
}

static long kb(const char* name)
{
    struct stat st;
    return stat(name, &st) ? -1 : (long)st.st_size / 1024;
}

static void add(const char* name, int size_kb)
{
    FILE* f = fopen(name, "a");
    while (size_kb--)
        fprintf(f, "%-1023d\n", size_kb);
    fclose(f);
}

static int has(const char* name, const char* text)
{
    char cmd[200];
    snprintf(cmd, sizeof(cmd), "grep -q '%s' %s", text, name);
    return !system(cmd);
}

int main(void)
{
    char* writer[] = {"/bin/sh", "-c", "echo first; seq 1 2000000; touch one; while ! test -e go; do sleep 0.02; done; echo last", 0};
    char* session[] = {"/bin/sh", "-c", "seq 1 100000", 0};
    char* quiet[] = {"/bin/true", 0};
    char name[60];
    int i, n, left, most = 0;
    Child c;
    setvbuf(stdout, 0, _IOLBF, 0);
    if (system("rm -rf /tmp/nbt-tests/ram_logs && mkdir -p /tmp/nbt-tests/ram_logs/run /tmp/nbt-tests/ram_logs/kept") ||
        chdir("/tmp/nbt-tests/ram_logs/run"))
        return 2;
    g_log_ram_cap = 1L << 40;   /* the overall limit's checks first, without the 256 KB a log (checked at the end) */

    /* five hours as on the car, and files that are not our logs */
    add("carplay-1.log", 1900);
    add("nbt_decoder-1.log", 1000);
    add("knob.log", 900);
    add("../bcl-plugin.log", 300);
    add("nbt_carplay", 9000);
    add("../hmi.log", 9000);
    report("running", 1);
    check(kb("carplay-1.log") == 1900 && kb("nbt_decoder-1.log") == 1000 && kb("knob.log") == 900, "a long normal drive: no log is touched");

    /* a program repeats an error, 14 MB, and goes on */
    c = spawn(writer, 0, "wifi.log");
    while (access("one", F_OK))
        usleep(10000);
    i = kb("wifi.log");
    g_free = 50;
    report("running", 1);
    check(kb("wifi.log") == i, "nothing is cut while half of the RAM disk is free");
    g_free = 49;
    report("running", 1);
    check(i > 14000 && kb("wifi.log") == 1536 + 16, "its log keeps its first 16 KB and its newest 1.5 MB");
    close(open("go", O_CREAT | O_WRONLY, 0600));
    waitpid(c.pid, 0, 0);
    check(has("wifi.log", "^=== wifi.log ") && has("wifi.log", "^first$") && has("wifi.log", "KB cut out here$") &&
          has("wifi.log", "^2000000$") && has("wifi.log", "^last$") && kb("wifi.log") == 1536 + 16, "the program goes on at the new end");
    check(kb("carplay-1.log") == 1900 && kb("knob.log") == 900, "the other logs are whole");

    add("../nbt-cluster.log", 26000);
    report("running", 1);
    check(kb("../nbt-cluster.log") == 512 + 16 && kb("../bcl-plugin.log") == 300, "the same outside our folder, a full RAM disk");
    check(kb("nbt_carplay") == 9000 && kb("../hmi.log") == 9000, "programs and iDrive's files stay as they are");
    add("../bcl-plugin.log", 26000);
    report("running", 1);
    check(kb("../bcl-plugin.log") == 512 + 16, "the plugin's log (bcl-, not nbt-, since the rename) is cut too");

    /* a phone that connects over and over: 200 sessions of 6 s and 575 KB, 112 MB */
    for (i = 2; i <= 200; ++i) {
        snprintf(name, sizeof(name), "carplay-%u.log", i % LOG_SESSIONS);
        c = spawn(session, 0, name);
        waitpid(c.pid, 0, 0);
        for (n = 0; n < 3; ++n)
            report("running", i);
        for (left = n = 0; n < LOG_SESSIONS; ++n) {
            snprintf(name, sizeof(name), "carplay-%d.log", n);
            left += kb(name);
        }
        most = left > most ? left : most;
    }
    check(most > 1024 && most < 3 * 1024 && has("carplay-0.log", "^100000$"), "200 sessions stay under the limit (3 of 575 KB)");
    for (left = n = 0; n < LOG_SESSIONS; ++n) {
        snprintf(name, sizeof(name), "carplay-%d.log", n);
        left += access(name, F_OK) == 0;
    }
    check(left == LOG_RAM_KEEP && access("carplay-0.log", F_OK) == 0, "only the newest 3 sessions' logs stay, the last among them");
    {   /* the oldest goes: the other kinds are left alone, and a log that is not a session's too */
        struct utimbuf old = {1000, 1000}, older = {2000, 2000};
        add("capture-1.log", 10);
        add("capture-2.log", 10);
        add("capture-3.log", 10);
        add("capture-4.log", 10);
        add("capture-x.log", 10);
        utime("capture-2.log", &old);
        utime("capture-1.log", &older);
        c = spawn(session, 0, "capture-5.log");
        waitpid(c.pid, 0, 0);
        check(access("capture-2.log", F_OK) != 0 && access("capture-1.log", F_OK) != 0 && access("capture-5.log", F_OK) == 0 &&
                  access("capture-x.log", F_OK) == 0 && left == LOG_RAM_KEEP && access("carplay-0.log", F_OK) == 0,
              "of a kind the oldest go first, other kinds and other names stay");
    }

    g_log_dir = "../kept";
    c = spawn(quiet, 0, "carplay-1.log");
    waitpid(c.pid, 0, 0);
    check(has("../kept/carplay-1.log", ", persistent:"), "persistent logging: a session's log goes there");
    add("../kept/carplay-1.log", 10000);
    report("running", 1);
    i = kb("../kept/carplay-1.log");
    add("../kept/carplay-1.log", 1000);
    report("running", 1);
    check(i == 10000 && kb("../kept/carplay-1.log") == 2560 + 16, "10 MB there");

    /* each RAM log at most 256 KB (simex31's PR 205): its first line, a note and its newest 64 KB from a line start */
    g_log_dir = 0;
    g_log_ram_cap = LOG_RAM_CAP;
    g_free = 100;
    if (system("rm -f *.log ../*.log"))
        return 2;
    {
        FILE* f = fopen("capture-3.log", "w");
        fprintf(f, "=== capture-3.log 2026-12-25 version x: ./oneplus_native\n");
        for (i = 1; i <= 40000; ++i)
            fprintf(f, "line %d of a repeated error\n", i);
        fclose(f);
    }
    add("small.log", 200);
    add("../nbt-cluster.log", 300);
    add("../bcl-plugin.log", 300);
    add("../hmi.log", 300);
    g_log_cap_next = 0;
    report("running", 1);
    check(kb("capture-3.log") >= 63 && kb("capture-3.log") <= 65 && has("capture-3.log", "^=== capture-3.log ") &&
          has("capture-3.log", "log cut: ") && has("capture-3.log", "^line 40000 of a repeated error$") &&
          !has("capture-3.log", "^line 1 of"), "past 256 KB: its first line, the note and its newest 64 KB");
    {   /* the kept part starts at a line's start: the line after the note is a whole one */
        FILE* f = fopen("capture-3.log", "r");
        char a[200], b[200], c2[200];
        check(f && fgets(a, sizeof(a), f) && fgets(b, sizeof(b), f) && fgets(c2, sizeof(c2), f) && !strncmp(c2, "line ", 5),
              "the kept part starts at a whole line");
        if (f)
            fclose(f);
    }
    check(kb("small.log") == 200, "a log under 256 KB is left as it is");
    check(kb("../nbt-cluster.log") <= 65 && kb("../bcl-plugin.log") <= 65 && kb("../hmi.log") == 300,
          "nbt-cluster.log and bcl-plugin.log too, iDrive's files not");
    add("../bcl-boot.log", 300);
    add("../nbt-keygen.log", 300);
    add("switch.log", 300);
    add("query.log", 300);
    g_log_cap_next = 0;
    report("running", 1);
    check(kb("../bcl-boot.log") <= 65 && kb("../nbt-keygen.log") <= 65, "every nbt- and bcl- log in /fs/ram3");
    check(kb("switch.log") == 300 && kb("query.log") == 300, "switch.log and query.log not (read to decide)");
    add("capture-3.log", 300);
    report("running", 1);
    check(kb("capture-3.log") > 300, "looked at again only after 5 s");
    {   /* a writer with O_APPEND goes on at the new end */
        int fd = open("app.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
        for (i = 0; i < 4000; ++i)
            if (write(fd, "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789\n", 101) != 101)
                return 2;
        log_cut("app.log");
        if (write(fd, "after the cut\n", 14) != 14)
            return 2;
        close(fd);
        check(kb("app.log") <= 65 && has("app.log", "^after the cut$"), "an O_APPEND writer goes on at the new end");
    }

    /* "Turn off all logs" (BCL_LOGS=off): every log to /dev/null, but the two this service reads */
    g_log_dir = 0;
    g_logs_off = 1;
    unlink("knob-off.log");
    c = spawn(session, 0, "knob-off.log");
    waitpid(c.pid, 0, 0);
    check(access("knob-off.log", F_OK) != 0, "logs off: a program's log is not written");
    unlink("carplay-7.log");
    c = spawn(session, 0, "carplay-7.log");
    waitpid(c.pid, 0, 0);
    check(access("carplay-7.log", F_OK) != 0, "logs off: a session's log is not written either");
    unlink("switch.log");
    unlink("query.log");
    c = spawn(session, 0, "switch.log");
    waitpid(c.pid, 0, 0);
    i = has("switch.log", "^100000$");
    c = spawn(session, 0, "query.log");
    waitpid(c.pid, 0, 0);
    check(i && has("query.log", "^100000$"), "logs off: switch.log and query.log are still written (they are read)");
    g_logs_off = 0;
    printf(g_failed ? "%d checks failed\n" : "all checks passed\n", g_failed);
    return g_failed != 0;
}
