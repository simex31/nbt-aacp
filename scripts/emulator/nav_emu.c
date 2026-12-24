/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * nav_emu.c - emulator only: nbt_carplay's part of the instrument cluster's guidance. In the car nbt_carplay writes
 * nav.state for nbt_cluster from the iPhone's route guidance (cp_iap2.c: Apple Maps, Google Maps). The emulator's
 * iPhone is ChairPlay's, so this takes that guidance from ChairPlay (patches/chairplay: GET /api/guidance, the iPhone's
 * guidance messages as sent) and hands it to that very code, compiled in here: nav.state is what the car's would be.
 * The wired-only branch has no Waze readers (no AltScreen, no speed sign), so neither is emulated here. Built and
 * started by scripts/emulator.py (QNX toolchain).
 *
 *   nav_emu HOST PORT HOST_HEADER   ChairPlay as the guest reaches it (10.0.2.2 is the PC), the Host it checks
 */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdarg.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include "cp_iap2.c"

/* ---- what cp_iap2.c needs of the rest of nbt_carplay (as src/carplay/test_iap2_nav_host.c) ---- */
struct cp_options g_opt;
volatile int g_stop;
void say(const char* fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    printf("NAV_EMU ");
    vprintf(fmt, a);
    printf("\n");
    va_end(a);
    fflush(stdout);
}
void hexdump(const char* w, const void* b, unsigned n) { (void)w; (void)b; (void)n; }
void cp_step(int rank, const char* fmt, ...) { (void)rank; (void)fmt; }
long long ms_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
void put16(unsigned char* p, unsigned v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }
void put32(unsigned char* p, unsigned v) { put16(p, v >> 16); put16(p + 2, v & 0xffff); }
unsigned get16(const unsigned char* p) { return (unsigned)p[0] << 8 | p[1]; }
unsigned get32(const unsigned char* p) { return get16(p) << 16 | get16(p + 2); }
int file_write(const char* path, const void* d, unsigned n) { (void)path; (void)d; (void)n; return -1; }
void flag_set(const char* path, const char* text) { (void)path; (void)text; }
void flag_clear(const char* path) { (void)path; }
void cp_reached(int step) { (void)step; }
int usb_gone(void) { return 0; }
int acp_cert(const unsigned char** cert, unsigned* n) { (void)cert; (void)n; return -1; }
int acp_sign(const unsigned char* c, unsigned cl, unsigned char* s, unsigned* sl) { (void)c; (void)cl; (void)s; (void)sl; return -1; }
int airplay_sessions(void) { return 0; }
int airplay_event_backlog(void) { return 0; }
void audio_call_state(int on) { (void)on; }
void audio_set_playing(int playing) { (void)playing; }
unsigned location_due(const char* link, struct loc_link* k, char out[LOC_MAX][LOC_SENTENCE]) { (void)link; (void)k; (void)out; return 0; }
int location_enabled(void) { return 0; }
int location_offers(void) { return 0; }
void location_request(struct loc_link* k, unsigned kinds) { (void)k; (void)kinds; }
int location_wait(const struct loc_link* k, int max_ms) { (void)k; return max_ms; }
void tel_call_state(int status, int direction, const unsigned char* uuid, unsigned uuid_n) { (void)status; (void)direction; (void)uuid; (void)uuid_n; }

/* ---- ChairPlay over HTTP ---- */
static const char *g_host, *g_header;
static int g_port;

struct answer {
    int status;
    long long seq, session, width, height;
    int reset;
    unsigned char* body;
    unsigned n;
};

/* a header's number; names in any case (ChairPlay's Java HttpServer sends "X-seq" for "X-Seq": looked up as written,
 * none was found, every request got the whole state at once, and the loop took the guest's CPU through io-pkt) */
static long long header(const char* head, const char* name)
{
    const size_t n = strlen(name);
    for (const char* p = head; *p; p++)
        if (!strncasecmp(p, name, n)) return atoll(p + n);
    return -1;
}

