/* Race Rewind: Ctrl+Shift+R jumps an offline race back in time.
 *
 * Everything runs on the game thread at one point of the frame: the entry of
 * sub_4FA7E0 (after rendering, before the clock advances). A snapshot covers
 * the engine's static data and its private CRT heap. See README.md. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>
#include "f1c_hook.h"
#include "protected_plugin_abi.h"
#include "snap_core.h"
#include "page_track.h"

#define MOD_ID "race_rewind"
#define MOD_VERSION "0.3.0"

#define I32(a) (*(volatile int32_t *)(uintptr_t)(a))
#define U8(a)  (*(volatile uint8_t *)(uintptr_t)(a))
#define SESSION_TYPE  I32(0x007C56A4u)      /* 7 = race */
#define GAME_STATE    I32(0x007C569Cu)      /* 5 = on track */
#define RACE_PHASE    I32(0x007C56A8u)      /* 5 = green */
#define PAUSED        U8(0x007C56ACu)
#define REPLAY_MODE   I32(0x008AB6E4u)      /* 1 = recording, 2 = playback */
#define REPLAY_OBJ    I32(0x008AB6ECu)
#define SESSION_CLOCK (*(volatile double *)(uintptr_t)0x008AFEA0u)
#define GAME_HEAP     (*(HANDLE volatile *)(uintptr_t)0x008D4904u)
#define HEAP_MODE     I32(0x008D4908u)      /* 1 = plain HeapAlloc */

typedef struct { uint32_t a; uint8_t n, b[10]; } Sig;
static const Sig g_sigs[] = {
    { 0x004FA7E0u, 10, {0x57,0x8B,0xF9,0x6A,0x1D,0xB9,0x94,0xA5,0x7C,0x00} }, /* frame end      */
    { 0x0044F460u, 8,  {0x56,0x8B,0xF1,0xB9,0x3C,0xA4,0x5E,0x00} },           /* key query      */
    { 0x0045BD10u, 8,  {0xA1,0xE4,0x02,0x7D,0x00,0x83,0xEC,0x50} },           /* screen message */
    { 0x0042D210u, 9,  {0x8A,0x44,0x24,0x04,0x84,0xC0,0x88,0x41,0x10} },      /* set pause      */
    { 0x004C8D60u, 6,  {0x8B,0x0D,0xC4,0xC4,0x8A,0x00} },                     /* sound pause    */
    { 0x004C8D70u, 6,  {0x8B,0x0D,0xC4,0xC4,0x8A,0x00} },                     /* sound resume   */
    { 0x0058C724u, 7,  {0x56,0x8B,0x74,0x24,0x08,0x3B,0x35} },                /* _lseek         */
    { 0x00587F64u, 1,  {0x55} },                                              /* fseek          */
    { 0x004059F0u, 8,  {0x56,0x8B,0xF1,0x8B,0x46,0x58,0x85,0xC0} },           /* sound: stop    */
    { 0x00406700u, 8,  {0x53,0x56,0x8B,0xF1,0x8B,0x46,0x50,0x32} },           /* stream: state  */
};
typedef char (__attribute__((thiscall)) *FrameFn)(void *);
typedef char (__attribute__((thiscall)) *KeyFn)(void *, int);
typedef char (__attribute__((thiscall)) *TextFn)(void *, const char *, int, int);
typedef char (__attribute__((thiscall)) *PauseFn)(void *, char);
typedef int  (__cdecl *VoidFn)(void);
typedef int  (__cdecl *SeekFn)(void *, int, int);
typedef int  (__cdecl *LseekFn)(int, int, int);

static HMODULE g_module;
static char g_log[MAX_PATH], g_ini[MAX_PATH];
static F1CDetour g_frame_hook, g_key_hook;
static CRITICAL_SECTION g_cs;
static Snap g_s;
static double g_last_capture, g_interval, g_min_back;
static uint32_t g_keep, g_undo_mb, g_last_restored, g_allocs, g_frees;
static uint32_t g_first;                                /* first point after the start, 0 = not started */
static uint8_t *g_page;
static unsigned g_regions, g_written;
static int g_page_open;                                  /* table already holds writes since the last point */
static double g_early_ms;
static void read_pages(void) { if (g_page) { tr_query(g_page, !g_page_open, &g_regions, &g_written); g_page_open = 1; } }
static int g_holding, g_hot_prev, g_failed_session, g_keys_clear;
static char g_msg[80];
static double g_qpc_ms;

