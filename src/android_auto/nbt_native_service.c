/* native_service: the supervisor of Android Auto on the NBT (installed as BimmerConnectLiteRT/native_service).
 *
 * Started by boot.sh in /fs/ram3/bcl-native (RAM). It owns only its own child processes and RAM files; the stock
 * io-nme media service and the HMI are never signalled.
 *
 * What it does, in a loop for as long as it runs:
 *   1. find exactly one phone on USB that is ticked in Settings > Connections > USB (find_phone, nbt_devices.h)
 *   2. switch it to Android Open Accessory mode   (oneplus_native --switch-aa <bus> <device>)
 *   3. make sure nbt_decoder runs (started once, kept across sessions): it reads annexb.fifo (H.264 from the phone)
 *      and shows the picture through the car's video interface
 *   4. run the Android Auto session                (oneplus_native --capture-video <bus> <device>)
 *   5. when the session ends, start over.
 * nbt_knob (iDrive controller) and accessory_window (keeps the stock USB stack away from the phone) run for the whole
 * service life.
 *
 * Behaviour switches are files in the runtime directory (written by boot.sh / the HMI plugin):
 *   split800    phone canvas 800x480 1:1 at the left edge (iDrive's split screen stays visible on the right)
 *   decoder.mode  nbt_decoder is installed (boot.sh): required; the wired-only branch has no Cinemo picture path
 *               (fifo_http, decode_runner, nbt_hwvideo) to fall back to. decoder.60fps = ask the phone for 60 fps
 *               (boot.sh: unless decoder.30fps)
 *   peer.pin    pin the phone's TLS certificate instead of checking the chain
 *
 * Status for the HMI: status.txt (private) and /fs/ram3/bcl-state (world readable), see report().
 * Exit status: 2 = wrong arguments, not root, runtime directory missing or service already running; otherwise 0.
 */
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <stdarg.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <utime.h>
#include <dirent.h>
#include <strings.h>
#include "nbt_devices.h"

#define RUNTIME_DIR "/fs/ram3/bcl-native"
#define CARPLAY_HOLD RUNTIME_DIR "/carplay.go"   /* nbt_carplay --hold: iDrive is up */
#define HMI_STATE_FILE "/fs/ram3/bcl-state"
#define HMI_STEP_FILE "/fs/ram3/bcl-step"
#define CINEMO_LIBRARY_PATH "/opt/mm/lib/cinemo:/opt/mm/lib:/lib:/usr/lib"
#define SYSTEM_LIBRARY_PATH "/opt/sys/lib:/lib:/usr/lib"
#define DECODER_LIBRARY_PATH "/proc/boot:/lib:/usr/lib:/opt/sys/lib"

static volatile sig_atomic_t stopping;

static void stopped(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

static long long ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* a native.log line with the uptime in front: the clock of nbt_carplay's and the AA capture's logs */
static void logt(const char* format, ...)
{
    const long long t = ms();
    va_list a;
    printf("[native] %lld.%03lld ", t / 1000, t % 1000);
    va_start(a, format);
    vprintf(format, a);
    va_end(a);
}

/* ---- child processes ------------------------------------------------------------------------------------------- */

typedef struct {
    pid_t pid; /* 0 = not running */
    int status;
    int adopted; /* not our child: nbt_decoder kept from the previous service run (keep_decoder) */
} Child;

/* 1 while the child runs; reaps it (pid = 0) once it has ended */
static int alive(Child* c)
{
    int s;
    pid_t r;
    if (!c->pid)
        return 0;
    if (c->adopted) {
        if (kill(c->pid, 0) == 0)
            return 1;
        c->pid = 0;
        c->adopted = 0;
        return 0;
    }
    r = waitpid(c->pid, &s, WNOHANG);
    if (r == c->pid) {
        c->pid = 0;
        c->status = s;
        return 0;
    }
    return r == 0;
}

/* stop a child and its whole process group: SIGTERM, up to 5 s grace, then SIGKILL */
static void end(Child* c)
{
    long long until;
    if (!alive(c))
        return;
    kill(-c->pid, SIGTERM);
    until = ms() + 5000;
    while (alive(c) && ms() < until)
        usleep(20000);
    if (alive(c)) {
        kill(-c->pid, SIGKILL);
        while (!c->adopted && waitpid(c->pid, &c->status, 0) < 0 && errno == EINTR) {
        }
        c->pid = 0;
        c->adopted = 0;
    }
}

/* ---- the programs' logs ------------------------------------------------------------------------------------------
 * Each log starts with one line saying what wrote it (user 2026-12-07: "so we know what we are debugging"): the log's
 * name, the date, the package version and slot (BCL_VERSION / BCL_SLOT, from boot.sh) and the command line.
 * Persistent logging (Advanced > Logging, user 2026-12-07, off by default; boot.sh sets BCL_LOG_DIR to the package's
 * logs folder when it is on): the session programs' logs go there instead of RAM, written as they happen, so they
 * survive a crash or a sudden restart of the head unit (car 2026-12-07: a graphics driver crash, and the session's logs
 * were gone with the RAM). */
static const char* g_log_dir;   /* BCL_LOG_DIR, or 0: every log in RAM (the runtime directory) */
/* "Turn off all logs" (BCL_LOGS=off, boot.sh: logs-off in the package; simex31's valinet PR 205, 2026-12-25): every
 * program's log goes to /dev/null, all but the two this service reads (switch.log and query.log, AOA_PROTOCOL_OK) */
static int g_logs_off;
#define LOG_SESSIONS 20         /* then the names start over (carplay-0.log); in RAM only the newest 3 stay (log_ram_keep) */

/* The logs in dir whose names begin with prefix take more than limit together: the biggest loses its middle. /fs/ram3 is
 * 35 MB, shared with iDrive (simex31, PR 205); a drive writes about 1 MB an hour (car 2026-12). In place, so it works on a
 * full disk; the writer goes on at the new end (O_APPEND). */
static void log_limit(const char* dir, const char* prefix, off_t limit)
{
    char b[16384], path[256], big[256];
    off_t total = 0, size = 0, from, to = sizeof(b);   /* its first 16 KB stay: what wrote it, how it started */
    struct stat st;
    struct dirent* e;
    DIR* d = opendir(dir);
    int fd, n;
    while (d && (e = readdir(d))) {
        if (!strstr(e->d_name, ".log") || strncmp(e->d_name, prefix, strlen(prefix)))
            continue;
        snprintf(path, sizeof(path), "%s/%s", dir, e->d_name);
        if (stat(path, &st))
            continue;
        if (st.st_size >= size) {
            size = st.st_size;
            strcpy(big, path);
        }
        total += st.st_size;
    }
    if (d)
        closedir(d);
    if (total <= limit || (fd = open(big, O_RDWR)) < 0)
        return;
    from = size - (size / 2 < limit / 4 ? size / 2 : limit / 4);
    if (from <= to) {   /* the biggest is under 32 KB: nothing past its first 16 KB to cut (else the copy below would
                           read back what it had just written, without end) */
        close(fd);
        return;
    }
    n = sprintf(b, "\n=== %ld KB cut out here\n", (long)(from - to) / 1024);
    do {
        to += pwrite(fd, b, (size_t)n, to);
        n = (int)pread(fd, b, sizeof(b), from);
        from += n;
    } while (n > 0);
    if (ftruncate(fd, to)) {
    }
    close(fd);
}

/* One RAM log past LOG_RAM_CAP (simex31's valinet PR 205, 2026-12-25): in place, it keeps its first line (what wrote it,
 * "=== ..."), a line saying how much was cut, and its newest LOG_RAM_TAIL from a line's start, so the end of a fault
 * is still there. The writers have it open with O_APPEND (spawn, boot.sh, the plugin), so they go on at the new end; a
 * line written between the read and the rewrite can be lost. Looked at every 5 s (report, log_cap), for our logs
 * (log_ours). The overall limit (log_limit, when the RAM disk is half full) stays as the backstop for the same files:
 * with every log at most 256 KB and 3 sessions of a kind, ours stay well under its 6 + 2 + 2 MB, so it only cuts if a
 * writer outruns the 5 s; each only shortens, so the two never undo each other. The persistent folder is never cut here
 * (log_limit keeps it under 10 MB, logs.prev another 10). */
#define LOG_RAM_CAP (256L * 1024)
#define LOG_RAM_TAIL (64L * 1024)
static long g_log_ram_cap = LOG_RAM_CAP;   /* a variable for the host test */

static void log_cut(const char* path)
{
    static char tail[LOG_RAM_TAIL];
    char head[400], note[120];
    struct stat st;
    ssize_t h = 0, t = 0;
    int fd, m;
    const char* from;
    if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size <= g_log_ram_cap)
        return;
    fd = open(path, O_RDONLY);
    if (fd < 0)
        return;
    h = pread(fd, head, sizeof(head), 0);
    t = pread(fd, tail, sizeof(tail), st.st_size - (off_t)sizeof(tail));
    close(fd);
    if (h > 0) {
        const char* nl = memchr(head, '\n', (size_t)h);
        h = nl && !strncmp(head, "===", 3) ? nl - head + 1 : 0;   /* only a writer's own first line */
    } else
        h = 0;
    if (t < 0)
        t = 0;
    from = memchr(tail, '\n', (size_t)t);   /* from the start of a line */
    from = from ? from + 1 : tail + t;
    m = snprintf(note, sizeof(note), "[native] %lld.%03lld log cut: %ld KB, its first line and newest %ld KB kept\n",
                 ms() / 1000, ms() % 1000, (long)(st.st_size / 1024), LOG_RAM_TAIL / 1024);
    fd = open(path, O_WRONLY | O_TRUNC | O_APPEND);
    if (fd < 0)
        return;
    if ((h > 0 && write(fd, head, (size_t)h) < 0) || write(fd, note, (size_t)m) < 0 ||
        write(fd, from, (size_t)(tail + t - from)) < 0) {
    }
    close(fd);
}

static long long g_log_cap_next;   /* when log_cap looks again */

/* Ours, for the 256 KB a log (2026-12-25): in the runtime directory every log but switch.log and query.log, which this
 * service reads to decide (AOA_PROTOCOL_OK) and which are written anew by each short run; in /fs/ram3 (the runtime
 * directory's parent) those whose names begin nbt- or bcl-, the same as the overall limit's (report), never iDrive's. */
static int log_ours(int parent, const char* name)
{
    if (parent)
        return !strncmp(name, "nbt-", 4) || !strncmp(name, "bcl-", 4);
    return strcmp(name, "switch.log") && strcmp(name, "query.log");
}

static void log_cap(void)
{
    static const char* const dirs[] = {".", ".."};
    char path[300];
    int i;
    if (g_logs_off || ms() < g_log_cap_next)
        return;
    g_log_cap_next = ms() + 5000;
    for (i = 0; i < 2; ++i) {
        DIR* d = opendir(dirs[i]);
        struct dirent* e;
        while (d && (e = readdir(d))) {
            const size_t n = strlen(e->d_name);
            if (n <= 4 || strcmp(e->d_name + n - 4, ".log") || !log_ours(i, e->d_name))
                continue;
            snprintf(path, sizeof(path), "%s/%s", dirs[i], e->d_name);
            log_cut(path);
        }
        if (d)
            closedir(d);
    }
}

/* a session's log: <kind>-<number>.log (carplay-3.log, capture-3.log, nbt_decoder-3.log); its kind's length, or 0 */
static size_t log_session_kind(const char* name)
{
    const char* dash = strchr(name, '-');
    const char* p;
    if (!dash || dash == name)
        return 0;
    for (p = dash + 1; *p >= '0' && *p <= '9'; ++p) {
    }
    return p > dash + 1 && !strcmp(p, ".log") ? (size_t)(dash + 1 - name) : 0;
}

