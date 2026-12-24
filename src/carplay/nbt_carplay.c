/* nbt_carplay: wired CarPlay on the NBT, one iPhone session (started by native_service when an iPhone is plugged in;
 * docs/CARPLAY.md).
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 * (license and the section 7 permission for the head unit's libraries: NOTICE.md, "GPLv3 parts")
 *
 *   USB (cp_usb.c)        the iPhone's CarPlay configuration: multiplexor + NCM
 *   network (cp_ncm.c)    NCM <-> lwIP, IPv6 link-local (step a)
 *   lockdown, iAP2        pairing ("Trust", once), carkit service, identification, authentication with the car's
 *                         chip, CarPlayStartSession (cp_lockdown.c, cp_iap2.c)
 *   AirPlay (step b)      the iPhone connects to port 7000: pairing, auth-setup, streams (cp_airplay.c)
 *   screen (step c)       H.264 into nbt_decoder's FIFO (cp_screen.c)
 *   audio, microphone     the car's audio manager (cp_audio.c, cp_mic.c)
 *   keys                  nbt_knob's key lines -> knob / media HID, Siri (cp_input.c)
 *
 * This branch is wired only (CHANGELOG-wired.md): no wireless CarPlay modes.
 *
 * usage: nbt_carplay [--stop-after usb|iap2|net|airplay|video [--seconds N]] [--pcap FILE] [--dump FILE]
 *                    [--audio-dump DIR] [--no-audio] [--no-mic] [--fps N] [--knob-invert] [--state DIR]
 *                    [--fifo PATH|none] [--input PATH] [--hold FILE]
 *   --hold         native_service, an iPhone plugged in while iDrive boots: the USB part now, the rest (the chip,
 *                  AirPlay, the sound, iAP2) once FILE is there (native_service creates it after nbt_decoder's start)
 *   --stop-after   end N seconds (default 15) after that step worked: usb = configuration and pipes, iap2 =
 *                  CarPlayStartSession sent, net = the iPhone connected to us over NCM, airplay = pairing and the
 *                  screen stream set up, video = 60 frames written
 * Environment (native_service): NBT_AA_MEDIA_OUT (default input_multich_0, f3's input; input_stereo_1 for f6 until
 * 2026-12-06), NBT_AA_PROMPT_OUT (prompts while another source plays, e.g. input_stereo_3), NBT_AUX_SOURCE (our main
 * source, default f3), NBT_KNOB_INVERT=1,
 * NBT_CAR_GPS=1 (boot.sh, "Use the car's GPS in CarPlay / Android Auto": the car's position for the iPhone,
 * cp_loc_feed.c; not set: nothing of it), NBT_LOCATION_TRACE=1 (debugging: its sentences to a file),
 * NBT_AA_BG_FOCUS=1 (no frames to nbt_decoder while the page is not on screen, cp_screen.c), NBT_DRIVE_SIDE=right
 * (right-hand drive: the dock on the right, /info rightHandDrive; native_service decides it).
 * Exit status: 0 after a session, 1 when it could not start, 2 wrong arguments.
 */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "psa/crypto.h"
#include "cp.h"
#include "cp_lockdown.h"
#include "cp_tel.h"
#include "cp_usb.h"
#include "nbt_keygen.h"
#include "vin7.h"

struct cp_options g_opt;
volatile sig_atomic_t g_stop;

static volatile long long g_reached_at;
void cp_reached(int step)
{
    if (g_opt.stop_after == step && !g_reached_at) {
        g_reached_at = ms_now();
        say("nbt_carplay: step reached; ending in %d s (--stop-after)", g_opt.seconds);
    }
}

static void* watch(void* arg)
{
    (void)arg;
    while (!g_stop) {
        if (g_reached_at && ms_now() - g_reached_at >= g_opt.seconds * 1000LL) {
            say("nbt_carplay: --stop-after: done");
            g_stop = 1;
        }
        if (usb_gone())
            g_stop = 1;
        airplay_night_poll();
        audio_gain_poll();
        location_poll();
        sleep_ms(50);
    }
    return 0;
}

static void stopped(int s)
{
    (void)s;
    g_stop = 1;
}

static struct usb g_usb;

static unsigned long long g_send_errors;

static int ncm_send(void* ctx, const unsigned char* block, unsigned n)
{
    unsigned actual = 0;
    const int rc = usb_xfer(&g_usb.ncm_out, (void*)block, n, 1000, &actual);
    (void)ctx;
    if (rc || actual != n) {
        if (++g_send_errors <= 5)
            say("ncm: send of %u bytes: result %d, status %08x, %u sent", n, rc, g_usb.ncm_out.status, actual);
        return -1;
    }
    return 0;
}

