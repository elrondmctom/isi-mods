/* Chance of a puncture from a hit on a tire. No Windows or game calls.
 *
 * One roll per hit, not per contact: a crash or a scrape along a wall is many
 * contacts in a row. The roll is drawn at the first one, and the tire goes when
 * the strongest contact so far is strong enough for it.
 * Strength = the game's contact impulse, about newton seconds: 600 = a 600 kg
 * car changes speed by 1 m/s. */
#pragma once
#include <stdint.h>
#include <math.h>

#define PH_GAP_S 0.5              /* this long without contact = the next hit is a new one */
enum { PH_NOTHING, PH_SLOW, PH_SUDDEN };

typedef struct { int active, done; double last, peak, roll, kind, len; } PtHit;

static inline double ph_line(const double (*t)[2], int n, double x)
{
    int i;
    if (x <= t[0][0]) return t[0][1];
    for (i = 1; i < n; ++i) if (x < t[i][0])
        return t[i-1][1] + (t[i][1] - t[i-1][1]) * (x - t[i-1][0]) / (t[i][0] - t[i-1][0]);
    return t[n-1][1];
}
/* Judgement, not measured data: rubbing is harmless, a firm wheel to wheel hit
 * now and then costs a tire, a heavy crash usually does. */
static inline double ph_chance(double s)
{
    static const double t[][2] = { {300, 0}, {800, .03}, {1600, .10}, {3000, .25}, {6000, .50}, {10000, .75} };
    return ph_line(t, 6, s);
}
/* Light hits mostly cut the tire a little, hard ones tear it open. */
static inline double ph_sudden_share(double s)
{
    static const double t[][2] = { {800, .30}, {6000, .80} };
    return ph_line(t, 2, s);
}
/* Part of the hit that a tire takes, 0 to 1. Car coordinates in m: x sideways, y up, z along the car.
 * The distances are the car's own, so it fits a 1950 car as well as a 2022 one. Full strength up to
 * 1.5 tire radii from the wheel center, then falling. A hit from the side fades out at the other
 * axle (the tires are the widest part), any other hit at one track width.
 * The game's own formula for breaking wheels was too narrow: most contacts are at the corners of the car. */
typedef struct { double base, track[2], radius[4]; } PtCar;            /* track: front, rear */
static inline double ph_share(const double *at, const double *dir, double wx, double wz, double base, double track, double radius)
{
    double n = sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]), dx = at[0] - wx, dz = fabs(at[2] - wz), full = 1.5 * radius, s;
    if (!(n > 0) || fabs(dir[1]) > 0.7 * n) return 0;                     /* car floor on the ground */
    if (fabs(dir[0]) > 0.7 * n) s = at[0] * wx > 0 ? 1 - (dz - full) / (base - full) : 0;
    else s = 1 - (sqrt(dx * dx + dz * dz) - full) / (track - full);
    return s < 0 ? 0 : s > 1 ? 1 : s;
}
/* A value that cannot be right is replaced by that of a usual car. */
static inline double ph_sane(double v, double lo, double hi, double usual) { return v >= lo && v <= hi ? v : usual; }
static inline double ph_rnd(uint64_t *s) { uint64_t x = *s; x ^= x << 13; x ^= x >> 7; x ^= x << 17; *s = x; return (double)(x >> 11) / 9007199254740992.0; }

static inline int ph_contact(PtHit *h, uint64_t *seed, double now, double strength, double factor)
{
    if (!h->active || now < h->last || now - h->last > PH_GAP_S) {
        h->active = 1; h->done = 0; h->peak = 0;
        h->roll = ph_rnd(seed); h->kind = ph_rnd(seed); h->len = ph_rnd(seed);
    }
    h->last = now;
    if (strength > h->peak) h->peak = strength;
    if (h->done || h->roll >= ph_chance(h->peak) * factor) return PH_NOTHING;
    h->done = 1;
    return h->kind < ph_sudden_share(h->peak) ? PH_SUDDEN : PH_SLOW;
}
