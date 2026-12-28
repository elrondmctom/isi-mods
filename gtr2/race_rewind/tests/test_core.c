/* From f1c/mods/race_rewind/tests; here the engine also gets its work in random small slices.
 * Randomised model test: every restore must match an independent full copy. */
#include "../snap_core.h"
#include "../page_track.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define NB 3000
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d seed %u step %d\n", __LINE__, seed, step); return 1; } } while (0)
typedef struct { uint8_t *p; uint32_t n; } B;
typedef struct { uint32_t seq; uint8_t *st; B b[NB]; uint8_t *copy[NB]; } Model;
static uint8_t st[200000], pins[64];
static B live[NB];
static HANDLE gh;
static long real_frees, allocs;
static void rf(void *p) { ++real_frees; if (!HeapFree(gh, 0, p)) { puts("FAIL real free"); exit(2); } }
static void mdl_free(Model *m) { int i; for (i = 0; i < NB; ++i) free(m->copy[i]); free(m->st); memset(m, 0, sizeof *m); }
static unsigned rnd(void) { return ((unsigned)rand() << 15) ^ (unsigned)rand(); }
static Snap s;
static uint8_t page[TR_PAGES];
static unsigned regs, wr, skipped;
static int acc;
static Model md[SN_MAX];
static int left, bystore, usedpre, pres;
static void clean(void) { unsigned a, b; tr_query(page, 1, &a, &b); acc = 0; }
int main(int argc, char **argv)
{
    unsigned seed = argc > 1 ? (unsigned)atoi(argv[1]) : 1; int step, i, restores = 0, revived = 0; uint32_t u[4] = {0};
    sn_threads(seed % 2 ? 3 : 0);
    int track = seed % 4 >= 2;
    if (track) { CHECK((step = -2, tr_init())); s.page = page; }
    srand(seed); gh = HeapCreate(0, 0, 0);
    s.nstat = 2; s.stat[0] = (SnRange){ st, 100001 }; s.stat[1] = (SnRange){ st + 120000, 5000 };
    s.npin = 1; s.pin[0] = (SnRange){ pins, sizeof pins };
    CHECK((step = -1, sn_arm(&s, 8, 64u << 20, rf)));
    for (step = 0; step < 1500; ++step) {
        sn_trim(&s, rnd() % 60);
        if (track && !s.pre && rnd() % 2) { tr_query(page, !acc, &regs, &wr); acc = 1; if (rnd() % 2) sn_pre(&s); }
        for (i = 0; i < 120; ++i) {
            if (rnd() % 8 == 0) sn_pre_work(&s, 0.02);
            if (seed % 3 && rnd() % 8 == 0) { if (!sn_work(&s, rnd() % 4 ? 0 : 0.02)) ++left; else ++bystore; CHECK(!s.failed); }
            unsigned k = rnd() % NB, r = rnd() % 10;
            if (!live[k].p) {
                live[k].n = rnd() % 300 ? rnd() % 5000 : 500000 + rnd() % 400000; tr_enter(); live[k].p = HeapAlloc(gh, 0, live[k].n); tr_leave(); ++allocs;
                if (rnd() % 4) memset(live[k].p, (int)rnd(), live[k].n);
                CHECK(sn_add_block(&s, live[k].p, live[k].n));
            } else if (r < 3) { CHECK(sn_free_block(&s, live[k].p)); live[k].p = NULL; }
            else if (live[k].n) live[k].p[rnd() % live[k].n] = (uint8_t)rnd();
            st[rnd() % sizeof st] = (uint8_t)rnd();
        }
        if (rnd() % 3) {
            Model *m = &md[s.next % SN_MAX]; mdl_free(m);
            m->seq = s.next; m->st = malloc(sizeof st); memcpy(m->st, st, sizeof st);
            for (i = 0; i < NB; ++i) if (live[i].p) { m->b[i] = live[i]; m->copy[i] = malloc(live[i].n + 1); memcpy(m->copy[i], live[i].p, live[i].n); }
            if (track && s.pre && seed % 2 == 0) { sn_pre_done(&s, page); usedpre = 1; ++pres; }
            if (track) { tr_query(page, !acc, &regs, &wr); acc = 0; for (i = 0; i < NB; ++i) if (live[i].p) skipped += page[(uintptr_t)live[i].p >> 12] == 1; }
            if (!usedpre) CHECK(!track || sn_verify(&s) == 0);
            usedpre = 0;
            CHECK(sn_capture(&s, step, u));
            CHECK(s.next - s.oldest <= 8);
        } else if (s.next > s.oldest) {
            uint32_t k = s.oldest + rnd() % (s.next - s.oldest); Model *m = &md[k % SN_MAX];
            int pin = -1;
            memset(pins, 0, sizeof pins);
            for (i = 0; i < NB; ++i) if (live[i].p && live[i].n && (rnd() % 500) == 0) { pin = i; memcpy(pins + 8, &live[i].p, 4); break; }
            uint8_t *pp = pin >= 0 ? live[pin].p : NULL; uint32_t pn = pin >= 0 ? live[pin].n : 0;
            uint8_t *pc = malloc(pn + 1); if (pp) memcpy(pc, pp, pn);
            CHECK(m->seq == k); if (track) { tr_query(page, !acc, &regs, &wr); acc = 1; if (seed % 8 >= 4) s.after_restore = clean; CHECK(sn_verify(&s) == 0); } CHECK(sn_restore(&s, k)); ++restores;
            CHECK(!memcmp(st, m->st, 100001) && !memcmp(st + 120000, m->st + 120000, 5000));
            if (pp) CHECK(!memcmp(pp, pc, pn));               /* pinned stays live */
            for (i = 0; i < NB; ++i) {
                if (m->b[i].p && live[i].p != m->b[i].p) ++revived;
                if (m->b[i].p && m->b[i].p != pp) CHECK(!memcmp(m->b[i].p, m->copy[i], m->b[i].n));
            }
            if (pp) { int kept = 0; for (i = 0; i < NB; ++i) kept |= m->b[i].p == pp; if (!kept) CHECK(sn_free_block(&s, pp)); }
            for (i = 0; i < NB; ++i) live[i] = m->b[i];
            free(pc); CHECK(HeapValidate(gh, 0, NULL));
        }
    }
    CHECK(restores > 200 && revived > 1000 && (!track || skipped > 10000));
    sn_disarm(&s);
    { long nlive = 0; for (i = 0; i < NB; ++i) if (live[i].p) ++nlive; CHECK(real_frees + nlive == allocs); }
    printf("PASS seed %u (%d slices left work, %d did not, %d copied early): %d restores, %d revived blocks, no leaks, tracking %s (%u skips, %u regions)\n", seed, left, bystore, pres, restores, revived, track ? "on" : "off", skipped, regs);
    return 0;
}