static LPVOID (WINAPI *r_HeapAlloc)(HANDLE, DWORD, SIZE_T);
static BOOL   (WINAPI *r_HeapFree)(HANDLE, DWORD, LPVOID);
static LPVOID (WINAPI *r_HeapReAlloc)(HANDLE, DWORD, LPVOID, SIZE_T);
static void *(__stdcall *r_open_stream)(void *, const char *, int);
static void  (__stdcall *r_close_stream)(void *);
static void  (__stdcall *r_release_sample)(void *);
static void  (__stdcall *r_pause_stream)(void *, int);

static void say(const char *f, ...)
{
    char m[400]; va_list v; FILE *h;
    va_start(v, f); vsnprintf(m, sizeof m, f, v); va_end(v);
    if (!(h = fopen(g_log, "a"))) return;
    fprintf(h, "[%lu] %s\n", (unsigned long)GetTickCount(), m);
    fclose(h);
}
static double now_ms(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)t.QuadPart * g_qpc_ms; }

/* ---- audio handles: closing is held back like a heap free --------------- */
typedef struct { void *h; uint32_t birth, death; int stream, ended; } Snd;
static Snd g_snd[256];
static unsigned g_nsnd;
static void snd_close(Snd *x) { if (x->stream) r_close_stream(x->h); else r_release_sample(x->h); *x = g_snd[--g_nsnd]; }
/* The game's stream objects: list at driver +0x18; handle at [3], state at [19]
 * (0 idle, 1 ended, 2 playing). NULL ends the walk. */
static uint32_t *snd_next_object(uint32_t **node)
{
    uint8_t *drv = (uint8_t *)(uintptr_t)I32(0x008AC4C4u);
    if (!drv || *(uint32_t *)drv != 0x0059E530u) return NULL;
    for (;;) {
        uint32_t *o;
        *node = *node ? (uint32_t *)(uintptr_t)(*node)[1] : *(uint32_t **)(drv + 0x18);
        if (!*node) return NULL;
        o = (uint32_t *)(uintptr_t)(*node)[0];
        if (o && *o == 0x0059E4ECu) return o;
    }
}
/* Remember every stream whose end the game has already been told about. */
static void snd_note_ended(void)
{
    uint32_t *node = NULL, *o; unsigned i;
    while ((o = snd_next_object(&node))) {
        void *h = (void *)(uintptr_t)o[3];
        if (!h || o[19] != 1) continue;
        for (i = 0; i < g_nsnd; ++i) if (g_snd[i].h == h && g_snd[i].stream) break;
        if (i == g_nsnd) { if (g_nsnd == 256) return; g_snd[g_nsnd++] = (Snd){ h, 0, SN_NONE, 1, 0 }; }
        g_snd[i].ended = 1;
    }
}
static int snd_was_ended(void *h)
{
    unsigned i;
    for (i = 0; i < g_nsnd; ++i) if (g_snd[i].h == h && g_snd[i].stream) return g_snd[i].ended;
    return 0;
}
static int snd_hold(void *h, int stream)
{
    unsigned i;
    if (stream) snd_note_ended();                       /* before the game clears it */
    for (i = 0; i < g_nsnd; ++i) if (g_snd[i].h == h && g_snd[i].stream == stream) break;
    if (i == g_nsnd) { if (g_nsnd == 256) return 0; g_snd[g_nsnd++] = (Snd){ h, 0, SN_NONE, stream, 0 }; }
    if (g_snd[i].birth >= g_s.next) return 0;           /* in no snapshot yet */
    g_snd[i].death = g_s.next;
    if (stream) r_pause_stream(h, 1);
    return 1;
}
static void snd_forget(void *h, int stream)
{
    unsigned i;
    for (i = 0; i < g_nsnd; ++i) if (g_snd[i].h == h && g_snd[i].stream == stream) { g_snd[i] = g_snd[--g_nsnd]; return; }
}
static void snd_after_capture(void)
{
    unsigned i;
    for (i = g_nsnd; i-- > 0;) if (g_snd[i].death != SN_NONE && g_snd[i].death <= g_s.oldest) snd_close(&g_snd[i]);
}
static void snd_restore(uint32_t k)
{
    unsigned i;
    for (i = g_nsnd; i-- > 0;) {
        if (g_snd[i].birth > k) snd_close(&g_snd[i]);
        else if (g_snd[i].death != SN_NONE && g_snd[i].death > k) { g_snd[i].death = SN_NONE; if (g_snd[i].stream) r_pause_stream(g_snd[i].h, 0); }
    }
}
/* Miles keeps playing what it played before the jump, while the restored
 * tables say other sounds own those channels. Empty every channel; the game
 * requests its looping sounds again each frame and so starts them afresh.
 * A camera change does the same for one car (sub_4F7010). */
