/* aa_heading.h: the car's heading for Android Auto, read the way the car counts it.
 * SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Valentin Radu
 *
 * The plugin's line (/fs/ram3/bcl-gps, aa_entry_plugin.cpp gpsLine) takes the car's heading number as degrees
 * counter-clockwise, and stays so: nbt_carplay takes the number back out of it. This is nbt_carplay's check
 * (cp_location.c, "the heading") for Android Auto: the car's number is taken back out of the line and read the way that
 * fits the way driven, with the same ways of counting, the same straight pieces (25 m forwards within 10 s, the number
 * steady) and the same rule (another way only when it fits clearly better after 3 pieces, the way driven itself when none
 * fits); before that, 0..255 counter-clockwise as cp_location.h has it for iDrive 4. A copy of those rules, not shared:
 * cp_location.c keeps its own in struct loc; test_aa_heading_host.cpp holds both to the same results.
 * As nbt_carplay: a line without a heading goes out with the last one known, none before the first. Pure: no files, no
 * clock, no log; plain C that compiles as C++ too.
 */
#ifndef NBT_AA_HEADING_H
#define NBT_AA_HEADING_H

#include <math.h>
#include <stdio.h>
#include <string.h>

/* the ways of counting, in the order of cp_location.h's LOC_H_*; AH_WAY: none fits, the way driven is sent */
enum { AH_256, AH_DEG, AH_256_CW, AH_DEG_CW, AH_WAY };
enum {
    AH_LEG_M = 25,       /* a straight piece of the way to check the heading against, driven within AH_LEG_MS */
    AH_LEG_MS = 10000,
    AH_CHECKS = 3        /* pieces before another way of counting is taken */
};

struct aa_heading {
    double course;                 /* the last one sent, degrees clockwise; < 0 none */
    int heading;                   /* AH_* in use */
    int degrees;                   /* a number above 255 came: not 0..255 */
    double way;                    /* the direction driven, from the positions; < 0 not known */
    double off[4], weight;         /* each way of counting: how far off the way driven, recent ones more */
    unsigned checks;
    struct { int on; long long at; int lat_e7, lon_e7; double raw; } leg;
};

static inline void aa_heading_init(struct aa_heading* h)
{
    memset(h, 0, sizeof(*h));
    h->course = h->way = -1;
    h->heading = AH_256;
}

static inline double ah_apart(double a, double b)   /* 0..180 */
{
    const double d = fabs(fmod(a - b, 360.0));
    return d > 180 ? 360 - d : d;
}

/* the car's number as a course, clockwise from north */
static inline double ah_as(double raw, int how)
{
    const double turn = how == AH_256 || how == AH_256_CW ? raw * 1.40625 : raw;
    return fmod(how == AH_256 || how == AH_DEG ? 720.0 - turn : turn, 360.0);
}

static inline void ah_use(struct aa_heading* h, int how)
{
    if (h->heading == how)
        return;
    h->heading = how;
    h->course = -1;
}

/* a straight piece driven forwards: where the positions went against each way of counting the heading */
static inline void ah_check(struct aa_heading* h, long long at, int lat_e7, int lon_e7, double speed, double raw,
                            int reverse)
{
    const double y = ((double)lat_e7 - h->leg.lat_e7) * 1e-7 * 111194.93,
                 x = ((double)lon_e7 - h->leg.lon_e7) * 1e-7 * 111194.93 * cos(lat_e7 * 1e-7 * 0.017453292519943295);
    int i, best = -1;
    if (reverse || (speed >= 0 && speed < 2)) {
        h->leg.on = 0;
        return;
    }
    if (h->leg.on && at - h->leg.at <= AH_LEG_MS && (raw < 0 || ah_apart(raw * 1.40625, h->leg.raw * 1.40625) <= 8)) {
        if (x * x + y * y < (double)AH_LEG_M * AH_LEG_M)
            return;
        h->way = fmod(atan2(x, y) * 57.29577951308232 + 360.0, 360.0);
        if (raw >= 0) {
            h->weight = h->weight * 0.9 + 1;
            ++h->checks;
            for (i = 0; i < 4; ++i) {
                h->off[i] = h->off[i] * 0.9 + ah_apart(ah_as((raw + h->leg.raw) / 2, i), h->way);
                if (!(h->degrees && (i == AH_256 || i == AH_256_CW)) && (best < 0 || h->off[i] < h->off[best]))
                    best = i;
            }
            if (h->checks >= AH_CHECKS) {
                if (h->off[best] > 30 * h->weight)
                    ah_use(h, AH_WAY);
                else if (h->heading == AH_WAY || h->off[best] + 10 * h->weight < h->off[h->heading])
                    ah_use(h, best);   /* clearly better: near north and south several fit */
            }
        }
    }
    h->leg.on = 1;
    h->leg.at = at;
    h->leg.lat_e7 = lat_e7;
    h->leg.lon_e7 = lon_e7;
    h->leg.raw = raw;
}

