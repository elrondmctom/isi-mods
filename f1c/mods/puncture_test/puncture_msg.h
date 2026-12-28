/* On-screen lines, in the style of Mechanical Failures and with its own code:
 * mf_hud.h draws on the game's message strip, mf_msg.h decides which line shows
 * (4 s each, one after the other). White = what is wrong, yellow = what to do. */
#pragma once
#include "../mechanical_failures/src/mf_hud.h"
#include "../mechanical_failures/src/mf_msg.h"

#define PM_BOX       "BOX FOR TIRES"
#define PM_REMIND_MS 45000u   /* same as Mechanical Failures' instructions */
#define PM_NOTICE    0.15     /* a leak is noticed after this share of it */

typedef struct {
    MfMsgArb arb; mfh_own_t own;
    char shown[MFM_TEXT_MAX + 1];
    int told[4]; uint32_t remind, last;
} PunctureMsg;

static inline void pm_off(PunctureMsg *m)
{
    if (m->shown[0]) mfh_drop(&m->own, m->shown);
    m->shown[0] = 0; mfm_clear(&m->arb); mfh_release(&m->own);
}
/* level per wheel: 0 fine or not noticed yet, 1 losing pressure, 2 flat. out = on the circuit. */
static inline void pm_tick(PunctureMsg *m, const int *level, uint32_t now, int out)
{
    static const char *const corner[4] = { "FRONT LEFT", "FRONT RIGHT", "REAR LEFT", "REAR RIGHT" };
    char t[MFM_TEXT_MAX + 1]; const char *cur; int i, any = 0;
    if (now < m->last) { pm_off(m); memset(m->told, 0, sizeof m->told); }   /* restart or rewind */
    m->last = now;
    for (i = 0; i < 4; ++i) { if (!level[i]) m->told[i] = 0; any |= level[i]; }
    if (!out || !any) { pm_off(m); return; }
    for (i = 0; i < 4; ++i) if (level[i] > m->told[i]) {
        m->told[i] = level[i];
        wsprintfA(t, level[i] == 2 ? "PUNCTURE - %s" : "TIRE PRESSURE - %s", corner[i]);
        mfm_post(&m->arb, t, now); mfm_post(&m->arb, PM_BOX, now);
        m->remind = now + PM_REMIND_MS;
    }
    if (mfm_due(now, m->remind)) { mfm_post(&m->arb, PM_BOX, now); m->remind = now + PM_REMIND_MS; }
    mfm_tick(&m->arb, now);
    cur = mfm_current(&m->arb);
    if (m->shown[0] && (!cur || strcmp(cur, m->shown))) mfh_drop(&m->own, m->shown);
    mfh_release(&m->own);
    lstrcpynA(m->shown, cur ? cur : "", sizeof m->shown);
    if (!cur) return;
    mfh_keep(&m->own, cur, 1.5f);
    if (!strcmp(cur, PM_BOX)) for (i = 0; i < MFH_SLOTS; ++i)              /* mf_hud.h knows only its own texts */
        if (m->own.used[i] && !strcmp(m->own.text[i], cur))
            *(volatile DWORD *)MFH_AT(*(volatile uint32_t *)MFH_OUTER, i, MFH_COLOUR) = MFH_YELLOW;
}