static unsigned snd_reset_channels(void)
{
    uint8_t *drv = (uint8_t *)(uintptr_t)I32(0x008AC4C4u), *ch;
    void (__stdcall *end)(void *), (__stdcall *init)(void *);
    int i, n; unsigned done = 0;
    if (!drv || *(uint32_t *)drv != 0x0059E530u || !(ch = *(uint8_t **)(drv + 0x48))) return 0;
    memcpy(&end, (void *)0x0059E3D8u, 4); memcpy(&init, (void *)0x0059E3DCu, 4);
    n = *(int32_t *)(drv + 0x4C);
    for (i = 0; i < n && i < 256; ++i, ch += 20) {
        void *owner = *(void **)ch, *sample = *(void **)(ch + 16);
        if (owner && *(uint32_t *)owner == 0x0059E490u && *(uint8_t **)((uint8_t *)owner + 0x58) == ch)
            ((int (__attribute__((thiscall)) *)(void *))0x004059F0u)(owner);
        else if (sample) { end(sample); init(sample); *(void **)ch = NULL; }
        ++done;
    }
    return done;
}
/* Commentary, radio and music streams: state 2 = playing. Only Miles' end
 * callback changes that, and it fires once per stream. A stream that ended
 * after the point comes back as "playing" and would block its channel for
 * good, so report the end again (state 1); the game then closes it and goes on.
 * act = 0 only counts. */
static void snd_streams(const char *when, int act)
{
    int (__stdcall *status)(void *) = NULL;
    HMODULE mss = GetModuleHandleA("mss32.dll");
    FARPROC p = mss ? GetProcAddress(mss, "_AIL_stream_status@4") : NULL;
    uint32_t *node = NULL, *o; unsigned total = 0, busy = 0, ended = 0;
    memcpy(&status, &p, sizeof status);
    while ((o = snd_next_object(&node))) {
        void *h = (void *)(uintptr_t)o[3];
        ++total;
        if (o[19] != 2) continue;
        ++busy;
        if (h && !snd_was_ended(h) && (!status || status(h) != 2)) continue;
        ++ended;
        if (act) ((char (__attribute__((thiscall)) *)(void *, int))0x00406700u)(o, 1);
    }
    say("%s: %u streams, %u marked playing, %u of them already ended%s", when, total, busy, ended, act && ended ? " (released)" : "");
}
static void snd_flush(void)
{
    unsigned i;
    for (i = g_nsnd; i-- > 0;) if (g_snd[i].death != SN_NONE) snd_close(&g_snd[i]);
    g_nsnd = 0;
}