/* Before a session log is opened in RAM (simex31's valinet PR 205, 2026-12-25): of its kind only the newest
 * LOG_RAM_KEEP stay, the one about to be opened among them (until then up to LOG_SESSIONS of a kind stayed until the
 * service ended: a phone that failed over and over left one every few seconds). The persistent folder keeps its own. */
#define LOG_RAM_KEEP 3
static void log_ram_keep(const char* log)
{
    const size_t k = log_session_kind(log);
    for (;;) {
        DIR* d;
        struct dirent* e;
        struct stat st;
        char oldest[256] = "";
        time_t when = 0;
        int count = 0;
        if (!k || !(d = opendir(".")))
            return;
        while ((e = readdir(d))) {
            if (log_session_kind(e->d_name) != k || strncmp(e->d_name, log, k) || !strcmp(e->d_name, log) ||
                stat(e->d_name, &st) || !S_ISREG(st.st_mode))
                continue;
            ++count;
            if (!oldest[0] || st.st_mtime < when) {
                snprintf(oldest, sizeof(oldest), "%s", e->d_name);
                when = st.st_mtime;
            }
        }
        closedir(d);
        if (count < LOG_RAM_KEEP || !oldest[0] || unlink(oldest))
            return;
        printf("[native] RAM logs: %s removed (the newest %d of its kind stay)\n", oldest, LOG_RAM_KEEP);
    }
}

/* where log goes (RAM, or the persistent folder for a session log) and the line it starts with */
static const char* log_place(char* const args[], const char* log, char* path, size_t size, char* head, size_t hsize)
{
    const int kept = g_log_dir && strchr(log, '-');   /* a session's: carplay-1.log */
    const char* version = getenv("BCL_VERSION");
    const char* slot = getenv("BCL_SLOT");
    time_t now = time(0);
    char date[32] = "";
    size_t n;
    int i;
    if (!kept)
        log_ram_keep(log);
    snprintf(path, size, "%s%s%s", kept ? g_log_dir : "", kept ? "/" : "", log);
    strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", gmtime(&now));
    n = (size_t)snprintf(head, hsize, "=== %s %s UTC, version %s (%s)%s:", log, date, version ? version : "unknown",
                         slot ? slot : "no slot", kept ? ", persistent" : "");
    for (i = 0; args[i] && n < hsize; ++i)
        n += (size_t)snprintf(head + n, hsize - n, " %s", args[i]);
    if (n < hsize)
        snprintf(head + n, hsize - n, "\n");
    else
        head[hsize - 2] = '\n';
    return path;
}

/* start args[0] in its own process group, stdin from input (or /dev/null), stdout+stderr to log (or /dev/null);
 * the log begins with log_place's line */
static Child spawn(char* const args[], const char* input, const char* log)
{
    Child c = {0, 0, 0};
    char path[200], head[400];
    if (log && g_logs_off && strcmp(log, "switch.log") && strcmp(log, "query.log"))
        log = 0;
    if (log)
        log = log_place(args, log, path, sizeof(path), head, sizeof(head));
    c.pid = fork();
    if (!c.pid) {
        int fd;
        if (setpgid(0, 0))
            _exit(125);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        fd = open(input ? input : "/dev/null", O_RDONLY);
        if (fd < 0)
            _exit(126);
        dup2(fd, 0);
        if (fd > 2)
            close(fd);
        fd = open(log ? log : "/dev/null", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0600);
        if (fd < 0)
            _exit(126);
        if (log && write(fd, head, strlen(head)) < 0) {
        }
        dup2(fd, 1);
        dup2(fd, 2);
        if (fd > 2)
            close(fd);
        execv(args[0], args);
        _exit(127);
    }
    if (c.pid < 0)
        c.pid = 0;
    else
        setpgid(c.pid, c.pid);
    return c;
}

/* ---- status for the HMI page ------------------------------------------------------------------------------------ */

/* The private status.txt plus a world-readable copy /fs/ram3/bcl-state ("state=..", "phone=0|1") for the HMI plugin
 * (aa_entry_plugin). Rewritten at least every 2 s while the service runs, so a stale file means "service down".
 * States: waiting_for_phone, usb_not_enabled, several_devices, waiting_for_hmi, connecting, unsupported_device, replug_required,
 *         starting_decoder, running, draining, stopped. */
static int g_phone_present;
static int g_unticked_usb;
static int g_phone_kind; /* the found phone: 0 none / several, 1 Android, 2 iPhone */
static int g_reboot; /* reboot.required: the picture comes back only after a reboot (decoder_ready) */
static long long g_last_report;
static char g_last_state[32];

static void report(const char* state, unsigned session)
{
    static char last[128];
    char text[128];
    struct statvfs ram;
    FILE* f;
    if (statvfs(".", &ram) || ram.f_bavail < ram.f_blocks / 2) {   /* first: on a full disk the state could not be written */
        log_limit(".", "", 6 << 20);
        log_limit("..", "nbt-", 2 << 20);   /* /fs/ram3: nbt-cluster.log, nbt-a2i-shim.log, nbt-keygen.log */
        log_limit("..", "bcl-", 2 << 20);   /* bcl-plugin.log, bcl-boot.log: renamed from nbt-aa-, and so left out of
                                               the line above until 2026-12-25 */
    }
    if (g_log_dir)
        log_limit(g_log_dir, "", 10 << 20);
    log_cap();   /* each log in RAM: at most 256 KB, looked at every 5 s */
    f = fopen("status.tmp", "w");
    if (f) {
        fprintf(f, "pid=%d\nstate=%s\nsession=%u\nphone=%d\nreboot=%d\n", (int)getpid(), state, session,
                g_phone_present, g_reboot);
        fclose(f);
        rename("status.tmp", "status.txt");
    }
    snprintf(text, sizeof(text), "state=%s\nphone=%d\nsession=%u\nreboot=%d\nkind=%s\n", state, g_phone_present, session,
             g_reboot, g_phone_kind == 2 ? "carplay" : g_phone_kind == 1 ? "android" : "none");
    /* the same again: only its time, so /fs/ram3 stays unchanged (nbt_knob reads the directory again at each change) */
    if ((strcmp(text, last) || utime(HMI_STATE_FILE, 0)) && (f = fopen(HMI_STATE_FILE ".tmp", "w")) != 0) {
        fputs(text, f);
        if (fclose(f) == 0) {   /* else the disk is full: the next report tries again */
            chmod(HMI_STATE_FILE ".tmp", 0644);
            rename(HMI_STATE_FILE ".tmp", HMI_STATE_FILE);
            strcpy(last, text);
        }
    }
    snprintf(g_last_state, sizeof(g_last_state), "%s", state);
    g_last_report = ms();
    /* the session's stage (step below) belongs to a session: gone when there is none */
    if (strcmp(state, "connecting") && strcmp(state, "starting_decoder") && strcmp(state, "running"))
        unlink(HMI_STEP_FILE);
}

/* The session's stage for the HMI page (2026-12-07): one line in /fs/ram3/bcl-step, replaced at each stage; the
 * session programs (nbt_carplay, oneplus_native) go on writing it, "ready" once the first picture arrived (the page then
 * shows "Device connected"). Removed when native_service's state leaves the session (report). */
static void step(const char* what)
{
    FILE* f = fopen(HMI_STEP_FILE ".tmp", "w");
    logt("step: %s\n", what);
    if (!f)
        return;
    fprintf(f, "%s\n", what);
    fclose(f);
    chmod(HMI_STEP_FILE ".tmp", 0644);
    rename(HMI_STEP_FILE ".tmp", HMI_STEP_FILE);
}

static void keep_reported(unsigned session)
{
    if (ms() - g_last_report >= 2000)
        report(g_last_state, session);
}

/* ---- phone detection --------------------------------------------------------------------------------------------- */

/* Generic phone detection (any Android phone, no list): every USB device except
 *   - the head unit's own devices: PEIKER telematics 2239:f004 (vendor 0x2239) is always on bus 0 address 1
 *   - Apple (0x05ac, no Android Auto), hubs (class 0x09), communication/HID/audio/mass-storage/video device classes
 *   - devices that already answered the AOA probe with "not supported" (ignored until they are unplugged)
 * is a candidate. Accessory mode is 18d1:2d00, or 18d1:2d01 with USB debugging on. Exactly one candidate is required.
 * Since 2026-12-21 (owner, Settings > Connections > USB, nbt_devices.h) a phone is a candidate only when it is ticked
 * there (usb/<id>.on, <id> from its USB serial string); every other one is learned (usb/<id>: its name and kind, so
 * the menu can list it) and left to the car, as if it were not plugged in. */
#define USB_VENDOR_PEIKER 0x2239
#define USB_VENDOR_APPLE 0x05ac
#define USB_VENDOR_GOOGLE 0x18d1
#define AOA_PRODUCT_ACCESSORY 0x2d00
#define AOA_PRODUCT_ACCESSORY_ADB 0x2d01
#define PHONE_NONE 0
#define PHONE_NORMAL 1    /* a candidate phone in its normal USB mode: has to be switched to accessory mode */
#define PHONE_ACCESSORY 2 /* already in Android Open Accessory mode: ready for the session */
#define PHONE_CARPLAY 3   /* an iPhone, CarPlay mode on: nbt_carplay takes it */
/* Wired only (CHANGELOG-wired.md): no wireless CarPlay bridge board, no USB Wi-Fi stick, no head unit Wi-Fi module.
 * A Wi-Fi stick or a bridge board plugged in is now an unknown USB device like any other (asked once whether it is an
 * Android phone, then left alone). */

/* CarPlay mode (2026-11-23, docs/CARPLAY.md): with nbt_carplay in the runtime directory, decoder mode and no
 * carplay.off, an Apple device is a candidate too; otherwise Apple devices are left alone as before */
static int g_carplay;

typedef struct {
    int bus, addr;
    unsigned v, p; /* USB vendor and product id */
} UsbDev;

static UsbDev g_ignored[8];
static int g_ignored_n;

static int ignored(const UsbDev* u)
{
    int i;
    for (i = 0; i < g_ignored_n; ++i)
        if (g_ignored[i].bus == u->bus && g_ignored[i].addr == u->addr && g_ignored[i].v == u->v &&
            g_ignored[i].p == u->p)
            return 1;
    return 0;
}

static void ignore_dev(int bus, int addr, unsigned v, unsigned p)
{
    if (g_ignored_n < 8) {
        UsbDev u = {bus, addr, v, p};
        g_ignored[g_ignored_n++] = u;
    }
}

static unsigned found_v, found_p; /* vendor/product of the last normal-mode candidate (for NBT_PHONE_ID) */
static unsigned found_aoa;        /* product id of the last accessory-mode device (0x2d00 or 0x2d01) */
static char found_id[NBT_USB_ID_MAX + 1];   /* the <id> of the last candidate (nbt_devices.h) */

/* ---- per-device use (nbt_devices.h) ---- */
static char g_switched_id[NBT_USB_ID_MAX + 1];   /* the ticked phone found last in its normal mode: an accessory-mode
                                                    device is that phone */
static struct {
    int bus, addr;
    char id[NBT_USB_ID_MAX + 1];
} g_scan[16];           /* the phone-like devices of the last find_phone, ticked or not */
static int g_scan_n;
static char g_car_iphone[4][NBT_USB_ID_MAX + 1];   /* ... its iPhones that are not ticked: the car has them */
static int g_car_iphone_n;

/* the text in the brackets of the usb tool's "Product : 0x12a8 (iPhone)" */
static void usb_product(const char* line, char* out, size_t size)
{
    const char* a = strchr(line, '(');
    const char* b = a ? strrchr(a, ')') : 0;
    out[0] = 0;
    if (b && b > a + 1)
        snprintf(out, size, "%.*s", (int)(b - a - 1), a + 1);
}

