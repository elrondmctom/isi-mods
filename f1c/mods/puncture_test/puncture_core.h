/* Puncture state per wheel. No Windows or game calls, so it can be tested alone.
 * W = the game's wheel record, see claudef1/puncture-feasibility.md. */
#pragma once
#include <stdint.h>
#include <string.h>

#define W_D(w, off) (*(volatile double *)((uintptr_t)(w) + (off)))
#define W_GRIP_LAT   632
#define W_GRIP_LONG  648
#define W_DAMPING    564
#define W_RADIUS     524   /* tire radius in m, from the tire file */
#define W_LOAD       796
#define W_DEFLECTION 804
#define W_CARCASS_K  868
#define W_PRESSURE_K 876   /* pressure / carcass temperature */
#define W_PRESSURE   884   /* hot pressure */
#define W_GARAGE_P   892
#define W_STIFFNESS  900
#define W_TREAD      916
#define W_GRIP       924
#define W_WEAR_RATE  972
#define P_PER_K      0.002778858444950814   /* the game's own constant */
#define TREAD_FLAT   0.75
#define TREAD_ARMED  (0.75 + 1e-12)         /* the next worn step trips the game's flat */

enum { PT_OK, PT_LEAK, PT_ARMED, PT_FLAT };
enum { PE_NONE, PE_FLAT, PE_STUCK, PE_RESET, PE_LEAK_STOPPED };

static const int pt_fields[] = { W_STIFFNESS, W_DAMPING, W_GRIP_LAT, W_GRIP_LONG, 1100, 1108, W_PRESSURE_K };
#define PT_NF 7
/* What the game's flat does to them; the pressure factor gets an absolute value. */
static const double pt_flat_mul[PT_NF - 1] = { 0.18, 4, 0.7, 0.7, 0.7, 0.7 };

typedef struct {
    int state, stuck_said;
    double before[PT_NF];      /* healthy values */
    double p_ours, leak_t;     /* slow puncture */
    double armed_t;
} PtWheel;

static inline void pt_read(const void *w, double *v) { int i; for (i = 0; i < PT_NF; ++i) v[i] = W_D(w, pt_fields[i]); }
static inline void pt_write(void *w, const double *v) { int i; for (i = 0; i < PT_NF; ++i) W_D(w, pt_fields[i]) = v[i]; }
/* A record the game has not set up reads zero. */
static inline int pt_live(const void *w)
{
    double t = W_D(w, W_TREAD), p = W_D(w, W_PRESSURE_K), g = W_D(w, W_GARAGE_P);
    return t > TREAD_FLAT && t <= 1.0001 && p > 0 && p < 10 && g > 1 && g < 1000 && W_D(w, W_STIFFNESS) > 0;
}
static inline int pt_burst(PtWheel *s, void *w)
{
    if (s->state == PT_ARMED || s->state == PT_FLAT || !pt_live(w)) return 0;
    if (s->state == PT_OK) pt_read(w, s->before);
    else pt_write(w, s->before);               /* mid-leak: the game multiplies the healthy values */
    s->state = PT_ARMED; s->armed_t = 0; s->stuck_said = 0;
    W_D(w, W_TREAD) = TREAD_ARMED;
    return 1;
}
static inline int pt_leak(PtWheel *s, void *w)
{
    if (s->state != PT_OK || !pt_live(w)) return 0;
    pt_read(w, s->before);
    s->p_ours = W_D(w, W_PRESSURE_K); s->leak_t = 0;
    s->state = PT_LEAK;
    return 1;
}
/* Every value of the native flat, faded in: f = 0 healthy, 1 = exactly what the game's own flat leaves. */
static inline void pt_fade(PtWheel *s, void *w, double f)
{
    double v[PT_NF], end = W_D(w, W_GARAGE_P) * 0.25; int i;
    if (end > 10) end = 10;
    end *= P_PER_K; if (end > s->before[PT_NF - 1]) end = s->before[PT_NF - 1];
    for (i = 0; i < PT_NF - 1; ++i) v[i] = s->before[i] * (1 + (pt_flat_mul[i] - 1) * f);
    v[PT_NF - 1] = s->p_ours = s->before[PT_NF - 1] + (end - s->before[PT_NF - 1]) * f;
    pt_write(w, v);
}
/* Before the game's wheel step. */
static inline int pt_before(PtWheel *s, void *w, double dt, double leak_s)
{
    double left = leak_s - s->leak_t, t;
    if (s->state != PT_LEAK) return PE_NONE;
    /* Someone else rewrote the pressure: new tires, a restart or a rewind. */
    if (W_D(w, W_PRESSURE_K) != s->p_ours || !pt_live(w)) { s->state = PT_OK; return PE_LEAK_STOPPED; }
    s->leak_t += dt;
    if (dt >= left) {                                    /* at 0.75 the game's own flat no longer triggers */
        pt_fade(s, w, 1); W_D(w, W_TREAD) = TREAD_FLAT; s->state = PT_FLAT;
        return PE_FLAT;
    }
    pt_fade(s, w, s->leak_t / leak_s);
    t = W_D(w, W_TREAD); W_D(w, W_TREAD) = t + (TREAD_FLAT - t) * dt / left;   /* keeps normal wear */
    return PE_NONE;
}
/* After the game's wheel step. */
static inline int pt_after(PtWheel *s, void *w, double dt)
{
    double t = W_D(w, W_TREAD);
    if (s->state == PT_LEAK && t <= TREAD_FLAT) {        /* wear got there first: undo the game's second cut */
        pt_fade(s, w, 1); s->state = PT_FLAT; return PE_FLAT;
    }
    if (s->state == PT_ARMED) {
        if (t == TREAD_FLAT) { s->state = PT_FLAT; return PE_FLAT; }
        if (t > TREAD_ARMED) { s->state = PT_OK; return PE_RESET; }
        s->armed_t += dt;
        if (s->armed_t > 3 && !s->stuck_said) { s->stuck_said = 1; return PE_STUCK; }
    } else if (s->state == PT_FLAT && t > TREAD_FLAT) { s->state = PT_OK; return PE_RESET; }
    return PE_NONE;
}