/* ---- heap tracking ------------------------------------------------------ */
static void real_free(void *p) { r_HeapFree(GAME_HEAP, 0, p); }
static void disarm(const char *why)                      /* caller holds g_cs */
{
    if (!g_s.armed) return;
    sn_disarm(&g_s); snd_flush();
    g_holding = 0; g_last_restored = 0; g_first = 0;
    say("snapshots off: %s", why);
}
static LPVOID WINAPI my_HeapAlloc(HANDLE h, DWORD f, SIZE_T n)
{
    LPVOID p;
    if (h == GAME_HEAP) { tr_enter(); p = r_HeapAlloc(h, f, n); tr_leave(); } else p = r_HeapAlloc(h, f, n);
    if (p && g_s.armed && h == GAME_HEAP) {
        EnterCriticalSection(&g_cs);
        if (g_s.armed) { ++g_allocs; sn_add_block(&g_s, p, (uint32_t)n); }
        LeaveCriticalSection(&g_cs);
    }
    return p;
}
static BOOL WINAPI my_HeapFree(HANDLE h, DWORD f, LPVOID p)
{
    int held = 0;
    if (p && g_s.armed && h == GAME_HEAP) {
        EnterCriticalSection(&g_cs);
        if (g_s.armed && GAME_STATE != 5) disarm("left the track");
        if (g_s.armed) { ++g_frees; held = sn_free_block(&g_s, p); }
        LeaveCriticalSection(&g_cs);
    }
    return held ? TRUE : r_HeapFree(h, f, p);
}
static LPVOID WINAPI my_HeapReAlloc(HANDLE h, DWORD f, LPVOID p, SIZE_T n)
{
    SIZE_T old; LPVOID q;
    if (h != GAME_HEAP) return r_HeapReAlloc(h, f, p, n);
    if (!p || !g_s.armed) { tr_enter(); q = r_HeapReAlloc(h, f, p, n); tr_leave(); return q; }
    if (f & HEAP_REALLOC_IN_PLACE_ONLY) return NULL;     /* CRT falls back to moving */
    old = HeapSize(h, 0, p);
    if (old == (SIZE_T)-1 || !(q = my_HeapAlloc(h, f & HEAP_ZERO_MEMORY, n))) return NULL;
    memcpy(q, p, old < n ? old : n);
    my_HeapFree(h, 0, p);
    return q;
}
static void *__stdcall my_open_stream(void *d, const char *name, int mem)
{
    void *h = r_open_stream(d, name, mem);
    if (h && g_s.armed) {
        EnterCriticalSection(&g_cs);
        if (g_s.armed && g_nsnd < 256) g_snd[g_nsnd++] = (Snd){ h, g_s.next, SN_NONE, 1, 0 };
        LeaveCriticalSection(&g_cs);
    }
    return h;
}
static int snd_closing(void *h, int stream)
{
    int held = 0;
    if (h && g_s.armed) {
        EnterCriticalSection(&g_cs);
        if (g_s.armed && GAME_STATE != 5) disarm("left the track");
        if (g_s.armed && !(held = snd_hold(h, stream))) snd_forget(h, stream);
        LeaveCriticalSection(&g_cs);
    }
    return held;
}
static void __stdcall my_close_stream(void *h)   { if (!snd_closing(h, 1)) r_close_stream(h); }
static void __stdcall my_release_sample(void *h) { if (!snd_closing(h, 0)) r_release_sample(h); }

static int arm(void)
{
    /* Restored: everything the engine and the simulation own.
     * Left alone: frame timers (8B75A8..8B7F28) and the C runtime. */
    static const SnRange stat[] = {
        { (uint8_t *)0x005BE000u, 0x005E6000u - 0x005BE000u },
        { (uint8_t *)0x005E9EF0u, 0x008B75A8u - 0x005E9EF0u },
        { (uint8_t *)0x008B7F28u, 0x008D46B0u - 0x008B7F28u },
    };
    static const SnRange pin[] = {
        { (uint8_t *)0x005E6000u, 0x005E9EF0u - 0x005E6000u },
        { (uint8_t *)0x008D46B0u, 0x008D5A70u - 0x008D46B0u },
    };
    PROCESS_HEAP_ENTRY e;
    HANDLE h = GAME_HEAP;
    double t = now_ms(); uint64_t bytes = 0, big = 0; uint32_t n = 0; int ok = 1;
    if (HEAP_MODE != 1 || !h) { say("refused: heap mode %d", (int)HEAP_MODE); return 0; }
    memcpy(g_s.stat, stat, sizeof stat); g_s.nstat = 3;
    memcpy(g_s.pin, pin, sizeof pin);    g_s.npin = 2;
    if (!sn_arm(&g_s, g_keep, (uint64_t)g_undo_mb << 20, real_free)) { say("refused: out of memory"); return 0; }
    memset(&e, 0, sizeof e);
    HeapLock(h);
    while (ok && HeapWalk(h, &e))
        if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) {
            ok = sn_add_block(&g_s, e.lpData, e.cbData); ++n; bytes += e.cbData;
            if (e.cbData >= 262144) big += e.cbData;
        }
    ok = ok && GetLastError() == ERROR_NO_MORE_ITEMS;
    HeapUnlock(h);
    say("armed: %u heap blocks, %.1f MB (%.1f MB in blocks over 256 KB), %.1f ms", (unsigned)n, bytes / 1048576.0, big / 1048576.0, now_ms() - t);
    if (!ok) { disarm("heap walk failed"); return 0; }
    return 1;
}