/* usb/<id> for a device seen now (the menu lists these). Looked at when the device appears, when its kind is known
 * better (an Android phone in accessory mode) and when its file is gone (forgotten in the menu while plugged in). A
 * name it has stays (the car's own, below); "android" is not taken back. */
static void usb_learn(const char* id, const char* product, const char* kind)
{
    static struct {
        char id[NBT_USB_ID_MAX + 1], kind[16];
    } seen[16];
    static int seen_n;
    char name[NBT_NAME_MAX + 1], old_kind[16], path[256];
    int i, r;
    snprintf(path, sizeof(path), NBT_USB_DIR "/%s", id);
    for (i = 0; i < seen_n; ++i)
        if (!strcmp(seen[i].id, id))
            break;
    if (i < seen_n && !strcmp(seen[i].kind, kind) && access(path, F_OK) == 0)
        return;
    if (i == seen_n && seen_n < 16)
        ++seen_n;
    if (i < 16) {
        snprintf(seen[i].id, sizeof(seen[i].id), "%s", id);
        snprintf(seen[i].kind, sizeof(seen[i].kind), "%s", kind);
    }
    if (nbt_usb_read(NBT_USB_DIR, id, name, old_kind) == 0) {
        if (!kind[0])
            kind = old_kind;
        if (name[0])
            product = name;
    }
    r = nbt_usb_write(NBT_USB_DIR, id, product, kind);
    if (r)
        printf("[native] USB device ..%s (%s): %s\n", strlen(id) > 4 ? id + strlen(id) - 4 : id,
               kind[0] ? kind : "kind not known", r > 0 ? "learned for Settings > Connections > USB" : "could not be written");
}

/* an iPhone the car has (not ticked): the name the car's iPod handler learned, from its info.xml (car 2026-12-21:
 * /fs/ipod0/.FS_info./info.xml, <name>, and <serno> = the USB serial string), into usb/<id>. Every 3 s. */
static void car_iphone_names(void)
{
    static long long next;
    int k, i;
    if (!g_car_iphone_n || ms() < next)
        return;
    next = ms() + 3000;
    for (k = 0; k < 2; ++k) {
        char path[64], xml[8192], name[256], serno[128], id[NBT_USB_ID_MAX + 1];
        FILE* f;
        size_t n;
        snprintf(path, sizeof(path), "/fs/ipod%d/.FS_info./info.xml", k);
        f = fopen(path, "r");
        if (!f)
            continue;
        n = fread(xml, 1, sizeof(xml) - 1, f);
        fclose(f);
        xml[n] = 0;
        if (nbt_xml_text(xml, "name", name, sizeof(name)) || nbt_xml_text(xml, "serno", serno, sizeof(serno)) || !name[0])
            continue;
        nbt_usb_id(serno, 0, 0, id);
        for (i = 0; i < g_car_iphone_n; ++i)
            if (!strcasecmp(g_car_iphone[i], id) && nbt_usb_write(NBT_USB_DIR, g_car_iphone[i], name, "iphone") > 0)
                printf("[native] USB device ..%s: its name from the car's %s\n",
                       strlen(id) > 4 ? id + strlen(id) - 4 : id, path);
    }
}

/* the devices asked about themselves, once per plug-in */
#define USB_TOOL "LD_LIBRARY_PATH=/lib:/usr/lib:/opt/sys/lib usb"
static int log_has(const char* path, const char* token);
static struct probed {
    int bus, addr, android; /* android: -1 = not asked */
    unsigned v, p;
    char serial[80];
} g_probed[16];             /* as many as find_phone lists; it forgets the unplugged ones */
static int g_probed_n;

/* The device's entry, new ones with their serial number: the tool prints it with -vvv only (QNX's manual; with -v there
 * was none in any car, so all iPhones were one entry: discussion 497). None ("" or "N/A"): asked three times */
static struct probed* usb_probed(const UsbDev* u)
{
    char line[256];
    struct probed* d;
    size_t n;
    int i;
    FILE* f;
    for (d = g_probed; d < g_probed + g_probed_n; ++d)
        if (d->bus == u->bus && d->addr == u->addr && d->v == u->v && d->p == u->p)
            return d;
    memset(d, 0, sizeof(*d));
    d->bus = u->bus;
    d->addr = u->addr;
    d->v = u->v;
    d->p = u->p;
    d->android = -1;
    ++g_probed_n;
    for (i = 0; i < 3 && strlen(d->serial) <= 3; ++i) {
        if (i)
            usleep(100000);
        snprintf(line, sizeof(line), USB_TOOL " -vvv -b %d -d %d", u->bus, u->addr);
        f = popen(line, "r");
        while (f && fgets(line, sizeof(line), f))
            sscanf(line, "Serial Number : %79[^\r\n]", d->serial);
        if (f)
            pclose(f);
    }
    n = strlen(d->serial);
    printf("[native] USB device %04x:%04x (bus %d device %d): serial number ..%s\n", u->v, u->p, u->bus, u->addr,
           d->serial + (n > 4 ? n - 4 : 0));
    return d;
}

/* Is an unknown device (not Apple, not in accessory mode, not learned as an Android phone) an Android phone? Asked
 * once per plug-in with the Android Open Accessory protocol's version request alone (oneplus_native --query: no
 * switch; until 2026-12-21 every such device got the switch itself). Only a phone is learned, so the menu lists no
 * USB sticks; anything else is left alone until it is unplugged. */
static int usb_is_android(const UsbDev* u, struct probed* d)
{
    char bus_text[16], device_text[16], id[16];
    char* args[] = {"./oneplus_native", "--query", bus_text, device_text, 0};
    const long long limit = ms() + 8000;
    Child c;
    if (d->android >= 0)
        return d->android;
    snprintf(bus_text, sizeof(bus_text), "%d", u->bus);
    snprintf(device_text, sizeof(device_text), "%d", u->addr);
    snprintf(id, sizeof(id), "%04x:%04x", u->v, u->p);
    setenv("NBT_PHONE_ID", id, 1);
    unsetenv("NBT_RESET_AOA");
    c = spawn(args, 0, "query.log");
    while (!stopping && alive(&c) && ms() < limit)
        usleep(50000);
    end(&c);
    d->android = log_has("query.log", "AOA_PROTOCOL_OK");
    printf("[native] USB device %04x:%04x (bus %d device %d): %s\n", u->v, u->p, u->bus, u->addr,
           d->android ? "an Android phone" : "no Android phone, left alone");
    return d->android;
}

/* bus and address of the device with this <id> in the last find_phone: 1 = there */
static int scan_find(const char* id, int* bus, int* device)
{
    int i;
    for (i = 0; i < g_scan_n; ++i)
        if (!strcmp(g_scan[i].id, id)) {
            *bus = g_scan[i].bus;
            *device = g_scan[i].addr;
            return 1;
        }
    return 0;
}

/* Parses the output of the QNX "usb" tool. Returns PHONE_NORMAL / PHONE_ACCESSORY with *bus / *device set when exactly
 * one candidate is present, else PHONE_NONE. Also updates g_phone_present (any candidate seen). */
static int find_phone(int* bus, int* device)
{
    FILE* f;
    char line[256];
    int b = -1, result = 0, matches = 0, n = 0, i, j;
    UsbDev dev[16];
    unsigned cls[16];
    int have_cls[16];
    char product[16][80];
    f = popen(USB_TOOL " -v", "r");
    if (!f)
        return 0;
    while (fgets(line, sizeof(line), f)) {
        int d;
        unsigned x;
        if (sscanf(line, "USB %d", &b) == 1)
            continue;
        if (sscanf(line, "Device Address : %d", &d) == 1) {
            if (n < 16 && b >= 0 && d > 0) {
                dev[n].bus = b;
                dev[n].addr = d;
                dev[n].v = dev[n].p = 0;
                cls[n] = 0;
                have_cls[n] = 0;
                product[n][0] = 0;
                ++n;
            }
            continue;
        }
        if (!n)
            continue;
        if (sscanf(line, "Vendor : 0x%x", &x) == 1)
            dev[n - 1].v = x;
        else if (sscanf(line, "Product : 0x%x", &x) == 1) {
            dev[n - 1].p = x;
            usb_product(line, product[n - 1], sizeof(product[n - 1]));
        } else if (!have_cls[n - 1] && sscanf(line, "Class : 0x%x", &x) == 1) {
            cls[n - 1] = x; /* the first Class line is the device class */
            have_cls[n - 1] = 1;
        }
    }
    pclose(f);

    /* forget ignored devices that are gone */
    for (i = 0; i < g_ignored_n;) {
        int seen = 0;
        for (j = 0; j < n; ++j)
            if (dev[j].bus == g_ignored[i].bus && dev[j].addr == g_ignored[i].addr && dev[j].v == g_ignored[i].v &&
                dev[j].p == g_ignored[i].p)
                seen = 1;
        if (seen)
            ++i;
        else
            g_ignored[i] = g_ignored[--g_ignored_n];
    }
    for (i = 0; i < g_probed_n;) {   /* ... and the ones asked about themselves */
        int seen = 0;
        for (j = 0; j < n; ++j)
            if (dev[j].bus == g_probed[i].bus && dev[j].addr == g_probed[i].addr && dev[j].v == g_probed[i].v &&
                dev[j].p == g_probed[i].p)
                seen = 1;
        if (seen)
            ++i;
        else
            g_probed[i] = g_probed[--g_probed_n];
    }

    g_phone_present = 0;
    g_unticked_usb = 0;
    g_scan_n = 0;
    g_car_iphone_n = 0;
    for (i = 0; i < n; ++i) {
        UsbDev* u = &dev[i];
        int type = PHONE_NONE;
        unsigned c = cls[i];
        char id[NBT_USB_ID_MAX + 1] = "";
        if (!u->v || !u->p || u->v == USB_VENDOR_PEIKER || (u->v == USB_VENDOR_APPLE && !g_carplay))
            continue;
        /* audio, communication, HID, mass storage, hub, video */
        if (c == 0x01 || c == 0x02 || c == 0x03 || c == 0x08 || c == 0x09 || c == 0x0e)
            continue;
        {
            const int accessory =
                u->v == USB_VENDOR_GOOGLE && (u->p == AOA_PRODUCT_ACCESSORY || u->p == AOA_PRODUCT_ACCESSORY_ADB);
            const char* kind = u->v == USB_VENDOR_APPLE ? "iphone" : accessory ? "android" : "";
            struct probed* d = 0;
            int ticked;
            if (accessory && g_switched_id[0])   /* the phone we switched */
                snprintf(id, sizeof(id), "%s", g_switched_id);
            else {
                d = usb_probed(u);
                nbt_usb_id(d->serial, u->v, u->p, id);
                nbt_usb_adopt(NBT_USB_DIR, u->v, u->p, id);
            }
            ticked = nbt_usb_on(NBT_USB_DIR, id);
            if (!kind[0] && !ticked) {   /* neither an iPhone nor in accessory mode, and not ours: a phone at all? */
                char name[NBT_NAME_MAX + 1], known[16];
                if ((nbt_usb_read(NBT_USB_DIR, id, name, known) != 0 || strcmp(known, "android")) && !usb_is_android(u, d))
                    continue;
                kind = "android";
            }
            usb_learn(id, product[i], kind);
            if (g_scan_n < 16) {
                g_scan[g_scan_n].bus = u->bus;
                g_scan[g_scan_n].addr = u->addr;
                snprintf(g_scan[g_scan_n].id, sizeof(g_scan[g_scan_n].id), "%s", id);
                ++g_scan_n;
            }
            if (!ticked) {   /* the car's: not a phone of ours */
                ++g_unticked_usb;
                if (u->v == USB_VENDOR_APPLE && g_car_iphone_n < 4)
                    snprintf(g_car_iphone[g_car_iphone_n++], sizeof(g_car_iphone[0]), "%s", id);
                continue;
            }
            if (u->v == USB_VENDOR_APPLE) {
                if (!ignored(u))
                    type = PHONE_CARPLAY;
            } else if (accessory)
                type = PHONE_ACCESSORY;
            else if (!ignored(u))
                type = PHONE_NORMAL;
        }
        if (!type)
            continue;
        g_phone_present = 1;
        ++matches;
        *bus = u->bus;
        *device = u->addr;
        result = type;
        snprintf(found_id, sizeof(found_id), "%s", id);
        if (type == PHONE_NORMAL)
            snprintf(g_switched_id, sizeof(g_switched_id), "%s", id);
        if (type == PHONE_NORMAL || type == PHONE_CARPLAY) {
            found_v = u->v;
            found_p = u->p;
        } else
            found_aoa = u->p;
    }
    car_iphone_names();
    g_phone_kind = matches != 1 ? 0 : result == PHONE_CARPLAY ? 2 : 1;
    return matches == 1 ? result : 0;
}

