/* nbt_carplay host test: a wired media stream (cp_audio.c's stream_thread): every packet's sound queued sample for
 * sample, and a TEARDOWN seen within 50 ms. Made from test_audio_loss_host.c, whose Wi-Fi checks (lost packets asked
 * for again, put back in order, covered) went with the wireless modes (CHANGELOG-wired.md).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 *   gcc -std=gnu99 -O1 -Wall -Wextra -Isrc/carplay src/carplay/test_audio_stream_host.c -lpthread -lrt -ldl -lm -o test_stream
 *   ./test_stream        (exit 0 = every check passed)
 *
 * The iPhone here sends a 441 Hz tone as big-endian LPCM, 352 frames a packet every 8 ms, as over the cable.
 */
#include "cp_audio.c"

struct cp_options g_opt;
volatile sig_atomic_t g_stop;
static long long g_clock = 1000000;
static int g_failed, g_checks;

void say(const char* fmt, ...) { (void)fmt; }
long long ms_now(void) { return g_clock; }
void sleep_ms(unsigned ms) { g_clock += ms; }
int file_read(const char* path, void* buf, unsigned size) { (void)path; (void)buf; (void)size; return -1; }
void flag_clear(const char* path) { (void)path; }
void flag_set(const char* path, const char* text) { (void)path; (void)text; }
unsigned get16(const unsigned char* p) { return (unsigned)(p[0] << 8 | p[1]); }
unsigned get32(const unsigned char* p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }
void put16le(unsigned char* p, unsigned v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); }
void put32le(unsigned char* p, unsigned v) { put16le(p, v); put16le(p + 2, v >> 16); }
void input_media_key(unsigned code) { (void)code; }
void net_close(int s) { (void)s; }
int net_udp(unsigned short port, unsigned short* bound) { (void)port; (void)bound; return -1; }
int net_sendto(int s, const void* b, int n, const struct net_addr* to) { (void)s; (void)b; (void)to; return n; }
int audio_format(unsigned long long format, int* codec, int* rate, int* channels) { (void)format; (void)codec; (void)rate; (void)channels; return -1; }
struct bp* bp_add(struct bp* array, struct bp* v) { (void)array; return v; }
struct bp* bp_dict(void) { return 0; }
struct bp* bp_int(long long v) { (void)v; return 0; }
struct bp* bp_set(struct bp* dict, const char* key, struct bp* v) { (void)dict; (void)key; return v; }
struct bp* bp_uint(unsigned long long v) { (void)v; return 0; }
const char* codec_name(int codec) { (void)codec; return "LPCM"; }
void tel_call_pcm(const short* pcm, unsigned frames, unsigned channels, unsigned rate) { (void)pcm; (void)frames; (void)channels; (void)rate; }
void tel_ring_pcm(const short* pcm, unsigned frames, unsigned channels, unsigned rate) { (void)pcm; (void)frames; (void)channels; (void)rate; }
int tel_route(const char* audio_type) { (void)audio_type; return 0; }
void tel_stream(const char* audio_type, int open) { (void)audio_type; (void)open; }

static void check(int ok, const char* what)
{
    ++g_checks;
    if (!ok) {
        ++g_failed;
        printf("FAIL  %s\n", what);
    } else
        printf("ok    %s\n", what);
}

#define FRAMES 352   /* a packet: 352 stereo frames, 8 ms at 44.1 kHz */
static unsigned g_packets = 120;
static unsigned g_sent;
static long long g_due;
static long long g_teardown_ms, g_teardown_at;   /* the TEARDOWN this long after the last packet (0: 1 s, unmeasured) */

static short tone_at(unsigned t) { return (short)(12000 * sin(2.0 * M_PI * 441.0 * t / 44100.0)); }