/* ---- replay recorder file: plain FILE* only ----------------------------- */
static int replay_file(void **file)
{
    uint8_t *r = (uint8_t *)(uintptr_t)REPLAY_OBJ;
    *file = NULL;
    if (REPLAY_MODE != 1 || !r || !*(void **)(r + 1764)) return 1;
    if (*(int32_t *)(r + 1764 + 16)) return 0;           /* compressed stream */
    *file = *(void **)(r + 1764);
    return (uintptr_t)*file >= 0x005E6000u && (uintptr_t)*file < 0x005E9EF0u;
}
static int file_flush(void *f) { return ((SeekFn)0x00587F64u)(f, 0, 1); }

static int capture(void)
{
    uint32_t user[4] = {0}; void *f; double t = now_ms(); int ok;
    if (!replay_file(&f)) { say("replay file not supported; not saving a point"); return 0; }
    if (f) {
        file_flush(f);
        user[0] = (uint32_t)(uintptr_t)f;
        user[1] = (uint32_t)((LseekFn)0x0058C724u)(*(int32_t *)((uint8_t *)f + 16), 0, 1);
    }
    read_pages();
    ok = sn_capture(&g_s, SESSION_CLOCK, user);
    g_page_open = 0;
    if (ok) snd_after_capture();
    say("point %u at %.2f s: %s %.1f ms, changed %u KB, blocks %u+%u held, shadow %.1f MB, undo %.1f MB, allocs %u frees %u, pages %u in %u regions, early %.1f ms",
        (unsigned)(g_s.next - 1), SESSION_CLOCK, ok ? "ok" : "FAILED", now_ms() - t, (unsigned)(g_s.changed_bytes >> 10),
        (unsigned)g_s.live_blocks, (unsigned)g_s.dead_blocks, g_s.shadow_bytes / 1048576.0, g_s.undo_bytes / 1048576.0,
        (unsigned)g_allocs, (unsigned)g_frees, g_written, g_regions, g_early_ms);
    g_early_ms = 0;
    g_allocs = g_frees = 0;
    g_last_capture = SESSION_CLOCK;
    return ok;
}

static void set_pause(int on)
{
    ((PauseFn)0x0042D210u)((void *)0x007C569Cu, (char)on);
    ((VoidFn)(on ? 0x004C8D60u : 0x004C8D70u))();
}
static void rewind_now(void)
{
    double from = SESSION_CLOCK, t; uint32_t k, low, user[4]; void *f; int ok;
    if (!g_first) return;                                /* not green yet */
    low = g_first > g_s.oldest ? g_first : g_s.oldest;
    if (g_holding && g_last_restored) {
        if (g_last_restored <= low) { snprintf(g_msg, sizeof g_msg, "NO EARLIER POINT - PRESS ANY KEY"); return; }
        k = g_last_restored - 1;
    } else {
        for (k = g_s.next - 1; k > low && sn_get(&g_s, k)->clock > from - g_min_back; --k) {}
    }
    memcpy(user, sn_get(&g_s, k)->user, sizeof user);
    if (!replay_file(&f) || (uint32_t)(uintptr_t)f != user[0]) { say("rewind refused: replay file changed"); return; }
    say("rewind to point %u (%.2f s -> %.2f s) ...", (unsigned)k, from, sn_get(&g_s, k)->clock);
    if (f) file_flush(f);
    if (g_page) {                                        /* self-check of the page tracking */
        uint32_t missed;
        t = now_ms(); read_pages(); missed = sn_verify(&g_s);
        say("tracking check: %u missed, %.1f ms", (unsigned)missed, now_ms() - t);
        if (missed) { g_s.page = NULL; g_page = NULL; say("tracking switched off, comparing everything from now on"); }
    }
    t = now_ms();
    snd_note_ended();
    snd_restore(k);
    ok = sn_restore(&g_s, k);
    if (f && ok) ((SeekFn)0x00587F64u)(f, (int)user[1], 0);
    say("rewind %s in %.1f ms, clock %.2f", ok ? "done" : "FAILED", now_ms() - t, SESSION_CLOCK);
    if (!ok) { g_failed_session = 1; disarm("rewind failed"); return; }
    say("sound channels reset: %u", snd_reset_channels());
    snd_streams("after rewind", 1);
    g_last_restored = k; g_last_capture = SESSION_CLOCK;
    set_pause(1);
    g_holding = 1; g_keys_clear = 0;
    snprintf(g_msg, sizeof g_msg, "REWOUND TO %d:%02d - PRESS ANY KEY", (int)SESSION_CLOCK / 60, (int)SESSION_CLOCK % 60);
}