/* ---- small helpers ------------------------------------------------------------------------------------------------ */

/* 1 if the file contains token on one of its lines */
static int log_has(const char* path, const char* token)
{
    FILE* f = fopen(path, "r");
    char l[256];
    int hit = 0;
    if (!f)
        return 0;
    while (!hit && fgets(l, sizeof(l), f))
        hit = strstr(l, token) != 0;
    fclose(f);
    return hit;
}

/* nbt_carplay ended early (under 60 s), car 2026-12-17 (7 captures): the next run found the iPhone still in its CarPlay
 * configuration as the failed run left it; its multiplexor answered, lockdown did not ("tcp: port 62078 did not
 * answer" in all 4 second runs, with no transfer lost in the slog then), most likely the iPhone still had the failed
 * run's state. After three such runs in 50 s the iPhone was left alone until it was unplugged. Now each early end
 * resets the iPhone's USB port first (as for Android since 2026-11-12: the software version of pulling the cable; it
 * comes back with a fresh multiplexor, and the car tries high speed again) and waits longer each time: 2, 4, 8, 16,
 * 30 s. The 6th early end in a row still leaves it alone until it is unplugged, so a phone that never works does not
 * reset and start for ever (6 runs: about 3 minutes). A real unplug (gone > 10 s) gives all 6 tries again. A run
 * ended on purpose within 60 s counts as early too, as before; it now costs a USB reset. Not car-tested. */
#define CARPLAY_TRIES 6
static int carplay_retry_s(int failures)
{
    const int s = 2 << (failures > 1 ? failures - 1 : 0);
    return s > 30 ? 30 : s;
}