/* NCM in, with what the transfers end with (car 2026-11-23: no frame came from the iPhone; the reads may fail) */
static void* ncm_rx(void* arg)
{
    static unsigned char b[65536];
    unsigned long long reads = 0, empty = 0, bytes = 0, fin, fout;
    unsigned last_status = 0, logged = 0;
    long long next = ms_now() + 10000;
    (void)arg;
    while (!g_stop && !usb_gone()) {
        unsigned actual = 0;
        const int rc = usb_xfer(&g_usb.ncm_in, b, g_usb.ntb_in + 2048, 1000, &actual);
        if (actual) {
            if (!reads++)
                hexdump("ncm: first transfer in", b, actual < 48 ? actual : 48);
            bytes += actual;
            ncm_input(b, actual);
        } else {
            ++empty;
            if (g_usb.ncm_in.status != last_status && logged < 8) {
                ++logged;
                say("ncm: read ended without data: result %d, status %08x", rc, g_usb.ncm_in.status);
            }
            last_status = g_usb.ncm_in.status;
            if (rc && rc != ETIMEDOUT)
                sleep_ms(100);
        }
        if (ms_now() >= next) {
            next = ms_now() + 10000;
            ncm_counts(&fin, &fout);
            say("ncm: %llu transfers in (%llu bytes), %llu empty, frames %llu in / %llu out, %llu send errors", reads,
                bytes, empty, fin, fout, g_send_errors);
        }
    }
    return 0;
}

static void* ncm_notify(void* arg)
{
    unsigned char b[64];
    unsigned n = 0;
    (void)arg;
    while (!g_stop && !usb_gone()) {
        unsigned actual = 0;
        const int rc = usb_xfer(&g_usb.ncm_int, b, sizeof(b), 1000, &actual);
        if (actual && n++ < 10)
            hexdump("ncm: notification", b, actual);
        else if (!actual && rc && rc != ETIMEDOUT)
            sleep_ms(500);
    }
    return 0;
}

/* ---- the car's ID ---- */

/* the head unit's Bluetooth address (BMW's bdaddr.txt, or NBT_BT_ADDRESS): the first run of hex digits and ':' / '-'
 * with exactly 12 digits in it, as a MAC address (so a "BD_ADDR=" before it is no part of it). 0, -1 */
static int bt_head_unit_address(unsigned char m[6])
{
    char text[256];
    const char* env = getenv("NBT_BT_ADDRESS");
    int n;
    if (env && !hex12(env, m))
        return 0;
    n = file_read(BDADDR, text, sizeof(text) - 1);
    if (n > 0) {
        text[n] = 0;
        if (!hex12(text, m))
            return 0;
        say("bt: %s does not start with an address: \"%.40s\"", BDADDR, text);
    } else
        say("bt: %s not readable", BDADDR);
    return -1;
}

/* The car's name (g_opt.car_name), and what the iPhone knows it by (AirPlay's deviceID): one made of the head unit's Bluetooth address (car_address).
 * Each car has its own and it stays. Until 2026-12-17 it was the access point's address, and the head unit's own Wi-Fi
 * module names that one way or another (car: zeros, aa:bb:cc:dd:ee:ff, zeros again after off and on): another one is
 * another car to the iPhone, which then pairs again. 0, or -1: not known, id as it was */
static int car_id(char id[18])
{
    unsigned char m[6];
    char vin7[8] = "";
    if (vin7_read(VIN7_FILE, vin7))
        vin7_keep(vin7);   /* the next start knows the name at once */
    else
        vin7_read(VIN7_KEPT, vin7);
    car_name(vin7, g_opt.car_name, sizeof(g_opt.car_name));   /* as its Bluetooth */
    if (bt_head_unit_address(m))
        return -1;
    car_address(m);
    snprintf(id, 18, "%02x:%02x:%02x:%02x:%02x:%02x", m[0], m[1], m[2], m[3], m[4], m[5]);
    return 0;
}

static int carkit_write(void* ctx, const unsigned char* b, unsigned n)
{
    return stream_write((struct stream*)ctx, b, n);
}

static int carkit_read(void* ctx, unsigned char* b, unsigned n, unsigned ms)
{
    return stream_read_some((struct stream*)ctx, b, n, ms);
}

/* --hold: the iPhone is in CarPlay mode with its NCM link up; the rest waits until iDrive is up (native_service creates
 * the file after nbt_decoder's start). The chip is opened only now: BMW's iPod driver, ended in usb_open, used it
 * while iDrive booted */
static int hold(void)
{
    const long long t0 = ms_now();
    say("hold: the USB part done, the rest once %s is there (iDrive starting)", g_opt.hold);
    while (!g_stop && access(g_opt.hold, F_OK))
        usleep(100000);
    if (g_stop)
        return -1;
    say("hold: over after %lld ms", ms_now() - t0);
    if (acp_open()) {
        say("nbt_carplay: the authentication chip does not answer");
        return -1;
    }
    return 0;
}