/* ---- input -------------------------------------------------------------- */
static int down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
static int focused(void) { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
static char __attribute__((thiscall)) my_key(void *self, int code)
{
    if (code == 0x13 && down(VK_CONTROL) && down(VK_SHIFT)) return 0;   /* R = Instant Replay */
    return ((KeyFn)g_key_hook.trampoline)(self, code);
}
static int any_key(void)
{
    int vk;
    for (vk = 1; vk < 255; ++vk) {
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == 'R' || vk == VK_ESCAPE) continue;
        if (down(vk)) return 1;
    }
    return 0;
}
static int offline(void)
{
    uint32_t m = (uint32_t)I32(0x007CD25Cu);
    return m && I32(m + 0x3FC4u) == 0;
}

static void on_frame(void)
{
    int hot = down(VK_CONTROL) && down(VK_SHIFT) && down('R') && focused();
    int edge = hot && !g_hot_prev;
    int racing = GAME_STATE == 5 && SESSION_TYPE == 7 && REPLAY_MODE != 2 && RACE_PHASE != 8 && SESSION_CLOCK < 1e8;
    g_hot_prev = hot;
    if (!racing) { g_failed_session = 0; if (g_s.armed && RACE_PHASE == 8 && GAME_STATE == 5) snd_streams("race over", 0); if (g_s.armed) disarm(REPLAY_MODE == 2 ? "replay playback" : RACE_PHASE == 8 ? "race over" : "session changed"); return; }
    if (g_s.armed && !g_holding && SESSION_CLOCK < g_last_capture - 0.001) {
        if (g_first) disarm("clock went back (restart)"); else g_last_capture = SESSION_CLOCK;
    }
    if (g_holding) {
        if (!PAUSED) { g_holding = 0; g_last_restored = 0; say("resumed by the game's pause button"); }
        else if (edge) rewind_now();
        else if (!g_keys_clear) g_keys_clear = !any_key() && !hot;
        else if (focused() && any_key()) { set_pause(0); g_holding = 0; g_last_restored = 0; say("resumed"); }
        return;
    }
    sn_trim(&g_s, 200);
    if (PAUSED) return;
    if (!g_s.armed) {
        if (g_failed_session || RACE_PHASE > 5 || SESSION_CLOCK < 0.5 || !offline()) return;   /* on the grid: the first copy is slow */
        if (!arm() || !capture()) { g_failed_session = 1; disarm("not available in this session"); }
        else say("first copy made in phase %d", (int)RACE_PHASE);
        if (!g_s.armed || RACE_PHASE != 5) return;
        g_first = g_s.next - 1;
        return;
    }
    if (!g_first && RACE_PHASE == 5) {
        if (!capture()) { g_failed_session = 1; disarm("capture failed"); return; }
        g_first = g_s.next - 1;
        say("green: rewinding possible from here");
        return;
    }
    if (edge) { rewind_now(); return; }
    if (g_page && !g_page_open && SESSION_CLOCK - g_last_capture >= g_interval - 0.1) {
        double t = now_ms(); read_pages(); g_early_ms = now_ms() - t;   /* most of the query, some frames early */
    }
    else if (SESSION_CLOCK - g_last_capture >= g_interval && !capture()) { g_failed_session = 1; disarm("capture failed"); }
}
static char __attribute__((thiscall)) my_frame(void *self)
{
    char r;
    EnterCriticalSection(&g_cs); on_frame(); LeaveCriticalSection(&g_cs);
    r = ((FrameFn)g_frame_hook.trampoline)(self);
    if (g_holding) ((TextFn)0x0045BD10u)((void *)0x007CD204u, g_msg, 3, 0x01020304);
    return r;
}