/* header, big-endian LPCM, tag 16, nonce 8 */
static int rtp(unsigned char* p, unsigned seq)
{
    const unsigned ts = seq * FRAMES;
    unsigned i;
    memset(p, 0, 12);
    p[0] = 0x80;
    p[1] = 96;
    p[2] = (unsigned char)(seq >> 8);
    p[3] = (unsigned char)seq;
    p[4] = (unsigned char)(ts >> 24);
    p[5] = (unsigned char)(ts >> 16);
    p[6] = (unsigned char)(ts >> 8);
    p[7] = (unsigned char)ts;
    for (i = 0; i < FRAMES; ++i) {
        const unsigned short v = (unsigned short)tone_at(ts + i);
        p[12 + 4 * i] = p[12 + 4 * i + 2] = (unsigned char)(v >> 8);
        p[12 + 4 * i + 1] = p[12 + 4 * i + 3] = (unsigned char)v;
    }
    memset(p + 12 + 4 * FRAMES, 0, 16 + 8);
    return 12 + 4 * FRAMES + 16 + 8;
}

int aead_open(const unsigned char key[32], const unsigned char nonce[12], const unsigned char* aad, unsigned aadn,
              const unsigned char* in, unsigned n, unsigned char* out)
{
    (void)key; (void)nonce; (void)aad; (void)aadn;
    memcpy(out, in, n - 16);
    return 0;
}

int net_recvfrom(int s, void* b, int n, int t, struct net_addr* from)
{
    unsigned char* p = (unsigned char*)b;
    (void)n;
    (void)s;
    memset(from, 0, sizeof(*from));
    from->port = 50000;
    if (g_sent == g_packets) {
        if (!g_teardown_ms)
            g_s[0].closing = g_clock > g_due + 1000;
        else if (g_clock + t > (g_teardown_at = g_due - 8 + g_teardown_ms))
            g_s[0].closing = 1;   /* came while this receive waited: seen when it returns */
        return g_clock += t, -2;
    }
    if (g_clock + t < g_due)
        return g_clock += t, -2;
    if (g_clock < g_due)
        g_clock = g_due;
    g_due += 8;
    return rtp(p, g_sent++);
}

static void play(void)
{
    struct stream* s = &g_s[0];
    g_sent = 0;
    g_due = g_clock + 8;
    g_rate = 44100;
    free(g_q[Q_MEDIA].buf);
    memset(&g_q[Q_MEDIA], 0, sizeof(g_q[0]));
    q_init(&g_q[Q_MEDIA], "media", 44100 * 20, 0);
    memset(s, 0, sizeof(*s));
    s->type = 100;
    snprintf(s->audio_type, sizeof(s->audio_type), "media");
    s->queue = Q_MEDIA;
    s->codec = CODEC_LPCM;
    s->rate = 44100;
    s->channels = 2;
    s->data = 1;
    s->control = 2;
    s->on = 1;
    stream_thread(s);
}

int main(void)
{
    const struct queue* q = &g_q[Q_MEDIA];
    unsigned i, wrong = 0;
    play();
    for (i = 0; i < q->count; ++i)
        if (q->buf[2 * i] != (i ? tone_at(i - 1) : 0) && !wrong++)   /* resample() is one frame behind */
            printf("      %u frames, the first wrong one %u: %d, not %d\n", q->count, i, q->buf[2 * i], tone_at(i - 1));
    check(q->count == g_packets * FRAMES && !wrong, "LPCM packets: the sound is whole, sample for sample");
    check(g_s[0].packets == g_packets && !g_s[0].bad, "every packet counted, none refused");
    /* the TEARDOWN's answer, and the iPhone's next SETUP after it, wait until the stream is closed (car 2026-12-17:
     * 500 ms after each TEARDOWN, the music after a call that much later) */
    g_packets = 40;
    g_teardown_ms = 5;
    play();
    printf("      closed %lld ms after the TEARDOWN\n", g_clock - g_teardown_at);
    check(g_clock - g_teardown_at <= 50, "a TEARDOWN 5 ms after the last packet: closed within 50 ms");
    printf("%d checks, %s\n", g_checks, g_failed ? "FAILED" : "all passed");
    return g_failed != 0;
}