/* the bearing to send now (also between lines): 1 with it in *bearing_e6, 0 = none known */
static inline int aa_heading_bearing(const struct aa_heading* h, int* bearing_e6)
{
    *bearing_e6 = h->course >= 0 ? (int)(floor(h->course * 1e6 + 0.5)) % 360000000 : 0;
    return h->course >= 0;
}

/* A new line of the plugin's, its seven numbers (latE7 lonE7 mm/s bearingE6 hasBearing cm hasAltitude), at "at"
 * (monotonic ms); reverse: the car drives backwards (the gear is R). Returns 1 with the bearing to send in *bearing_e6
 * (degrees clockwise x 1e6), 0 = none known. */
static inline int aa_heading_line(struct aa_heading* h, long long at, const int v[7], int reverse, int* bearing_e6)
{
    const double course = v[4] == 1 && v[3] >= 0 && v[3] <= 360000000 ? v[3] / 1e6 : -1;   /* as nbt_carplay reads it */
    const double raw = course < 0 ? -1 : course > 0 ? 360.0 - course : 0;                    /* the car's own number */
    double c = course;
    if (raw > 255.5 && !h->degrees) {
        h->degrees = 1;
        if (h->heading == AH_256)
            ah_use(h, AH_DEG);
    }
    ah_check(h, at, v[0], v[1], v[2] < 0 ? -1 : v[2] / 1000.0, raw, reverse);
    if (h->heading == AH_WAY)
        c = h->way;
    else if (raw >= 0)
        c = ah_as(raw, h->heading);
    if (c >= 0)
        h->course = c;
    return aa_heading_bearing(h, bearing_e6);
}

/* the gear from the plugin's /fs/ram3/bcl-vehicle ("g <ms> <letter>"): 1 = R. A gear not known ("?", a manual
 * gearbox) counts as forwards, as nbt_carplay has it without the wheels' direction from the MOST bus. */
static inline int aa_heading_reverse(const char* vehicle)
{
    const char* p = vehicle;
    long long ms;
    char g;
    while (p && *p) {
        if (p[0] == 'g' && sscanf(p, "g %lld %c", &ms, &g) == 2)
            return g == 'R';
        if ((p = strchr(p, '\n')) != 0)
            ++p;
    }
    return 0;
}

/* For the log, never a heading: 1 with a line in out when the way of counting is first settled (AH_CHECKS pieces)
 * or changed since *said (-1 at the start). */
static inline int aa_heading_said(const struct aa_heading* h, int* said, char* out, unsigned size)
{
    static const char* const how[] = {"0..255 counter-clockwise", "degrees counter-clockwise", "0..255 clockwise",
                                       "degrees clockwise", "not used, the way driven instead"};
    if (h->heading == *said || (*said < 0 && h->heading == AH_256 && h->checks < AH_CHECKS))
        return 0;
    *said = h->heading;
    if (h->heading == AH_WAY)
        snprintf(out, size, "the car's heading: %s (no way of counting fits, %u checks)", how[AH_WAY], h->checks);
    else if (h->checks)
        snprintf(out, size, "the car's heading: %s, %.0f degrees off the way driven on average in %u checks",
                 how[h->heading], h->off[h->heading] / h->weight, h->checks);
    else
        snprintf(out, size, "the car's heading: %s (a number above 255 came), not checked yet", how[h->heading]);
    return 1;
}

#endif