/* ---- startup ------------------------------------------------------------ */
static int iat_hook(uint32_t slot, void *fn, void *orig)
{
    void **p = (void **)(uintptr_t)slot; DWORD old;
    if (!*p || !VirtualProtect(p, 4, PAGE_READWRITE, &old)) return 0;
    memcpy(orig, p, 4); *p = fn;
    VirtualProtect(p, 4, old, &old);
    return 1;
}
static void sibling(char *out, const char *name)
{
    char *s; GetModuleFileNameA(g_module, out, MAX_PATH);
    if ((s = strrchr(out, '\\'))) lstrcpynA(s + 1, name, (int)(MAX_PATH - (s + 1 - out)));
}
static int ini_int(const char *k, int d, int lo, int hi)
{
    int v = (int)GetPrivateProfileIntA("Rewind", k, d, g_ini);
    return v < lo || v > hi ? d : v;
}
static int start(void)
{
    LARGE_INTEGER q; unsigned i; int ok;
    sibling(g_log, MOD_ID "_log.txt"); sibling(g_ini, MOD_ID ".ini");
    DeleteFileA(g_log);
    if (!ini_int("Enabled", 1, 0, 1)) { say("disabled in " MOD_ID ".ini"); return 0; }
    g_interval = ini_int("SecondsBetweenPoints", 5, 2, 60);
    g_keep = (uint32_t)ini_int("PointsKept", 24, 2, 60);
    g_undo_mb = (uint32_t)ini_int("MaxUndoMB", 300, 50, 1000);
    g_min_back = g_interval * 0.6;
    QueryPerformanceFrequency(&q); g_qpc_ms = 1000.0 / (double)q.QuadPart;
    for (i = 0; i < sizeof g_sigs / sizeof g_sigs[0]; ++i)
        if (memcmp((void *)(uintptr_t)g_sigs[i].a, g_sigs[i].b, g_sigs[i].n)) { say("refused: unexpected code at %08X", (unsigned)g_sigs[i].a); return 0; }
    InitializeCriticalSection(&g_cs);
    memcpy(&r_pause_stream, (void *)0x0059E38Cu, 4);
    ok = iat_hook(0x0059E1C0u, my_HeapAlloc, &r_HeapAlloc) && iat_hook(0x0059E1B4u, my_HeapReAlloc, &r_HeapReAlloc) &&
         iat_hook(0x0059E1BCu, my_HeapFree, &r_HeapFree) && iat_hook(0x0059E388u, my_open_stream, &r_open_stream) &&
         iat_hook(0x0059E37Cu, my_close_stream, &r_close_stream) && iat_hook(0x0059E3F0u, my_release_sample, &r_release_sample);
    if (!ok) { say("refused: import table hook failed"); return 1; }
    if (f1c_detour_install_internal(&g_key_hook, (void *)0x0044F460u, my_key, g_sigs[1].b, 8, 1) != F1C_DETOUR_OK ||
        f1c_detour_install_internal(&g_frame_hook, (void *)0x004FA7E0u, my_frame, g_sigs[0].b, 10, 1) != F1C_DETOUR_OK) {
        say("refused: frame hook failed"); return 1;                    /* pass-through hooks stay */
    }
    {
        DWORD_PTR pm = 0, sm; unsigned cores = 0, n;
        GetProcessAffinityMask(GetCurrentProcess(), &pm, &sm);
        for (; pm; pm &= pm - 1) ++cores;
        n = cores >= 12 ? 6 : cores > 5 ? 4 : cores > 1 ? (unsigned)cores - 1 : 0;
        sn_threads(n);
        say("compare helpers: %u (process may use %u cores)", n, cores);
    }
    if (tr_init() && (g_page = VirtualAlloc(NULL, TR_PAGES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE))) g_s.page = g_page;
    say("page tracking: %s", g_page ? "on" : "not available, comparing everything");
    say("Race Rewind " MOD_VERSION " ready: a point every %.0f s, %u kept", g_interval, (unsigned)g_keep);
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