/* nbt_keygen is making the pairing keys (the first start after an installation): until it is done the iPhone is left
 * alone. It ended without them, or never ran: they are made while pairing (cp_lockdown.c, stored_key) */
static void wait_for_keys(void)
{
    const long long t0 = ms_now();
    int waited = 0;
    while (!g_stop && (!keygen_have(g_opt.state_dir, KEYGEN_ROOT) || !keygen_have(g_opt.state_dir, KEYGEN_HOST)) &&
           keygen_running()) {
        if (!waited++)
            cp_step(STEP_USB, "CarPlay: preparing for the first use");
        sleep(1);
    }
    if (waited)
        say("keys: waited %lld ms for nbt_keygen", ms_now() - t0);
}

static int usage(void)
{
    fprintf(stderr, "usage: nbt_carplay [--stop-after usb|iap2|net|airplay|video [--seconds N]] [--pcap FILE] "
                    "[--dump FILE] [--audio-dump DIR] [--no-audio] [--no-mic] [--size WxH] [--fps N] [--knob-invert] "
                    "[--state DIR] [--fifo PATH|none] [--input PATH] [--hold FILE]\n");
    return 2;
}

int main(int argc, char** argv)
{
    static const char* steps[] = {"", "usb", "iap2", "net", "airplay", "video"};
    struct iap2_carplay cp;
    struct stream* carkit;
    char mac[20];
    pthread_t t;
    int i, r;
    setvbuf(stdout, 0, _IOLBF, 0);
    g_opt.width = 1280;
    g_opt.height = 480;       /* native 1280x480; nbt_decoder reconfigures INvVideo in-place when switching with 1280x720 Android Auto */
    g_opt.view_height = 480;
    g_opt.fps = 60;
    g_opt.width_mm = 243;     /* 10.25 inch, 8:3 */
    g_opt.height_mm = 91;
    g_opt.seconds = 15;
    g_opt.state_dir = "/var/opt/hmi/data/rw/BimmerConnectLiteRT/carplay";
    g_opt.fifo = "/fs/ram3/nbt-aa-native/annexb.fifo";
    g_opt.input = "/fs/ram3/nbt-aa-native/input.fifo";
    g_opt.audio = g_opt.mic = 1;
    g_opt.media_out = getenv("NBT_AA_MEDIA_OUT") ? getenv("NBT_AA_MEDIA_OUT") : "input_multich_0";
    g_opt.prompt_out = getenv("NBT_AA_PROMPT_OUT");
    g_opt.aux_source = getenv("NBT_AUX_SOURCE") ? (unsigned)strtoul(getenv("NBT_AUX_SOURCE"), 0, 16) : 0xf3;
    g_opt.knob_invert = getenv("NBT_KNOB_INVERT") && !strcmp(getenv("NBT_KNOB_INVERT"), "1");
    g_opt.right_hand_drive = getenv("NBT_DRIVE_SIDE") && !strcmp(getenv("NBT_DRIVE_SIDE"), "right");
    /* "Prefer rounded corners" (iDrive's Advanced page, 2026-12-03): read once per run, so it applies at the next
     * connection (cp_airplay.c, info_plist) */
    g_opt.rounded = access("/var/opt/hmi/data/rw/BimmerConnectLiteRT/carplay.rounded", F_OK) == 0;
    /* "Enable MINI screen": not in split screen; the safe area is left out, the MINI's corners are in the black margins */
    g_opt.mini = access("/var/opt/hmi/data/rw/BimmerConnectLiteRT/mini-screen", F_OK) == 0 &&
                 access("/var/opt/hmi/data/rw/BimmerConnectLiteRT/split800", F_OK) != 0;
    if (g_opt.mini)
        g_opt.rounded = 0;
    for (i = 1; i < argc; ++i) {
        const char* a = argv[i];
        const char* v = i + 1 < argc ? argv[i + 1] : 0;
        if (!strcmp(a, "--stop-after") && v) {
            unsigned k;
            for (k = 1; k < sizeof(steps) / sizeof(steps[0]) && strcmp(v, steps[k]); ++k) {
            }
            if (k == sizeof(steps) / sizeof(steps[0]))
                return usage();
            g_opt.stop_after = (int)k;
            ++i;
        } else if (!strcmp(a, "--seconds") && v) {
            g_opt.seconds = atoi(v);
            ++i;
        } else if (!strcmp(a, "--pcap") && v) {
            g_opt.pcap = v;
            ++i;
        } else if (!strcmp(a, "--dump") && v) {
            g_opt.dump = v;
            ++i;
        } else if (!strcmp(a, "--audio-dump") && v) {
            g_opt.audio_dump = v;
            ++i;
        } else if (!strcmp(a, "--state") && v) {
            g_opt.state_dir = v;
            ++i;
        } else if (!strcmp(a, "--fifo") && v) {
            g_opt.fifo = strcmp(v, "none") ? v : 0;
            ++i;
        } else if (!strcmp(a, "--input") && v) {
            g_opt.input = v;
            ++i;
        } else if (!strcmp(a, "--size") && v) {
            if (sscanf(v, "%dx%d", &g_opt.width, &g_opt.height) != 2 || g_opt.width < 320 || g_opt.height < 240)
                return usage();
            g_opt.view_height = g_opt.height < 480 ? g_opt.height : 480;
            g_opt.width_mm = (243 * g_opt.width + 640) / 1280;
            g_opt.height_mm = (91 * g_opt.height + 240) / 480;
            ++i;
        } else if (!strcmp(a, "--fps") && v) {
            g_opt.fps = atoi(v);
            ++i;
        } else if (!strcmp(a, "--hold") && v) {
            g_opt.hold = v;
            ++i;
        } else if (!strcmp(a, "--no-audio"))
            g_opt.audio = g_opt.mic = 0;
        else if (!strcmp(a, "--no-mic"))
            g_opt.mic = 0;
        else if (!strcmp(a, "--knob-invert"))
            g_opt.knob_invert = 1;
        else
            return usage();
    }
    {
        const char* bg = getenv("NBT_AA_BG_FOCUS");
        g_opt.pause_hidden = bg && !strcmp(bg, "1");
    }
    if (g_opt.fps < 15 || g_opt.fps > 60 || g_opt.seconds < 0)
        return usage();
    signal(SIGTERM, stopped);
    signal(SIGINT, stopped);
    signal(SIGPIPE, SIG_IGN);
    say("nbt_carplay: %dx%d (view %dx%d, %dx%d mm) at %d fps, state in %s%s%s", g_opt.width, g_opt.height,
        g_opt.width, g_opt.view_height, g_opt.width_mm, g_opt.height_mm, g_opt.fps, g_opt.state_dir,
        g_opt.stop_after ? ", stop after " : "",
        g_opt.stop_after ? steps[g_opt.stop_after] : "");
    tel_init();   /* "Maintain Bluetooth" unticked: the CarPlay-only call mode (cp_tel.c) */
    if (cp_random_init() || psa_crypto_init() != PSA_SUCCESS) {
        say("nbt_carplay: no random numbers");
        return 1;
    }
    cp_step(STEP_CHIP, "CarPlay: starting");
    if (!g_opt.hold && acp_open()) {
        say("nbt_carplay: the authentication chip does not answer");
        return 1;
    }
    airplay_identity();
    location_start();   /* before watch(), which polls it */
    if (pthread_create(&t, 0, watch, 0))
        return 1;
    wait_for_keys();
    car_id(g_opt.device_id);
    cp_step(STEP_USB, "CarPlay: waiting for the iPhone on USB");
    if (usb_open(&g_usb, 60))
        return 1;
    if (g_opt.pcap)
        ncm_pcap(g_opt.pcap);
    if (net_init() || ncm_start(g_usb.mac, ncm_send, 0) || pthread_create(&t, 0, ncm_rx, 0))
        return 1;
    if (g_usb.have_int)
        pthread_create(&t, 0, ncm_notify, 0);
    cp_reached(STOP_USB);
    r = -1;
    if (g_opt.hold && hold())
        goto over;
    if (g_opt.hold)
        car_id(g_opt.device_id);   /* the VIN may have come meanwhile */
    if (airplay_start(AIRPLAY_PORT))
        return 1;
    if (g_opt.audio)
        audio_start();
    if (g_opt.audio)
        tel_start();   /* the CarPlay-only call mode's call runtime (cp_tel.c) */
    input_start();
    snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x", g_usb.mac[0], g_usb.mac[1], g_usb.mac[2],
             g_usb.mac[3], g_usb.mac[4], g_usb.mac[5]);
    memset(&cp, 0, sizeof(cp));
    cp.address = ncm_address();
    cp.port = AIRPLAY_PORT;
    cp.mac = mac;
    cp.public_key = airplay_public_hex();
    cp.source_version = SOURCE_VERSION;
    cp.ncm_interface = g_usb.ncm_ctrl;
    cp_step(STEP_PAIRING, "CarPlay: connecting to the iPhone");   /* the question itself: cp_lockdown.c */
    if (!g_stop && !carkit_connect(&g_usb, &carkit)) {
        struct iap2_io io = {carkit_write, carkit_read, 0};
        io.ctx = carkit;
        r = iap2_run(&io, &cp);
    }
over:
    g_stop = 1;
    carkit_close();
    tel_stop();
    audio_stop();
    location_end();
    usb_close(&g_usb);
    say("nbt_carplay: over");
    return r ? 1 : 0;
}