/* GET path; the status, -1 when ChairPlay does not answer */
static int get(const char* path, struct answer* a)
{
    memset(a, 0, sizeof(*a));
    a->status = -1;
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons((unsigned short)g_port);
    struct timeval tv = {15, 0};
    char req[400];
    const int rl = snprintf(req, sizeof req, "GET %s HTTP/1.0\r\nHost: %s\r\n\r\n", path, g_header);
    if (s < 0) return -1;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (!inet_aton(g_host, &to.sin_addr) || connect(s, (struct sockaddr*)&to, sizeof to) != 0 ||
        send(s, req, (size_t)rl, 0) != rl) {
        close(s);
        return -1;
    }
    const long long t0 = ms_now();
    unsigned cap = 1 << 16, got = 0;
    unsigned char* buf = malloc(cap + 1);
    int r;
    while (buf && (r = recv(s, buf + got, cap - got, 0)) > 0) {
        got += (unsigned)r;
        if (got == cap) {
            unsigned char* nb = realloc(buf, cap * 2 + 1);
            if (!nb) break;
            buf = nb;
            cap *= 2;
        }
    }
    close(s);
    if (ms_now() - t0 > 1000)
        say("ChairPlay: %s took %lld ms for %u bytes", path, ms_now() - t0, got);
    if (!buf) return -1;
    buf[got] = 0;
    unsigned char* body = NULL;
    for (unsigned i = 3; i < got; i++)
        if (!memcmp(buf + i - 3, "\r\n\r\n", 4)) { body = buf + i + 1; break; }
    if (!body || got < 12 || memcmp(buf, "HTTP/1.", 7)) {
        free(buf);
        return -1;
    }
    body[-1] = 0;   /* the head as a string */
    a->status = atoi((const char*)buf + 9);
    a->seq = header((const char*)buf, "X-Seq: ");
    a->session = header((const char*)buf, "X-Session: ");
    a->width = header((const char*)buf, "X-Width: ");
    a->height = header((const char*)buf, "X-Height: ");
    a->reset = header((const char*)buf, "X-Reset: ") == 1;
    a->n = got - (unsigned)(body - buf);
    a->body = malloc(a->n + 1);
    if (a->body) memcpy(a->body, body, a->n);
    free(buf);
    return a->status;
}

/* ---- the iPhone's route guidance, as nbt_carplay's on_message hands it on ---- */
static long long g_session, g_after;

static void guidance(void)
{
    char path[120];
    struct answer a;
    snprintf(path, sizeof path, "/api/guidance?session=%lld&after=%lld&wait=200", g_session, g_after);
    if (get(path, &a) != 200) {
        free(a.body);
        if (a.status != 204) usleep(2000000);   /* no ChairPlay (yet), or an older one without guidance */
        return;
    }
    if (a.reset) {   /* a new session, or this reader fell behind: the route as it stands now */
        if (g_session && g_session != a.session) say("ChairPlay: a new CarPlay session");
        memset(&g_man, 0, sizeof(g_man));
        if (GUIDING) {
            g_rg.state = 0;
            nav_write();   /* status=0 for nbt_cluster */
        }
    }
    g_session = a.session;
    g_after = a.seq;
    for (unsigned at = 0; a.body && at + 6 <= a.n;) {
        const unsigned id = get16(a.body + at), n = get32(a.body + at + 2);
        const unsigned char* p = a.body + at + 6;
        if (at + 6 + n > a.n) break;
        if (id == 0x5201) route_guidance(p, n);
        else if (id == 0x5202) manoeuvre(p, n);
        else if (id == 0x5204) lane_guidance(p, n);
        at += 6 + n;
    }
    free(a.body);
}

int main(int argc, char** argv)
{
    if (argc != 4) {
        fprintf(stderr, "usage: nav_emu HOST PORT HOST_HEADER\n");
        return 2;
    }
    g_host = argv[1];
    g_port = atoi(argv[2]);
    g_header = argv[3];
    mkdir("/fs/ram3/nbt-aa-native", 0777);
    say("route guidance from ChairPlay at %s:%d", g_host, g_port);
    for (;;) {
        const long long began = ms_now();
        guidance();
        if (GUIDING && ms_now() - g_rg.written > 5000) nav_write();   /* as nbt_carplay: fresh for nbt_cluster */
        if (ms_now() - began < 100) usleep(100000);   /* never a tight loop, whatever ChairPlay answers */
    }
}
