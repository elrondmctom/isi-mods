/* Puncture Test: a hit on one of the player's tires can puncture it, offline only.
 *
 * Hooks the game's wheel step 0x438130. The game calls it on the game thread,
 * four times per physics step, for the player's car only. The flat tire itself
 * is the game's own; this mod only lowers tread or pressure. See README.md. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>
#include "f1c_hook.h"
#include "protected_plugin_abi.h"
#include "puncture_core.h"
#include "puncture_msg.h"
#include "puncture_hit.h"

#define MOD_ID "puncture_test"
#define MOD_VERSION "0.5.0"

#define I32(a) (*(volatile int32_t *)(uintptr_t)(a))
#define GAME_STATE    I32(0x007C569Cu)      /* 5 = on track */
#define REPLAY_MODE   I32(0x008AB6E4u)      /* 2 = playback */
#define PLAYER_VEH    ((uint32_t)I32(0x007C54E8u))
#define SESSION_CLOCK (*(volatile double *)(uintptr_t)0x008AFEA0u)
#define WHEEL0        (0x007C7428u + 652u)
#define WHEEL_STRIDE  1124u
#define STEP_SITE     0x00438130u
#define HIT_CALL      0x004EC00Eu           /* the only call of the contact handler, which Mechanical Failures hooks itself */
#define HIT_FN        0x004EC1A0u
#define WHEEL_SLOT(i) (0x828 + 0x128 * (i))   /* in the physics block: 0 or byte +0x40 = 0 means the wheel is off */
#define WHEEL_POS(i)  (0x358C + 0xF8 * (i))   /* x, y, z floats, car coordinates */
#define SAMPLE_S      0.2
#define MAX_ROWS      100000

static const uint8_t g_step_sig[6] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };
static const uint8_t g_flat_sig[6] = { 0xDD, 0x9B, 0x84, 0x03, 0x00, 0x00 };   /* 0x43857B: the flat's stiffness write */
static const char *const g_name[4] = { "front left", "front right", "rear left", "rear right" };
typedef void (__attribute__((thiscall)) *StepFn)(void *, double);

static HMODULE g_module;
static char g_log[MAX_PATH], g_ini[MAX_PATH], g_csv[MAX_PATH];
static F1CDetour g_hook;
static PtWheel g_w[4];
static unsigned g_keys_prev, g_poll, g_rows;
static double g_leak_s[4], g_next_sample;
static double g_factor, g_slow_min, g_slow_max;
static int g_use_keys, g_pending[4];
static PtHit g_hit[4];
static PtCar g_car, g_car_said;
static struct { int on; double last, raw, at[3], dir[3]; } g_contact;   /* strongest contact of the current hit, for the log */
static uint64_t g_seed;
typedef char (__attribute__((thiscall)) *HitFn)(void *, float *, float *, float);
static FILE *g_out;
static PunctureMsg g_msg;