/* Unsigned decimal integer after option flag `opt` (e.g. "-b" or "-d") in `s`. */
static int opt_uint(const char* s, const char* opt, unsigned* v)
{
    const size_t n = strlen(opt);
    const char* p = s;
    while ((p = strstr(p, opt)) != 0) {
        if (p == s || p[-1] == ' ' || p[-1] == '\t') {
            const char* q = p + n;
            if (*q == ' ' || *q == '\t' || (*q >= '0' && *q <= '9')) {
                char* end = 0;
                unsigned long u;
                while (*q == ' ' || *q == '\t')
                    ++q;
                if (*q >= '0' && *q <= '9') {
                    u = strtoul(q, &end, 10);
                    if (end != q && (*end == '\0' || *end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')) {
                        *v = (unsigned)u;
                        return 1;
                    }
                }
            }
        }
        p += n;
    }
    return 0;
}

/* End BMW's pre-boot USB handlers holding this exact bus/device (aoap-switch and io-fs-media -dpfs).
 * Modeled after cp_usb.c:end_ipod_handlers(): called only when --switch-aa hits EBUSY (code=16) on a known
 * Android phone, and never touches handlers of other bus:dev addresses, USB sticks, or BT/iPod/qdb services. */
static int end_android_usb_handlers(int bus, int devno)
{
    FILE* f;
    char line[1024];
    pid_t pids[8];
    int n = 0, i, t;
    if (bus < 0 || devno < 0)
        return 0;
    f = popen("pidin arg", "r");
    if (!f) {
        logt("USB busy (bus %d device %d): pidin did not run\n", bus, devno);
        return 0;
    }
    while (fgets(line, sizeof(line), f) && n < 8) {
        unsigned pid = 0, b = 0, d = 0;
        int consumed = 0, match = 0;
        char exe[256];
        const char* base;
        const char* rest;
        if (sscanf(line, "%u %255s%n", &pid, exe, &consumed) < 2 || (pid_t)pid == getpid())
            continue;
        rest = line + consumed;
        base = strrchr(exe, '/');
        base = base ? base + 1 : exe;
        if (!strcmp(base, "aoap-switch")) {
            if (opt_uint(rest, "-b", &b) && opt_uint(rest, "-d", &d) &&
                b == (unsigned)bus && d == (unsigned)devno)
                match = 1;
        } else if (!strcmp(base, "io-fs-media") && strstr(rest, "-dpfs")) {
            const char* dp = strstr(rest, "device=");
            if (dp) {
                char* end1 = 0;
                char* end2 = 0;
                unsigned long ub = strtoul(dp + 7, &end1, 10);
                if (end1 != dp + 7 && *end1 == ':') {
                    unsigned long ud = strtoul(end1 + 1, &end2, 10);
                    if (end2 != end1 + 1 &&
                        (*end2 == ':' || *end2 == ',' || *end2 == ' ' || *end2 == '\t' ||
                         *end2 == '\0' || *end2 == '\r' || *end2 == '\n') &&
                        ub == (unsigned long)bus && ud == (unsigned long)devno)
                        match = 1;
                }
            }
        }
        if (!match)
            continue;
        line[strcspn(line, "\r\n")] = 0;
        logt("USB busy (bus %d device %d): ending the car's handler: %.160s\n", bus, devno, line);
        pids[n++] = (pid_t)pid;
        kill((pid_t)pid, SIGTERM);
    }
    pclose(f);
    /* Wait up to 1 s, then SIGKILL. Car 2026-12-30 (F34, 2 boots): both aoap-switch and io-fs-media -dpfs
     * ignored SIGTERM and only exited on SIGKILL (matching io-fs-media -dipod in cp_usb.c). */
    for (t = 0; t < 10 && n; ++t) {
        int alive_any = 0;
        for (i = 0; i < n; ++i)
            alive_any |= kill(pids[i], 0) == 0;
        if (!alive_any)
            break;
        usleep(100000);
    }
    for (i = 0; i < n; ++i) {
        if (kill(pids[i], 0) == 0) {
            logt("USB busy: process %d still there: SIGKILL\n", (int)pids[i]);
            kill(pids[i], SIGKILL);
        }
    }
    return n;
}

/* USB reset of the phone through oneplus_native --reset (see oneplus_aoa.c); log of the last one in reset.log */
static void reset_phone(int bus, int device, int type, int n)
{
    char bus_text[16], device_text[16];
    char* args[] = {"./oneplus_native", "--reset", bus_text, device_text, 0};
    Child c;
    long long limit;
    snprintf(bus_text, sizeof(bus_text), "%d", bus);
    snprintf(device_text, sizeof(device_text), "%d", device);
    if (type == PHONE_ACCESSORY)
        setenv("NBT_RESET_AOA", "1", 1);
    else {
        char id[16];
        snprintf(id, sizeof(id), "%04x:%04x", found_v, found_p);
        setenv("NBT_PHONE_ID", id, 1);
        unsetenv("NBT_RESET_AOA");
    }
    if (n > 0)
        printf("native_service: failed attempt, USB reset %d of 3 (bus %d device %d)\n", n, bus, device);
    else if (!n)   /* a new connection for a setting (reconnect); n < 0: the caller said why */
        printf("native_service: USB reset for a new connection (bus %d device %d)\n", bus, device);
    c = spawn(args, 0, "reset.log");
    limit = ms() + 10000;
    while (alive(&c) && ms() < limit)
        usleep(100000);
    end(&c);
    unsetenv("NBT_RESET_AOA");
}

/* split a line into at most max-1 space separated tokens in place (for the optional decoder.args file) */
static int split(char* s, char** v, int max)
{
    int n = 0;
    char* p = s;
    while (*p && n < max - 1) {
        while (*p == ' ')
            p++;
        if (!*p)
            break;
        v[n++] = p;
        while (*p && *p != ' ')
            p++;
        if (*p)
            *p++ = 0;
    }
    v[n] = 0;
    return n;
}

/* nbt_decoder outlives the service (2026-11-24): its car stream can be set up once per boot only. A second
 * nbt_decoder after a service restart got no picture: the window server kept the first stream's window (slog
 * "window 1024 ... already allocated", "buffer increment mismatch"), the car's decoder ran out of surfaces after 41
 * pictures (VideoDecode 0x80110053); without closing the stream first the head unit went down (car, unplug iPhone,
 * restart service, plug in). So the service leaves it running when it stops and the next one takes it over when its
 * arguments are the same: decoder.pid and decoder.argv in the runtime directory. */
static void argv_text(char* const* argv, const char* skip, char* out, size_t size)
{
    size_t n = 0;
    out[0] = 0;
    for (; *argv; ++argv) {
        int w;
        if (skip && !strcmp(*argv, skip))
            continue;
        w = snprintf(out + n, size - n, "%s%s", n ? " " : "", *argv);
        if (w < 0 || (size_t)w >= size - n)
            break;
        n += (size_t)w;
    }
}

/* pid is a running nbt_decoder: its command line from "pidin -p <pid> arg" (/proc/<pid>/exefile is not there on the car) */
static int is_decoder(pid_t pid)
{
    char cmd[48], line[256];
    int found = 0;
    FILE* p;
    if (pid <= 0 || kill(pid, 0) != 0)
        return 0;
    snprintf(cmd, sizeof(cmd), "pidin -p %d arg 2>/dev/null", (int)pid);
    p = popen(cmd, "r");
    if (!p)
        return 0;
    while (fgets(line, sizeof(line), p))
        if (atoi(line) == (int)pid && strstr(line, "nbt_decoder"))
            found = 1;
    pclose(p);
    return found;
}

/* at the start: the previous run's nbt_decoder taken over (same arguments) or ended (other arguments, no decoder mode) */
static void keep_decoder(Child* ndec, char** ndargv, int dmode)
{
    char want[400], want_cpu[400], had[400];
    int pid = 0;
    FILE* f = fopen("decoder.pid", "r");
    if (f) {
        if (fscanf(f, "%d", &pid) != 1)
            pid = 0;
        fclose(f);
    }
    had[0] = 0;
    f = fopen("decoder.argv", "r");
    if (f) {
        if (!fgets(had, sizeof(had), f))
            had[0] = 0;
        fclose(f);
        had[strcspn(had, "\n")] = 0;
    }
    if (is_decoder((pid_t)pid)) {
        ndec->pid = (pid_t)pid;
        ndec->adopted = 1;
        if (dmode) {   /* ndargv is set only in decoder mode */
            argv_text(ndargv, 0, want, sizeof(want));
            argv_text(ndargv, "--hw", want_cpu, sizeof(want_cpu));   /* it gave up on --hw (decoder.hwfail) */
            if (!strcmp(want, had) || !strcmp(want_cpu, had)) {
                printf("[native] nbt_decoder %d kept from the previous run\n", pid);
                return;
            }
        }
        printf("[native] nbt_decoder %d ended (%s): the picture may need a reboot\n", pid,
               dmode ? "other arguments" : "no decoder mode");
        end(ndec);
    }
    unlink("decoder.pid");
    unlink("decoder.argv");
}

static void layout_session(void);   /* the Layout for the session about to start (below) */

/* decoder mode: nbt_decoder (started once, kept across sessions; again only if it ended), then up to 10 s until it
 * waits for a writer (http.ready). 1 = ready. A session starts here: its Layout first (layout_session). */
static int decoder_ready(Child* ndec, char** ndargv, unsigned session)
{
    layout_session();
    if (!alive(ndec)) {
        char ndecname[40];
        unlink("http.ready");
        if (access("decoder.hwfail", F_OK) == 0) {   /* nbt_decoder gave up on the hardware decoder */
            int k = 0, j = 0;
            for (; ndargv[k]; ++k)
                if (strcmp(ndargv[k], "--hw") != 0)
                    ndargv[j++] = ndargv[k];
            if (j != k)
                printf("[native] decoder.hwfail: nbt_decoder again without --hw\n");
            ndargv[j] = 0;
        }
        /* decoder.streamed (written by nbt_decoder with its car stream): one already had the stream in this boot, so
         * this one gets no picture until a reboot (iDrive's page asks for it: reboot=1 in the state file) */
        if (access("decoder.streamed", F_OK) == 0 && !g_reboot) {
            int fd = open("reboot.required", O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd >= 0)
                close(fd);
            g_reboot = 1;
            printf("[native] nbt_decoder started again: the picture needs a reboot\n");
        }
        snprintf(ndecname, sizeof(ndecname), "nbt_decoder-%u.log", session % LOG_SESSIONS);
        setenv("LD_LIBRARY_PATH", DECODER_LIBRARY_PATH, 1);
        *ndec = spawn(ndargv, 0, ndecname);
        setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
        if (ndec->pid) {
            char text[400];
            FILE* f = fopen("decoder.pid", "w");
            if (f) {
                fprintf(f, "%d\n", (int)ndec->pid);
                fclose(f);
            }
            f = fopen("decoder.argv", "w");
            if (f) {
                argv_text(ndargv, 0, text, sizeof(text));
                fprintf(f, "%s\n", text);
                fclose(f);
            }
        }
    }
    {
        long long limit = ms() + 10000;
        while (!stopping && access("http.ready", F_OK) && alive(ndec) && ms() < limit)
            usleep(100000);
    }
    return !access("http.ready", F_OK) && alive(ndec);
}

/* ---- the car's driving side (2026-12-03, not car-tested) --------------------------------------------------------- */

/* CarPlay's dock and Android Auto's rail are on the driver's side. Decided before every session; the first one found
 * wins:
 *   NBT_DRIVE_SIDE=left|right in native_service's own environment (by hand), the package file drive-side ("left" /
 *   "right", a lasting override), DRIVE_SIDE_CAR ("left" / "right", written by whatever reads it from the car), else
 *   left with a log line.
 * CAR-INPUT(drive-side-source): where the car keeps its driving side is not known yet (vehicle order, coding, a MOST
 * or DSI property: docs/CAR_INPUTS.md), so nothing writes DRIVE_SIDE_CAR yet. The result goes to the children:
 * NBT_DRIVE_SIDE for nbt_carplay (/info rightHandDrive), NBT_DRIVER_POSITION 0 / 1 for the Android Auto core (service
 * discovery field 6, patches/nbt-aad-sdr_builder-driver-position.patch); and to DRIVE_SIDE_FILE ("left" or "right",
 * then "from=..."), where nbt_decoder places its overlays clear of the bar. */
#define DRIVE_SIDE_FILE "/fs/ram3/bcl-drive-side"
#define DRIVE_SIDE_CAR "/fs/ram3/bcl-drive-side-car"
#define DRIVE_SIDE_PKG "/var/opt/hmi/data/rw/BimmerConnectLiteRT/drive-side"
static int g_side_env = -1;   /* NBT_DRIVE_SIDE as native_service was started with it (read once: we set it after) */

/* 0 left, 1 right, -1 neither */
static int side_word(const char* t)
{
    if (!t)
        return -1;
    while (*t == ' ' || *t == '\t')
        ++t;
    if (!strncmp(t, "left", 4))
        return 0;
    if (!strncmp(t, "right", 5))
        return 1;
    return -1;
}

static int side_file(const char* path)
{
    char b[32];
    int side = -1;
    FILE* f = fopen(path, "r");
    if (f) {
        if (fgets(b, sizeof(b), f))
            side = side_word(b);
        fclose(f);
    }
    return side;
}

static void drive_side(void)
{
    static int last = -1;
    static const char* last_from = "";
    int side;
    const char* from;
    if (g_side_env >= 0) {
        side = g_side_env;
        from = "NBT_DRIVE_SIDE";
    } else if ((side = side_file(DRIVE_SIDE_PKG)) >= 0)
        from = "package file drive-side";
    else if ((side = side_file(DRIVE_SIDE_CAR)) >= 0)
        from = "the car";
    else {
        side = 0;
        from = "default (not known from the car)";
    }
    setenv("NBT_DRIVE_SIDE", side ? "right" : "left", 1);
    setenv("NBT_DRIVER_POSITION", side ? "1" : "0", 1);
    if (side != last || strcmp(from, last_from)) {
        FILE* f = fopen(DRIVE_SIDE_FILE ".tmp", "w");
        if (f) {
            fprintf(f, "%s\nfrom=%s\n", side ? "right" : "left", from);
            fclose(f);
            chmod(DRIVE_SIDE_FILE ".tmp", 0644);
            rename(DRIVE_SIDE_FILE ".tmp", DRIVE_SIDE_FILE);
        }
        printf("[native] driving side: %s-hand drive (%s)\n", side ? "right" : "left", from);
        last = side;
        last_from = from;
    }
}

/* "Layout" (Settings > Display, 2026-12-20): full screen, split screen (split800: the phone's 800x480 picture at the
 * left, iDrive's own split screen on the right) or the MINI's round display (mini-screen, which wins over split800, as
 * boot.sh has it). boot.sh sets the state of the boot ($R/split800, nbt_decoder's --size); from then on it is decided
 * here at each session start (decoder_ready, carplay_spawn), never during one, so a changed Layout applies from the next
 * connection (owner 2026-12-20; until then after a reboot): the RAM marker split800 (nbt_decoder takes its window width
 * from it, layout_poll), Android Auto's video (NBT_VID_RES / INSETS / PAR, as main's decoder mode) and nbt_carplay's
 * --size. Only with the car's hardware decoder (nbt_decoder --hw: its stream is reconfigured in place for the new size);
 * decoding in software, a stream's size is fixed for the boot, so the boot's layout stays (logged). */
#define PKG_DIR "/var/opt/hmi/data/rw/BimmerConnectLiteRT/"
static int g_dmode;              /* decoder mode (main) */
static int g_dmode_sharp = 1;    /* decoder mode: full width (1280x720 canvas, top 480 rows); 0: 800x480 */
static int g_layout_hw;          /* nbt_decoder decodes on the car's hardware (main): the layout follows each session */

static void layout_session(void)
{
    static int last = -1;
    if (!g_dmode)
        return;
    const int mini = access(PKG_DIR "mini-screen", F_OK) == 0;
    const int split = !mini && access(PKG_DIR "split800", F_OK) == 0;
    const int layout = split ? 1 : mini ? 2 : 0;
    static const char* const name[] = {"full screen", "split screen", "MINI"};
    if (!g_layout_hw || access("decoder.hwfail", F_OK) == 0) {
        if (layout != last)
            printf("[native] layout: %s chosen; decoded in software, the boot's layout stays until a reboot\n",
                   name[layout]);
        last = layout;
        return;
    }
    const int sharp = !split && access("decoder.720", F_OK) == 0;
    if (split) {
        const int fd = open("split800", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0)
            close(fd);
    } else
        unlink("split800");
    g_dmode_sharp = sharp;
    setenv("NBT_VID_RES", sharp ? "2" : "1", 1);
    setenv("NBT_VID_INSETS", sharp ? "0,240,0,0" : "0,0,0,0", 1);   /* the MINI's insets: at the Android Auto start */
    if (split || sharp)
        unsetenv("NBT_VID_PAR");
    else
        setenv("NBT_VID_PAR", "16000", 0);
    if (layout != last)
        printf("[native] layout: %s (this session on)\n", name[layout]);
    last = layout;
}

/* nbt_carplay for one session; hold: its --hold file (an iPhone plugged in while iDrive boots), or 0. sharp: the
 * caller's g_dmode_sharp, as layout_session (here first) leaves it */
static Child carplay_spawn(int sharp, int want60, unsigned session, const char* hold)
{
    char* args[10];
    int na = 0;
    char cpname[40];
    Child c;
    layout_session();
    sharp = g_dmode ? g_dmode_sharp : sharp;
    snprintf(cpname, sizeof(cpname), "carplay-%u.log", session % LOG_SESSIONS);
    args[na++] = "./nbt_carplay";
    if (!sharp) {   /* split800 / decoder.800: match Android Auto's 800x480 stream */
        args[na++] = "--size";
        args[na++] = "800x480";
    }
    if (!want60) {
        args[na++] = "--fps";
        args[na++] = "30";
    }
    if (hold) {
        args[na++] = "--hold";
        args[na++] = (char*)hold;
    }
    args[na] = 0;
    unlink("/fs/ram3/bcl-media");
    unlink("/fs/ram3/bcl-nowplaying");   /* an Android Auto session's title (nbt_knob's track list) */
    drive_side();
    setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
    step("CarPlay: starting");   /* nbt_carplay goes on */
    c = spawn(args, 0, cpname);
    setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    return c;
}

/* ---- "Audio source" (Advanced, 2026-12-13) --------------------------------------------------------------------------- */

/* Which main audio source the phone's sound plays as (Compatibility > Audio source, the plugin's selection page): F3, iDrive's
 * Online Entertainment 1 on io-amp input input_multich_0 (8 channels, 44.1 kHz; the default since 2026-12-06), or F6 on
 * input_stereo_1 (2 channels, 48 kHz; until 2026-12-06, as in 2026.12.04). A car where 2026.12.09 played no sound while
 * 2026.12.04 did can try F6 this way, without another build. Package file audio-source: "f6" = F6, else F3 (no file).
 * Read once at the start: the children (the Android Auto core's aa_media_out, nbt_carplay, nbt_knob) take it from the
 * environment set below, so a change applies after a reboot (or a service restart). Variables set by the caller win, as
 * before. With F6 (Online Entertainment 2 / OE_2) the plugin still takes over Multimedia's Online Entertainment row and
 * registers OE_2 with CHmiBestStateService, so PDC return, MEDIA, and the checkmark behave like F3. */
#define AUDIO_SOURCE_PKG "/var/opt/hmi/data/rw/BimmerConnectLiteRT/audio-source"

static int audio_source_f6(void)
{
    char b[16] = "";
    FILE* f = fopen(AUDIO_SOURCE_PKG, "r");
    if (f) {
        if (!fgets(b, sizeof(b), f))
            b[0] = 0;
        fclose(f);
    }
    return !strncmp(b, "f6", 2) || !strncmp(b, "F6", 2);
}

/* ---- "Android Auto DPI" (Advanced, user 2026-12-08) ------------------------------------------------------------------ */

/* The size of the phone's interface: the density in the service discovery (NBT_VID_DPI for the core, its fields 5 and
 * 9: patches/nbt-aad-sdr_builder-pixel-aspect.patch). Decided before every Android Auto session: the package file
 * interface-dpi (the plugin's gauge, 100 .. 200), else the DPI boot.sh started native_service with (150, 140 in the
 * classic picture mode, or mode.dpi / vid.dpi). The phone takes it only when it connects, so a change during an Android
 * Auto session comes with RECONNECT_FILE (the plugin): the session ends and the phone connects again (see main). CarPlay
 * takes no DPI (user 2026-12-08: Android Auto only). */
#define DPI_PKG "/var/opt/hmi/data/rw/BimmerConnectLiteRT/interface-dpi"
#define RECONNECT_FILE "/fs/ram3/bcl-reconnect"
static char g_dpi_env[16];   /* NBT_VID_DPI as native_service was started with it (read once: we set it after) */

static void interface_dpi(void)
{
    static char last[16];
    char b[32];
    int dpi = 0;
    FILE* f = fopen(DPI_PKG, "r");
    if (f) {
        if (fgets(b, sizeof(b), f))
            dpi = atoi(b);
        fclose(f);
    }
    if (dpi >= 60 && dpi <= 400)
        snprintf(b, sizeof(b), "%d", dpi);
    else {
        dpi = 0;
        snprintf(b, sizeof(b), "%s", g_dpi_env);
    }
    if (b[0])
        setenv("NBT_VID_DPI", b, 1);
    else
        unsetenv("NBT_VID_DPI");
    if (strcmp(b, last)) {
        printf("[native] Android Auto DPI: %s (%s)\n", b[0] ? b : "the core's default",
               dpi ? "package file interface-dpi" : "as native_service was started");
        snprintf(last, sizeof(last), "%s", b);
    }
}

/* the phone of the Android Auto session about to start ("": unknown), for what aa_cryptor_mbedtls.cpp keeps about each one.
 * Not for a log: people post those */
static void phone_key(const char* id)
{
    if (id[0])
        setenv("NBT_AA_PHONE_KEY", id, 1);
    else
        unsetenv("NBT_AA_PHONE_KEY");
}

/* ---- main ------------------------------------------------------------------------------------------------------------ */

int main(int argc, char** argv)
{
    Child lease = {0, 0, 0};   /* accessory_window: keeps the stock USB stack from claiming the phone */
    Child capture = {0, 0, 0}; /* oneplus_native --capture-video: the Android Auto session */
    Child knob = {0, 0, 0};    /* nbt_knob: iDrive controller -> input.fifo */
    Child ndec = {0, 0, 0};    /* decoder mode: nbt_decoder, started once and kept across sessions */
    Child carplay = {0, 0, 0}; /* CarPlay mode: nbt_carplay, one per iPhone session */
    int carplay_failures = 0;
    int kept = 0; /* nbt_decoder left running for the next service run */
    int sess_bus = -1, sess_device = -1; /* the accessory-mode device of the last Android Auto session */
    char sess_usb[NBT_USB_ID_MAX + 1] = ""; /* the session's phone on USB (its <id>): unticked in the menu ends it */
    int unticked = 0;
    int reconnect = 0; /* the session ended for a new DPI (RECONNECT_FILE): the phone again, not a failed attempt */
    (void)argv;
    int lock = -1, bus, device, type, attempts = 0, resets = 0, busy_tries = 0, busy_bus = -1, busy_dev = -1;
    long long absent_since = 0;
    int split800 = 0, dmode = 0; /* mode switches */
    int dmode_want60 = 1; /* decoder mode frame rate (its display shape: g_dmode_sharp, layout_session) */
    unsigned session = 0;
    char bus_text[16], device_text[16], ndecargs[160], *ndargv[24];

    if (argc != 1 || geteuid() != 0 || chdir(RUNTIME_DIR))
        return 2;
    setvbuf(stdout, 0, _IOLBF, 0);   /* native.log (boot.sh): each line as it happens */
    g_log_dir = getenv("BCL_LOG_DIR");
    if (g_log_dir && !g_log_dir[0])
        g_log_dir = 0;
    g_logs_off = getenv("BCL_LOGS") && !strcmp(getenv("BCL_LOGS"), "off");
    if (g_logs_off)
        g_log_dir = 0;   /* logs off wins over persistent logging (boot.sh sets neither then) */
    {
        const char* version = getenv("BCL_VERSION");
        const char* slot = getenv("BCL_SLOT");
        time_t now = time(0);
        char date[32] = "";
        strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", gmtime(&now));
        printf("=== native.log %s UTC, version %s (%s)\n[native] session logs: %s%s\n", date,
               version ? version : "unknown", slot ? slot : "no slot", g_log_dir ? g_log_dir : "in RAM",
               g_log_dir ? " (persistent logging)" : g_logs_off ? " (off: logs-off, only switch.log and query.log)" : "");
    }
    signal(SIGTERM, stopped);
    signal(SIGINT, stopped);
    signal(SIGPIPE, SIG_IGN);
    /* one instance only. The lock holds our pid: it is removed only at the end below, so a native_service that is killed
     * or crashes leaves it, and boot.sh tells such a lock from a running service by the pid (2026-12-13) */
    lock = open("service.lock", O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (lock < 0)
        return 2;
    {
        char pid[16];
        const int n = snprintf(pid, sizeof(pid), "%d\n", (int)getpid());
        if (n > 0 && write(lock, pid, (size_t)n) < 0) {
        }
    }
    close(lock);
    /* annexb.fifo stays while a kept nbt_decoder waits on it */
    if (mkfifo("annexb.fifo", 0600) && errno != EEXIST)
        goto done;
    unlink("raw.fifo");   /* the old Cinemo modes' FIFO, left by an older version */

    /* ---- environment for oneplus_native and the NBT-AAD core (read by the children) ---- */
    setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    setenv("BCL_TLS_CERT", RUNTIME_DIR "/cert.pem", 1);
    setenv("BCL_TLS_KEY", RUNTIME_DIR "/key.pem", 1);
    setenv("BCL_TLS_CA", RUNTIME_DIR "/ca.pem", 1);
    /* Any phone: the phone's certificate must chain to ca.pem = Google Automotive Link root (valid until 2044), the root
     * behind every Android Auto phone; validity and key usage are still checked. No per-app leaf pin any more (the OnePlus
     * leaf sha256:893145f5... would break with another phone or an Android Auto app update). peer.pin restores a pin. */
    setenv("BCL_TLS_PEER", "chain", 1);
    {
        FILE* f = fopen("peer.pin", "r");
        char pin[80];
        if (f) {
            if (fgets(pin, sizeof(pin), f)) {
                size_t n = strlen(pin);
                while (n && (pin[n - 1] == '\n' || pin[n - 1] == '\r'))
                    pin[--n] = 0;
                if (n == 71 && !strncmp(pin, "sha256:", 7)) /* "sha256:" + 64 hex digits */
                    setenv("BCL_TLS_PEER", pin, 1);
            }
            fclose(f);
        }
    }
    setenv("BCL_CAPTURE_PREFIX", RUNTIME_DIR "/session", 1);
    setenv("BCL_LIVE_FIFO", RUNTIME_DIR "/annexb.fifo", 1);
    /* identity the head unit reports to the phone in the service discovery response */
    setenv("NBT_SDR_IDENTITY", "1", 1);
    setenv("NBT_CAR_MAKE", "BMW", 1);
    setenv("NBT_CAR_MODEL", "F07", 1);
    /* Phone canvas 800x480 (NBT_VID_RES=1 in capture). The reference default insets 0,240,0,0 are meant for a 1280x720 canvas
     * and left the phone only the top 240 rows (vehicle 2026-11-06: picture in the upper half only). 0,180,0,0 leaves
     * 800x300 = the 8:3 shape of the 1280x480 display, stretched 1.6x both ways. Not overwritten when the caller sets it. */
    setenv("NBT_VID_INSETS", "0,180,0,0", 0);
    /* pad each H.264 access unit to 8 KB with a filler NAL so the decoder's byte buffers fill quickly (input lag) */
    setenv("BCL_PAD", "8192", 0);
    setenv("NBT_CAR_YEAR", "2014", 1);
    setenv("NBT_HU_MODEL", "HU_NBT", 1);
    g_side_env = side_word(getenv("NBT_DRIVE_SIDE"));
    drive_side();
    snprintf(g_dpi_env, sizeof(g_dpi_env), "%s", getenv("NBT_VID_DPI") ? getenv("NBT_VID_DPI") : "");
    /* Android Auto sound in the car (2026-11-18, aa_media_out.hpp): the media channel (9) is offered to the phone, its
     * sound goes into io-amp input input_multich_0, which plays as main source f3, iDrive's Online Entertainment 1
     * (since 2026-12-06, user, OrpheeGT's finding: 8 channels at 44.1 kHz; f6 with input_stereo_1 until then, which cars
     * with rear-seat screens refuse, GitHub issue #73; the car accepted f3 on 2026-11-18). The same for CarPlay
     * (nbt_carplay). nbt_knob treats f3 as the Android Auto audio source (play / NAV in Android Auto switch to it,
     * leaving it pauses the phone) and leaves iDrive's AUX alone; choosing it in iDrive (cars with Online Entertainment
     * coded have its row in Multimedia) brings the picture up (NBT_AUX_OPENS_AA). The file media-jack in
     * the runtime directory brings back the cable setup: no media channel (the phone plays on its own jack), the
     * Android Auto source is AUX (bb) and choosing AUX opens Android Auto, as before. */
    if (access("media-jack", F_OK) != 0) {
        const int f6 = audio_source_f6();   /* Compatibility > Audio source (see audio_source_f6) */
        setenv("NBT_SDR_DROP", "2,4", 1); /* services not offered to the phone (see NBT-AAD sdr_builder) */
        setenv("BCL_MEDIA_OUT", f6 ? "input_stereo_1" : "input_multich_0", 0);
        /* keep channel 8 a GUIDANCE sink (car 2026-11-18: the NBT-AAD SDR builder retypes it to SYSTEM_AUDIO in its
         * Bluetooth audio mode, "nav prompts over Bluetooth"; without Bluetooth audio the phone then spoke the
         * navigation prompts on its own speaker) */
        setenv("NBT_GUIDANCE_BT", "0", 1);
        /* prompts while another source plays: input_stereo_3 over connection b8 (nbt_knob builds it); file prompts-off
         * = only on Android Auto's own source */
        if (access("prompts-off", F_OK) != 0) setenv("BCL_PROMPT_OUT", "input_stereo_3", 0);
        else { unsetenv("BCL_PROMPT_OUT"); setenv("NBT_PROMPT_CONN", "0", 1); }
        setenv("NBT_AUX_SOURCE", f6 ? "f6" : "f3", 0);
        /* With F6 (OE_2), the Multimedia row, MEDIA, and PDC return all go through the plugin / CHmiBestStateService
         * directly; iDrive never picks F6 on its own, so keep NBT_AUX_OPENS_AA=0 on F6 to avoid false front-switches
         * if a MOST C03 confirmation arrives >3 s after our own source request. */
        setenv("NBT_AUX_OPENS_AA", f6 ? "0" : "1", 0);
        printf("[native] audio source %s: %s (package file audio-source%s)\n", f6 ? "F6" : "F3",
               getenv("BCL_MEDIA_OUT"), f6 ? " f6" : ": none, the default");
    } else {
        setenv("NBT_SDR_DROP", "2,4,9", 1);
        unsetenv("BCL_MEDIA_OUT");
        unsetenv("BCL_PROMPT_OUT");
    }
    /* 15 s of silence before the session counts as dead (was 5; car 2026-11-17 and 2026-11-19: sessions ended after 5 s
     * without anything from the phone, while it had not crashed and its USB link stayed up). The phone pings once a
     * second, so silence is never normal; a short stall now freezes the picture instead of ending the session. A real
     * unplug still ends it at once (the USB transfer fails). */
    setenv("NBT_RX_TIMEOUT_S", "15", 1);

    /* ---- mode switches (files in the runtime directory) ---- */
    /* split800 (user idea 2026-11-08): the picture 1:1 at the LEFT edge (0..799); iDrive stays visible on the right
     * 480 px, exactly where its own split screen (480x480 windows) sits */
    split800 = access("split800", F_OK) == 0;
    /* decoder mode (optional, 2026-11-18): the picture is decoded and shown by nbt_decoder (src/android_auto/decoder:
     * FFmpeg H.264 on the CPU, shown through the car's INvVideo in iDrive's EARLYVIDEO window). The only picture
     * path on the wired-only branch; the window hides itself while /fs/ram3/bcl-hidden exists. Whole 800x480 canvas: full width (anamorph, stretched to 1280x480) or, with split800, 1:1 in an 800x480
     * window (--size 800x480) so iDrive's split screen stays visible on the right. center800 is not offered here.
     * decoder.60fps: ask the phone for 60 fps (NBT_VID_FPS); the car's stream is set for 60 with and without it. decoder.args: extra
     * arguments for nbt_decoder (one line, after ours). */
    dmode = access("decoder.mode", F_OK) == 0 && access("nbt_decoder", X_OK) == 0;
    /* BCL_BG_FOCUS=1 (decoder mode, user 2026-11-25): while the page is not on screen no video is decoded. Android
     * Auto: the phone gets video focus NATIVE and pauses its video (aa_video_capture.cpp); CarPlay: nbt_carplay drops
     * the frames (cp_screen.c). Back on screen both send a fresh key frame. decoder.bgvideo = keep decoding, as before. */
    if (dmode && access("decoder.bgvideo", F_OK) != 0)
        setenv("BCL_BG_FOCUS", "1", 1);
    else
        unsetenv("BCL_BG_FOCUS");
    /* aa_video_capture.cpp: its keep-alive for a still screen (CP_ALIVE) is for nbt_decoder only */
    if (dmode)
        setenv("BCL_DECODER", "1", 1);
    else
        unsetenv("BCL_DECODER");
    if (dmode) {
        int n = 0;
        const int gsplit = split800;
        const int want60 = access("decoder.60fps", F_OK) == 0;
        /* decoder.720 (full screen, default since 2026-11-23: bcl-boot.sh writes it unless $P/decoder.800): the phone draws a 1280x720 canvas with its interface in the top
         * 480 rows (inset 0,240,0,0, as NBT-AAD's own default for this panel) and nbt_decoder shows those rows 1:1:
         * sharp, instead of 800x480 stretched 1.6x horizontally. 2.4x the pixels to decode on the CPU. */
        const int sharp = !gsplit && access("decoder.720", F_OK) == 0;
        g_dmode_sharp = sharp;
        dmode_want60 = want60;
        g_dmode = 1;
        /* the layout follows each session only with the car's hardware decoder (layout_session) */
        g_layout_hw = access("decoder.hw", F_OK) == 0 && access("decoder.hwfail", F_OK) != 0;
        setenv("NBT_VID_RES", sharp ? "2" : "1", 1);
        setenv("NBT_VID_INSETS", sharp ? "0,240,0,0" : "0,0,0,0", 1);
        if (gsplit || sharp)
            unsetenv("NBT_VID_PAR");
        else
            setenv("NBT_VID_PAR", "16000", 0);
        if (want60)
            setenv("NBT_VID_FPS", "60", 1);
        ndargv[n++] = "./nbt_decoder";
        ndargv[n++] = "--input";
        ndargv[n++] = "annexb.fifo";
        ndargv[n++] = "--ready";
        ndargv[n++] = "http.ready";
        if (gsplit) {
            ndargv[n++] = "--size";
            ndargv[n++] = "800x480";
        }
        if (sharp) {
            ndargv[n++] = "--rows";
            ndargv[n++] = "480";
        }
        /* decoder.hw (test 2026-11-22): the car's own hardware H.264 decoder; decoder.hwfail (written by nbt_decoder
         * when it gave up on it) turns it off until the next boot */
        if (access("decoder.hw", F_OK) == 0) {
            if (access("decoder.hwfail", F_OK) == 0)
                printf("[native] decoder.hw: off until the next boot (decoder.hwfail)\n");
            else
                ndargv[n++] = "--hw";
        }
        ndargv[n] = 0;
        {
            FILE* f = fopen("decoder.args", "r");
            if (f) {
                if (fgets(ndecargs, sizeof(ndecargs), f)) {
                    size_t k = strlen(ndecargs);
                    while (k && (ndecargs[k - 1] == '\n' || ndecargs[k - 1] == '\r'))
                        ndecargs[--k] = 0;
                    split(ndecargs, ndargv + n, 24 - n);
                }
                fclose(f);
            }
        }
    }

    keep_decoder(&ndec, ndargv, dmode);
    if (!dmode) {
        printf("[native] no nbt_decoder (or no decoder.mode from boot.sh): no picture path, no sessions\n");
        goto done;
    }
    g_reboot = access("reboot.required", F_OK) == 0;   /* RAM: until the next boot */

    g_carplay = dmode && access("nbt_carplay", X_OK) == 0 && access("carplay.off", F_OK) != 0;
    if (g_carplay)
        printf("[native] CarPlay mode: an iPhone starts nbt_carplay\n");
    printf("[native] wired only: CarPlay and Android Auto over USB, no wireless modes\n");

    /* ---- processes that run for the whole service life ---- */
    {
        char* args[] = {"./accessory_window", "--owned-window", 0};
        lease = spawn(args, 0, "window.log");
    }
    usleep(500000);
    if (!alive(&lease))
        goto done;
    /* Optional iDrive controller (nbt_knob present): observe-only MOST client, writes key lines into input.fifo, which the
     * live AA session (oneplus_native --capture-video) reads. Runs for the whole service life, independent of sessions.
     * nbt_knob needs /opt/sys/lib (libsys_dsi_colibry.so.3 and its dependencies; car 2026-11-07: "Library cannot be found"
     * with the Cinemo library path), so it gets its own library path for the fork. */
    unlink("/fs/ram3/bcl-bt-off");   /* no CarPlay session yet (see nbt_knob's Bluetooth audio) */
    unlink("/fs/ram3/bcl-phonecall");   /* no call on the iPhone yet (cp_iap2.c, nbt_knob) */
    if (!access("nbt_knob", X_OK) && (!mkfifo("input.fifo", 0600) || errno == EEXIST)) {
        char* args[] = {"./nbt_knob", 0};
        /* steering-wheel voice button: a long press starts the Google Assistant while Android Auto is on screen (the
         * car's microphone goes to the phone, aa_mic); a short press stays with BMW's voice control.
         * NBT_PTT_ASSISTANT=0 leaves the long press to iDrive too. */
        setenv("NBT_PTT_ASSISTANT", "1", 0);
        setenv("LD_LIBRARY_PATH", SYSTEM_LIBRARY_PATH, 1);
        knob = spawn(args, 0, "knob.log");
        setenv("LD_LIBRARY_PATH", CINEMO_LIBRARY_PATH, 1);
    }

    /* decoder mode at boot (car 2026-11-18): with the phone already plugged in, nbt_decoder started ~19 s after boot
     * (our plugin starts the service as soon as iDrive loads it) showed its first pictures from 23 s on, and from
     * ~26 s every upload waited 3 s (VideoFrame 0x800f0053) for good. At 26 s iDrive logs "MARKER HMIReady" and its
     * navigation guidance viewer attaches its views; started after that (phone plugged in later) it works. So right
     * after boot the phone is not touched until "MARKER HMIReady" is in the system log, plus decoder.delay seconds
     * (default 2). Later starts (mode change, service restart) do not wait: after 90 s of uptime the check is
     * skipped, and the wait ends at 60 s of uptime at the latest. An iPhone is the exception (2026-12-14): the
     * USB part of its start, which shows no picture, runs during this wait (nbt_carplay --hold). */
    if (dmode && ms() < 90000) {
        long grace = 2;
        unsigned polls = 0, looks = 0;
        FILE* f = fopen("decoder.delay", "r");
        if (f) {
            long v;
            if (fscanf(f, "%ld", &v) == 1 && v >= 0 && v <= 60)
                grace = v;
            fclose(f);
        }
        /* the system log is read every other pass, once a second (owner 2026-12-25): each read starts a shell, sloginfo
         * and grep and goes through the whole log, during iDrive's own boot; the loop itself and the iPhone's look
         * below keep their 500 ms and 2 s */
        while (!stopping && ms() < 60000 &&
               (looks++ % 2 || system("sloginfo 2>/dev/null | grep -q 'MARKER HMIReady'") != 0)) {
            report("waiting_for_hmi", session);
            /* an iPhone plugged in (most boots): its USB part now (mode switch, the car's iPod handlers, NCM), the
             * rest held until nbt_decoder runs below; looked for every 2 s, once per service start (find_phone: only
             * one ticked for USB) */
            if (g_carplay && !session && polls++ % 4 == 0) {
                type = find_phone(&bus, &device);
                if (type == PHONE_CARPLAY) {
                    unlink(CARPLAY_HOLD);
                    carplay = carplay_spawn(g_dmode_sharp, dmode_want60, ++session, CARPLAY_HOLD);
                }
            }
            usleep(500000);
        }
        {
            const int seen = ms() < 60000;   /* the wait above ended by HMIReady, not by its cap */
            long long until = ms() + grace * 1000;
            while (!stopping && ms() < until)
                usleep(100000);
            logt("iDrive ready (%s + %ld s): phones from now on\n", seen ? "HMIReady" : "no HMIReady by 60 s", grace);
        }
    }
    /* iDrive is ready (user 2026-12-11, the stability notice): from now on nbt_decoder may set up its car stream
     * without a phone (hmi.ready, in this RAM folder for the rest of the boot). While a new version is being checked
     * (/fs/ram3/bcl-notice, written by the plugin for its first 2 minutes) nbt_decoder starts now instead of with
     * the first phone: its boot picture sets up the stream, so the notice shows over iDrive too (nbt_decoder.c, "the
     * stability notice"). Otherwise (a proven version) nothing here: it starts with the first session, as before. */
    if (dmode && !stopping && access("/fs/ram3/bcl-notice", F_OK) == 0) {
        const int fd = open("hmi.ready", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0)
            close(fd);
        printf("[native] a new version is being checked: nbt_decoder now, for the notice over iDrive\n");
        if (!decoder_ready(&ndec, ndargv, 0))
            printf("[native] nbt_decoder not ready after its start: again with the first session\n");
    }

    /* ---- one Android Auto session per loop pass ---- */
    while (!stopping && alive(&lease)) {
        const int held = alive(&carplay);   /* started while iDrive booted, waiting for CARPLAY_HOLD: that iPhone */
        type = held ? PHONE_CARPLAY : find_phone(&bus, &device);
        if (!type) {
            attempts = 0;
            busy_tries = 0;
            busy_bus = busy_dev = -1;
            /* gone for more than 10 s: really unplugged (a USB reset of ours only makes it vanish for a moment) */
            if (!absent_since)
                absent_since = ms();
            if (ms() - absent_since > 10000) {
                resets = 0;
                carplay_failures = 0;   /* unplugged: the next iPhone starts with all its tries */
            }
            report(g_phone_present ? "several_devices" : g_unticked_usb ? "usb_not_enabled" : "waiting_for_phone", session);
            /* each look runs the usb tool in a shell: every second in the first 10 s (a phone coming back after our USB
             * reset or a short unplug is found as before), every 2 s once nothing has been there for 10 s, which is most
             * of a drive without a phone (user 2026-12-25) */
            sleep(ms() - absent_since > 10000 ? 2 : 1);
            continue;
        }
        absent_since = 0;
        /* An iPhone (CarPlay mode): nbt_carplay does everything itself (USB configuration, pairing, iAP2, AirPlay)
         * and writes the picture into annexb.fifo for nbt_decoder, as oneplus_native does; it ends when the iPhone is
         * unplugged or the session fails. A short run: USB reset and again, later each time (see CARPLAY_TRIES). */
        if (type == PHONE_CARPLAY) {
            long long began;
            if (!held)
                ++session;
            report("starting_decoder", session);
            step("iPhone found: starting the picture decoder");
            if (!decoder_ready(&ndec, ndargv, session)) {
                end(&carplay);
                report("connecting", session);
                sleep(2);
                continue;
            }
            if (held) {
                const int fd = open(CARPLAY_HOLD, O_WRONLY | O_CREAT | O_TRUNC, 0644);
                if (fd >= 0)
                    close(fd);
                logt("the held CarPlay start goes on\n");
            } else
                carplay = carplay_spawn(g_dmode_sharp, dmode_want60, session, 0);
            report("running", session);
            began = ms();
            snprintf(sess_usb, sizeof(sess_usb), "%s", found_id);
            unticked = 0;
            while (!stopping && alive(&carplay) && alive(&ndec)) {
                usleep(200000);
                keep_reported(session);
                if (sess_usb[0] && !nbt_usb_on(NBT_USB_DIR, sess_usb)) {
                    unticked = 1;
                    break;
                }
            }
            report("draining", session);
            end(&carplay);
            unlink("/fs/ram3/bcl-bt-off");   /* nbt_knob: the NBT's Bluetooth audio for this iPhone back on */
            unlink("/fs/ram3/bcl-phonecall");
            /* unticked in Settings > Connections > USB during its session: the session is over and the iPhone gets
             * the USB reset, so it comes back as the car's (its CarPlay configuration was ours) */
            if (unticked) {
                int b2 = -1, d2 = -1;
                find_phone(&b2, &d2);
                printf("[native] the iPhone was unticked for USB: session %u ended%s\n", session,
                       scan_find(sess_usb, &b2, &d2) ? ", USB reset: the car has it now" : "");
                if (scan_find(sess_usb, &b2, &d2))
                    reset_phone(b2, d2, PHONE_CARPLAY, -1);
                carplay_failures = 0;
                if (!stopping)
                    sleep(2);
                continue;
            }
            if (ms() - began >= 60000)
                carplay_failures = 0;
            else if (++carplay_failures >= CARPLAY_TRIES) {
                printf("[native] nbt_carplay ended early %d times: the iPhone is left alone until it is unplugged\n",
                       carplay_failures);
                if (find_phone(&bus, &device) == PHONE_CARPLAY)   /* its address after the CarPlay re-connect */
                    ignore_dev(bus, device, found_v, found_p);
                carplay_failures = 0;
            } else if (!stopping) {
                const int wait_s = carplay_retry_s(carplay_failures);
                int t;
                if (find_phone(&bus, &device) == PHONE_CARPLAY) {
                    printf("[native] nbt_carplay ended early (%d of %d): USB reset of the iPhone (bus %d device %d), "
                           "again in %d s\n", carplay_failures, CARPLAY_TRIES, bus, device, wait_s);
                    reset_phone(bus, device, PHONE_CARPLAY, -1);
                } else
                    printf("[native] nbt_carplay ended early (%d of %d): again in %d s\n", carplay_failures,
                           CARPLAY_TRIES, wait_s);
                for (t = 0; t < wait_s && !stopping; ++t)
                    sleep(1);
                continue;
            }
            if (!stopping)
                sleep(2);
            continue;
        }
        /* The last attempt failed (user 2026-11-12: after "Restart Android Auto" the phone often did not come back until
         * it was replugged): reset its USB port, the software version of pulling the cable, and try again. "Reconnect the
         * phone" only after 3 resets in a row; a real unplug (> 10 s) or a good session starts the count again. */
        if (attempts > 0) {
            if (resets >= 3) {
                report("replug_required", session);
                sleep(2);
                continue;
            }
            ++resets;
            report("connecting", session);
            reset_phone(bus, device, type, resets);
            attempts = 0;
            sleep(3);
            continue;
        }

        /* step 2: switch a normal-mode phone to accessory mode; it then reappears as 18d1:2d00/2d01 */
        if (type == PHONE_NORMAL) {
            Child sw;
            char* args[] = {"./oneplus_native", "--switch-aa", bus_text, device_text, 0};
            char id[16];
            report("connecting", session);
            step("Android phone found: switching to Android Auto");
            snprintf(id, sizeof(id), "%04x:%04x", found_v, found_p);
            setenv("NBT_PHONE_ID", id, 1);
            snprintf(bus_text, sizeof(bus_text), "%d", bus);
            snprintf(device_text, sizeof(device_text), "%d", device);
            sw = spawn(args, 0, "switch.log");
            while (!stopping && alive(&sw))
                usleep(100000);
            end(&sw);
            if (stopping)
                break;
            /* no AOA answer: distinguish EBUSY (pre-boot OEM handler holding the port) from non-Android devices */
            if (!log_has("switch.log", "AOA_PROTOCOL_OK")) {
                char busy_tok[40];
                snprintf(busy_tok, sizeof(busy_tok), "AOA_ATTACH_FAILED code=%d", EBUSY);
                if (log_has("switch.log", busy_tok)) {
                    if (bus != busy_bus || device != busy_dev) {
                        busy_bus = bus;
                        busy_dev = device;
                        busy_tries = 0;
                    }
                    if (++busy_tries <= 3) {
                        int released = end_android_usb_handlers(bus, device);
                        logt("AOA switch busy (%d of 3, bus %d device %d, released %d handler(s)): retrying\n",
                             busy_tries, bus, device, released);
                        usleep(300000);
                        continue;
                    }
                    logt("AOA switch still busy after 3 tries (bus %d device %d): replug required\n", bus, device);
                    ignore_dev(bus, device, found_v, found_p);
                    report("replug_required", session);
                    busy_tries = 0;
                    busy_bus = busy_dev = -1;
                    sleep(1);
                    continue;
                }
                ignore_dev(bus, device, found_v, found_p);
                report("unsupported_device", session);
                busy_tries = 0;
                busy_bus = busy_dev = -1;
                sleep(1);
                continue;
            }
            busy_tries = 0;
            busy_bus = busy_dev = -1;
            sleep(1);
            if (find_phone(&bus, &device) != PHONE_ACCESSORY) {
                ++attempts;
                continue;
            }
        }

        /* step 3: the video chain for this session */
        report("connecting", session);
        ++attempts;
        ++session;
        sess_bus = bus;
        sess_device = device;
        snprintf(sess_usb, sizeof(sess_usb), "%s", found_id);
        unticked = 0;
        report("starting_decoder", session);
        step("Android Auto: starting the picture decoder");
        if (found_aoa == AOA_PRODUCT_ACCESSORY_ADB)
            setenv("NBT_AOA_PRODUCT", "2d01", 1);
        else
            unsetenv("NBT_AOA_PRODUCT");
        /* nbt_decoder reads the FIFO itself and creates http.ready when it waits for a writer. It is started once
         * and kept for the following sessions (a closed FIFO only ends that session's stream): car 2026-11-18/19,
         * starting and killing it for every session froze the whole iDrive display when the phone was plugged in
         * again (once "NO SIGNAL" and an iDrive restart). Started again only if it ended. */
        decoder_ready(&ndec, ndargv, session);

        /* step 4: the Android Auto session itself */
        if (!stopping && !access("http.ready", F_OK) && alive(&ndec)) {
            char* args[] = {"./oneplus_native", "--capture-video", bus_text, device_text, 0};
            snprintf(bus_text, sizeof(bus_text), "%d", bus);
            snprintf(device_text, sizeof(device_text), "%d", device);
            {
                char capname[40];
                snprintf(capname, sizeof(capname), "capture-%u.log", session % LOG_SESSIONS);
                unlink("/fs/ram3/bcl-media"); /* the phone's media state, written anew by this session */
                unlink("/fs/ram3/bcl-nowplaying"); /* its title, likewise (patches/nbt-aad-aa_session-media-title) */
                unlink(RECONNECT_FILE);   /* first: a change after this goes with a new request */
                interface_dpi();
                drive_side();
                if (dmode && g_dmode_sharp)   /* "Enable MINI screen": 40 px side insets (1200x480), per session */
                    setenv("NBT_VID_INSETS", access("/var/opt/hmi/data/rw/BimmerConnectLiteRT/mini-screen", F_OK) == 0
                                                 ? "0,240,40,40" : "0,240,0,0", 1);
                step("Android Auto: connecting");   /* oneplus_native goes on (aa_video_capture.cpp, the core) */
                phone_key(sess_usb);
                capture = spawn(args, 0, capname);
            }
            report("running", session);
            {
                long long began = ms();
                reconnect = 0;
                while (!stopping && alive(&capture) && alive(&ndec)) {
                    usleep(200000);
                    keep_reported(session);
                    if (sess_usb[0] && !nbt_usb_on(NBT_USB_DIR, sess_usb)) {
                        unticked = 1;
                        break;
                    }
                    if (access(RECONNECT_FILE, F_OK) == 0) {
                        unlink(RECONNECT_FILE);
                        reconnect = 1;
                        printf("[native] a new DPI for session %u: it ends, the phone connects again\n", session);
                        break;
                    }
                }
                /* a session that ran for a minute was a good one: its end is not a failed attempt (review 2026-11-09:
                 * the counter was only reset by unplugging, so the third normal session end of a drive showed
                 * "replug the phone") */
                if (ms() - began >= 60000)
                    attempts = resets = 0;
            }
        }

        /* step 5: the session is over (nbt_decoder stays and keeps reading annexb.fifo) */
        report("draining", session);
        end(&capture);
        /* unticked in Settings > Connections > USB during its session: over, and the phone (still in accessory mode)
         * gets the USB reset: it comes back in its normal mode, which nothing of ours touches any more */
        if (unticked) {
            int b2 = -1, d2 = -1;
            unticked = 0;
            reconnect = 0;
            attempts = resets = 0;
            find_phone(&b2, &d2);
            printf("[native] the phone was unticked for USB: session %u ended%s\n", session,
                   scan_find(sess_usb, &b2, &d2) ? ", USB reset: back to its normal mode" : "");
            if (scan_find(sess_usb, &b2, &d2))
                reset_phone(b2, d2, PHONE_ACCESSORY, 0);
        }
        /* A new DPI (reconnect): not a failed attempt. The phone, still in accessory mode at the same address, gets the
         * USB reset (the software version of pulling the cable): it comes back in normal mode, step 2 switches it and the
         * next session gives it the new DPI. A device that left by itself (a wireless adapter) comes back alone. */
        if (reconnect) {
            int b2 = -1, d2 = -1;
            reconnect = 0;
            attempts = resets = 0;
            if (find_phone(&b2, &d2) == PHONE_ACCESSORY && b2 == sess_bus && d2 == sess_device)
                reset_phone(sess_bus, sess_device, PHONE_ACCESSORY, 0);
            else
                printf("[native] reconnect: the device left the bus by itself, no USB reset\n");
        }
        /* The device left the bus by itself (gone, back in normal mode or at another address): not a stuck phone, so
         * no USB reset and no "Reconnect the phone" (car 2026-11-24: a wireless Android Auto adapter drops off and
         * comes back on its own while it connects the phone; our resets on top of that only delayed it). The reset
         * stays for a phone that still sits there in accessory mode after a failed session. */
        if (attempts > 0) {
            int b2 = -1, d2 = -1;
            if (find_phone(&b2, &d2) != PHONE_ACCESSORY || b2 != sess_bus || d2 != sess_device) {
                printf("[native] the device reconnected by itself after session %u: no USB reset\n", session);
                attempts = 0;
            }
        }
        if (!stopping)
            sleep(2);
    }

done:
    end(&carplay);
    /* nbt_decoder stays for the next service run (keep_decoder) */
    if (dmode && alive(&ndec))
        kept = 1;
    else
        end(&ndec);
    end(&capture);
    end(&knob);
    end(&lease);
    unlink("input.fifo");
    if (!kept && access("decoder.pid", F_OK) != 0) {   /* decoder.pid: not taken over yet (an early end) */
        unlink("annexb.fifo");
        unlink("http.ready");
    }
    unlink("raw.fifo");
    unlink("service.lock");
    report("stopped", session);
    unlink(HMI_STATE_FILE);
    return 0;
}