static void say(const char *f, ...)
{
    char m[400]; va_list v; FILE *h;
    va_start(v, f); vsnprintf(m, sizeof m, f, v); va_end(v);
    if (!(h = fopen(g_log, "a"))) return;
    fprintf(h, "[%.2f] %s\n", SESSION_CLOCK, m);
    fclose(h);
}
static int down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
static int focused(void) { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
static int offline(void) { uint32_t m = (uint32_t)I32(0x007CD25Cu); return m && I32(m + 0x3FC4u) == 0; }
static int allowed(void) { return GAME_STATE == 5 && REPLAY_MODE != 2 && SESSION_CLOCK < 1e8 && offline(); }
static void *wheel(int i) { return (void *)(uintptr_t)(WHEEL0 + WHEEL_STRIDE * (unsigned)i); }

static void say_fields(int i, const char *what)
{
    double v[PT_NF]; int k, same = 1;
    pt_read(wheel(i), v);
    for (k = 0; k < PT_NF; ++k) if (v[k] != g_w[i].before[k]) same = 0;
    say("%s: %s: stiffness %.0f (was %.0f), damping %.1f (%.1f), grip lat %.4f (%.4f) long %.4f (%.4f), pressure factor %.5f (%.5f)%s",
        g_name[i], what, v[0], g_w[i].before[0], v[1], g_w[i].before[1], v[2], g_w[i].before[2], v[3], g_w[i].before[3],
        v[6], g_w[i].before[6], same ? " - ALL AS BEFORE" : "");
}
static void event(int i, int e)
{
    if (e == PE_FLAT) say_fields(i, "FLAT");
    else if (e == PE_RESET) say_fields(i, "tire is good again");
    else if (e == PE_LEAK_STOPPED) say_fields(i, "leak ended, pressure was reset");
    else if (e == PE_STUCK) say("%s: the game did not make it flat within 3 s (tread %.15f, wear rate %g, load %.0f)", g_name[i],
                                W_D(wheel(i), W_TREAD), W_D(wheel(i), W_WEAR_RATE), W_D(wheel(i), W_LOAD));
}
/* Wheelbase, track and tire radius of the player's car as the game has them now. b = physics block. */
static void read_car(const uint8_t *b, PtCar *c)
{
    double x[4], z[4]; int i;
    for (i = 0; i < 4; ++i) {
        x[i] = *(const volatile float *)(b + WHEEL_POS(i)); z[i] = *(const volatile float *)(b + WHEEL_POS(i) + 8);
        c->radius[i] = ph_sane(W_D(wheel(i), W_RADIUS), 0.15, 0.8, 0.33);
    }
    c->base = ph_sane(fabs(z[0] + z[1] - z[2] - z[3]) / 2, 1.5, 6, 3.0);
    c->track[0] = ph_sane(fabs(x[0] - x[1]), 0.8, 3, 1.65); c->track[1] = ph_sane(fabs(x[2] - x[3]), 0.8, 3, 1.65);
}
/* The game's contact handler. p = the car's physics block, at = contact point in car
 * coordinates, a4 = impulse. Tire data is only changed later, in the wheel step. */
static char __attribute__((thiscall)) my_hit(void *p, float *at, float *dir, float a4)
{
    uint8_t *b = p; char r; int i, k, mine; double pos[3] = { at[0], at[1], at[2] }, d[3] = { dir[0], dir[1], dir[2] }, raw = fabs(a4), now = SESSION_CLOCK;
#define P_F(o) (*(volatile float *)(b + (o)))
    /* the game's own "this car can be damaged" test */
    mine = *(uint32_t *)b == PLAYER_VEH && !*(volatile uint8_t *)0x007C749Fu && !(b[0x3440] && *(volatile uint8_t *)0x007C74A4u) &&
           *(int32_t *)(b + 0x32BC) == 0 && I32(0x007D0014u) > 0 && allowed();
    r = ((HitFn)HIT_FN)(p, at, dir, a4);
    if (!mine) return r;
    read_car(b, &g_car);
    if (!g_contact.on || now < g_contact.last || now - g_contact.last > PH_GAP_S) { g_contact.on = 1; g_contact.raw = -1; }
    g_contact.last = now;
    if (raw > g_contact.raw) { g_contact.raw = raw; memcpy(g_contact.at, pos, sizeof pos); memcpy(g_contact.dir, d, sizeof d); }
    for (i = 0; i < 4; ++i) {
        uint8_t *slot = b + WHEEL_SLOT(i); double s;
        if (!*(uint32_t *)slot || !slot[0x40]) { g_pending[i] = 0; g_w[i].state = PT_OK; continue; }   /* wheel is off */
        s = raw * ph_share(pos, d, P_F(WHEEL_POS(i)), P_F(WHEEL_POS(i) + 8), g_car.base, g_car.track[i / 2], g_car.radius[i]);
        if (s > 0 && (k = ph_contact(&g_hit[i], &g_seed, now, s, g_factor))) g_pending[i] = k;
    }
    return r;
#undef P_F
}
static void hits(void)
{
    int i, k, ok;
    if (g_contact.on && (SESSION_CLOCK < g_contact.last || SESSION_CLOCK - g_contact.last > PH_GAP_S)) {
        double n = g_contact.raw > 0 ? g_contact.raw : 1;
        g_contact.on = 0;
        if (fabs(g_car.base - g_car_said.base) + fabs(g_car.track[0] - g_car_said.track[0]) + fabs(g_car.track[1] - g_car_said.track[1]) +
            fabs(g_car.radius[0] - g_car_said.radius[0]) + fabs(g_car.radius[2] - g_car_said.radius[2]) > 0.02) {
            g_car_said = g_car;
            say("car: wheelbase %.2f m, track %.2f front %.2f rear, tire radius %.3f front %.3f rear", g_car.base, g_car.track[0], g_car.track[1], g_car.radius[0], g_car.radius[2]);
        }
        if (g_contact.raw >= 100) say("contact: strength %.0f at %.2f sideways, %.2f up, %.2f along; push %.2f %.2f %.2f", g_contact.raw,
            g_contact.at[0], g_contact.at[1], g_contact.at[2], g_contact.dir[0] / n, g_contact.dir[1] / n, g_contact.dir[2] / n);
    }
    for (i = 0; i < 4; ++i) {
        PtHit *h = &g_hit[i];
        if ((k = g_pending[i])) {
            g_pending[i] = 0;
            if (k == PH_SLOW && g_w[i].state == PT_OK) g_leak_s[i] = g_slow_min * pow(g_slow_max / g_slow_min, h->len);
            ok = k == PH_SUDDEN ? pt_burst(&g_w[i], wheel(i)) : pt_leak(&g_w[i], wheel(i));
            if (ok && k == PH_SLOW) say("%s: hit, slow puncture, flat in %.0f s", g_name[i], g_leak_s[i]);
            else say("%s: hit, %s puncture%s", g_name[i], k == PH_SLOW ? "slow" : "sudden", ok ? "" : ", but it is already punctured");
        }
        if (h->active && (SESSION_CLOCK < h->last || SESSION_CLOCK - h->last > PH_GAP_S)) {
            h->active = 0;
            if (h->peak >= 300) say("%s: hit over, strength %.0f, chance %.1f %%, %s", g_name[i], h->peak, 100 * fmin(1, ph_chance(h->peak) * g_factor), h->done ? "punctured" : "tire held");
        }
    }
}
static void keys(void)
{
    unsigned now = 0, edge; int k;
    if (down(VK_CONTROL) && down(VK_SHIFT) && focused())
        for (k = 0; k < 8; ++k) if (down('1' + k)) now |= 1u << k;
    edge = now & ~g_keys_prev; g_keys_prev = now;
    if (!edge) return;
    if (!allowed()) { say("key ignored: not on track, a replay, or online"); return; }
    for (k = 0; k < 8; ++k) if (edge & (1u << k)) {
        int i = k & 3, slow = k > 3, ok;
        if (slow && g_w[i].state == PT_OK) g_leak_s[i] = 60;
        ok = slow ? pt_leak(&g_w[i], wheel(i)) : pt_burst(&g_w[i], wheel(i));
        say("%s: %s puncture %s (tread %.4f, pressure %.1f)", g_name[i], slow ? "slow" : "sudden", ok ? "started" : "refused",
            W_D(wheel(i), W_TREAD), W_D(wheel(i), W_PRESSURE));
    }
}
/* The same "out on the circuit" rule as Mechanical Failures: not in the pit lane, box, garage or a menu. */
static int on_circuit(void)
{
    static int out;
    uint32_t p = PLAYER_VEH; int ps;
    if (p <= 0x10000u || !allowed() || *(volatile uint8_t *)0x007CE254u) return out = 0;
    ps = I32(p + 0x3450u);                             /* 2 pit lane, 3 box; 4 can stick after a garage start */
    if (ps == 2 || ps == 3) out = 0;
    else if (ps == 0 || ps == 1 || *(volatile float *)(uintptr_t)(p + 0x4440u) > 25) out = 1;
    return out;
}
static void messages(void)
{
    int level[4], i; double c = SESSION_CLOCK; char before[sizeof g_msg.shown];
    for (i = 0; i < 4; ++i)
        level[i] = g_w[i].state == PT_FLAT ? 2 : g_w[i].state == PT_LEAK && g_w[i].leak_t >= PM_NOTICE * g_leak_s[i];
    strcpy(before, g_msg.shown);
    pm_tick(&g_msg, level, c > 0 && c < 4e6 ? (uint32_t)(c * 1000) : 0, on_circuit());
    if (g_msg.shown[0] && strcmp(before, g_msg.shown)) say("on screen: %s", g_msg.shown);
}
static void sample(void)
{
    double c = SESSION_CLOCK, v = -1; uint32_t p = PLAYER_VEH; int i;
    if (c >= g_next_sample - 10 && c < g_next_sample) return;      /* a jump back restarts sampling */
    g_next_sample = c + SAMPLE_S;
    if (!g_out || g_rows >= MAX_ROWS || GAME_STATE != 5) return;
    if (p > 0x10000u) v = *(volatile float *)(uintptr_t)(p + 0x4440u) * 3.6;
    fprintf(g_out, "%.2f,%.1f", c, v);
    for (i = 0; i < 4; ++i) {
        void *w = wheel(i);
        fprintf(g_out, ",%d,%.5f,%.1f,%.4f,%.0f,%.2f,%.1f", g_w[i].state, W_D(w, W_TREAD), W_D(w, W_PRESSURE), W_D(w, W_GRIP),
                W_D(w, W_LOAD), W_D(w, W_DEFLECTION) * 1000, W_D(w, W_CARCASS_K) - 273.16);
    }
    fputc('\n', g_out);
    if (++g_rows % 5 == 0) fflush(g_out);
}
static void __attribute__((thiscall)) my_step(void *self, double dt)
{
    uint32_t off = (uint32_t)(uintptr_t)self - WHEEL0;
    int i = off % WHEEL_STRIDE == 0 && off / WHEEL_STRIDE < 4 ? (int)(off / WHEEL_STRIDE) : -1, e;
    if (i == 0 && ++g_poll % 8 == 0) { if (g_use_keys) keys(); hits(); messages(); sample(); }
    if (i >= 0 && (e = pt_before(&g_w[i], self, dt, g_leak_s[i]))) event(i, e);
    ((StepFn)g_hook.trampoline)(self, dt);
    if (i >= 0 && (e = pt_after(&g_w[i], self, dt))) event(i, e);
}

static void sibling(char *out, const char *name)
{
    char *s; GetModuleFileNameA(g_module, out, MAX_PATH);
    if ((s = strrchr(out, '\\'))) lstrcpynA(s + 1, name, (int)(MAX_PATH - (s + 1 - out)));
}
static int hook_hits(void)
{
    static const uint8_t was[5] = { 0xE8, 0x8D, 0x01, 0x00, 0x00 };
    int32_t rel = (int32_t)((uint32_t)(uintptr_t)my_hit - (HIT_CALL + 5)); DWORD old;
    if (memcmp((void *)HIT_CALL, was, 5) || !VirtualProtect((void *)HIT_CALL, 5, PAGE_EXECUTE_READWRITE, &old)) return 0;
    memcpy((void *)(HIT_CALL + 1), &rel, 4);
    VirtualProtect((void *)HIT_CALL, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void *)HIT_CALL, 5);
    return 1;
}
static int setting(const char *name, int def, int lo, int hi)
{
    int v = (int)GetPrivateProfileIntA("Puncture", name, def, g_ini);
    return v < lo ? lo : v > hi ? hi : v;
}
static int start(void)
{
    int i;
    sibling(g_log, MOD_ID "_log.txt"); sibling(g_ini, MOD_ID ".ini"); sibling(g_csv, MOD_ID "_data.csv");
    DeleteFileA(g_log);
    if (!GetPrivateProfileIntA("Puncture", "Enabled", 1, g_ini)) { say("disabled in " MOD_ID ".ini"); return 0; }
    { LARGE_INTEGER q; QueryPerformanceCounter(&q); g_seed = ((uint64_t)q.QuadPart * 0x9E3779B97F4A7C15ull) ^ GetTickCount() ^ 1; if (!g_seed) g_seed = 1; }
    g_factor = setting("ChancePercent", 100, 0, 10000) * 0.01;
    g_slow_min = setting("SlowMinSeconds", 30, 5, 3600); g_slow_max = setting("SlowMaxSeconds", 240, 5, 3600);
    if (g_slow_max < g_slow_min) g_slow_max = g_slow_min;
    g_use_keys = setting("Keys", 0, 0, 1);
    if (memcmp((void *)0x0043857Bu, g_flat_sig, sizeof g_flat_sig)) { say("refused: unexpected game program"); return 0; }
    if (f1c_detour_install_internal(&g_hook, (void *)STEP_SITE, my_step, g_step_sig, sizeof g_step_sig, 1) != F1C_DETOUR_OK) {
        say("refused: wheel step hook failed"); return 0;
    }
    if (!hook_hits()) say("no punctures from hits: unexpected game program");
    if ((g_out = fopen(g_csv, "w"))) {
        fputs("clock_s,speed_kmh", g_out);
        for (i = 0; i < 4; ++i) { static const char *const n[4] = { "fl", "fr", "rl", "rr" };
            fprintf(g_out, ",%s_state,%s_tread,%s_pressure,%s_grip,%s_load,%s_deflection_mm,%s_carcass_c", n[i], n[i], n[i], n[i], n[i], n[i], n[i]); }
        fputc('\n', g_out);
    }
    say("Puncture Test " MOD_VERSION " ready: punctures from hits, chance x %.2f, slow ones take %.0f to %.0f s, keys %s", g_factor, g_slow_min, g_slow_max, g_use_keys ? "on" : "off");
    return 1;
}
static int host_ok(const LightLoaderProtectedHostV2 *h)
{
    LightLoaderProofProc proof;
    if (!h || h->size < sizeof *h || h->magic != LLP_ABI_MAGIC || h->process_id != GetCurrentProcessId() ||
        !h->loader_module || h->loader_module != GetModuleHandleW(L"dinput8.dll") || h->abi_version < LLP_ABI_VERSION ||
        h->product_id != LLP_PRODUCT_ID || h->seal != LightLoaderHostSeal(h)) return 0;
    proof = (LightLoaderProofProc)(void *)GetProcAddress(h->loader_module, LLP_PROOF_NAME);
    return proof && proof(LightLoaderProofChallenge(h)) == h->proof;
}
__declspec(dllexport) BOOL __cdecl rfe_1d3b7a91(const LightLoaderProtectedHostV2 *host)
{
    static LONG once;
    if (!host_ok(host) || InterlockedExchange(&once, 1)) return FALSE;
    return start();
}
BOOL WINAPI DllMain(HINSTANCE m, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { g_module = m; DisableThreadLibraryCalls(m); }
    return TRUE;
}
