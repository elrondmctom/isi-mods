/* GTR2 rewind: Ctrl+Shift+R jumps an offline race back in time, then waits paused.
 *
 * For the readable GTR2.exe (Steam / "Digital"), loaded by its own plugin loader. GPL-3.0, see repository licence.
 * Capture and restore run on the game thread inside the game's own per-frame question
 * "do you want graphics data?" (0x51DEB0, end of the main loop, after Present). See README.md.
 * Engine: snap_core.c (here: a fork that keeps its copies outside the 4 GB) and page_track.c. Pattern: f1c/mods/race_rewind/race_rewind.c. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <tlhelp32.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "snap_core.h"
#include "page_track.h"

#define VERSION "0.6.0"
#define EXPORT __declspec(dllexport)
#define THIS __attribute__((thiscall))
#define PREFERRED 0x400000u

static uintptr_t g_base;
#define VA(va) (g_base + ((va) - PREFERRED))
#define AT(type, va) (*(type volatile *)VA(va))
#define GAME_STATE AT(int32_t, 0x944608)     /* 5 = on track   */
#define SESSION    AT(int32_t, 0x944610)     /* 6 = race       */
#define PHASE      AT(int32_t, 0x94467C)     /* 2 grid, 4 countdown, 5 green, 8 over */
#define PAUSED     AT(uint8_t, 0x944684)
#define RECORDER   AT(int32_t, 0xB697CC)     /* 1 recording, 2 playback */
#define CLOCK      AT(double, 0xF3A458)
#define GAME_HEAP  AT(HANDLE, 0xF4125C)

static HMODULE g_self;
static CRITICAL_SECTION g_cs;                /* order: Miles lock, then g_cs */
static Snap g_s;
static uint8_t *g_page;
static FILE *g_log;
static LARGE_INTEGER g_freq, g_t0;
static int g_ready;
static DWORD g_main;                          /* the game thread */
static double g_interval = 5, g_last_capture, g_early_ms;
static uint32_t g_keep = 12, g_undo_mb = 1000, g_first, g_last_restored, g_allocs, g_frees;
static int g_failed, g_page_open, g_points, g_holding, g_hot_prev, g_keys_clear, g_resume_in;
static unsigned g_regions, g_written, g_since = 0xFFFFFFFFu, g_rewinds;   /* frames since the last rewind */
static char g_msg[64];
static double g_msg_until, g_retry; static int g_tries;     /* g_failed: 1 = off for this race, 2 = try again at g_retry */

static double now_ms(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)(t.QuadPart - g_t0.QuadPart) * 1000.0 / (double)g_freq.QuadPart; }
static void say(const char *fmt, ...)
{
    va_list ap;
    if (!g_log) return;
    fprintf(g_log, "%9.3f  ", now_ms() / 1000.0);
    va_start(ap, fmt); vfprintf(g_log, fmt, ap); va_end(ap);
    fputc('\n', g_log); fflush(g_log);
}

/* ---- is this the program we know? Bytes that hold no address (the program moves) ---- */
typedef struct { uint32_t va; uint8_t n, b[10]; } Sig;
static const Sig g_sigs[] = {
    { 0x432900, 10, {0x53,0x8B,0x5C,0x24,0x08,0x56,0x8B,0xF1,0x8B,0x0D} }, /* set pause            */
    { 0x433CC0, 10, {0x8B,0x44,0x24,0x04,0x83,0xEC,0x38,0x57,0x8B,0xF9} }, /* set phase            */
    { 0x433705, 5,  {0xE8,0xF6,0x99,0x16,0x00} },                          /* main loop            */
    { 0x59F632, 5,  {0xE8,0x09,0x1F,0x03,0x00} },                          /* clock update         */
    { 0x51CD30, 7,  {0x56,0x8B,0xF1,0x83,0x7E,0x24,0x00} },                /* our frame call       */
    { 0x641A57, 2,  {0xFF,0x15} }, { 0x6419A4, 2, {0xFF,0x15} }, { 0x63FB89, 2, {0xFF,0x15} }, /* heap calls */
    { 0x40AAA0, 10, {0x56,0x8B,0xF1,0x8B,0x46,0x58,0x85,0xC0,0x74,0x2B} }, /* sound: stop          */
    { 0x40B3E0, 10, {0x53,0x56,0x8D,0x71,0x4C,0x8B,0xCE,0x32,0xDB,0xE8} }, /* stream: set state    */
    { 0x5480E6, 10, {0x85,0xC9,0x74,0x07,0x8B,0x01,0x8B,0x50,0x14,0xFF} }, /* sound pause          */
    { 0x548106, 10, {0x85,0xC9,0x74,0x07,0x8B,0x01,0x8B,0x50,0x18,0xFF} }, /* sound resume         */
    { 0x63CC5D, 3,  {0x6A,0x0C,0x68} },                                    /* fseek                */
    { 0x647D82, 10, {0x8B,0xFF,0x55,0x8B,0xEC,0x56,0x8B,0x75,0x08,0x56} }, /* _lseek               */
    { 0x461350, 10, {0x81,0xEC,0x08,0x06,0x00,0x00,0x56,0x8B,0xF1,0x8B} }, /* keyboard             */
    { 0x5F57B0, 10, {0x55,0x8B,0xEC,0x83,0xEC,0x18,0x53,0x56,0x6A,0x00} }, /* frame timer          */
    { 0x481030, 10, {0x56,0x8B,0xF1,0x80,0x7E,0x0C,0x00,0x74,0x15,0x8B} }, /* mutex: close         */
};
static int readable(uintptr_t a, size_t n)
{
    MEMORY_BASIC_INFORMATION mi;
    return a && VirtualQuery((void *)a, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) &&
           a + n <= (uintptr_t)mi.BaseAddress + mi.RegionSize;
}
static uint32_t program_differs(void)
{
    for (size_t i = 0; i < sizeof g_sigs / sizeof *g_sigs; i++)
        if (!readable(VA(g_sigs[i].va), g_sigs[i].n) || memcmp((void *)VA(g_sigs[i].va), g_sigs[i].b, g_sigs[i].n)) return g_sigs[i].va;
    return 0;
}
static int offline(void)
{
    uintptr_t o = AT(uintptr_t, 0x94D118);
    return readable(o + 0x1BAB4, 4) && *(volatile int32_t *)(o + 0x1BAB4) == 0;
}
static int from_game(void *ra) { return (uintptr_t)ra - VA(0x401000) < 0x26A000u; }

/* ---- Miles ---- */
static void (WINAPI *m_lock)(void), (WINAPI *m_unlock)(void);
static int  (WINAPI *m_status)(void *);
static void *(WINAPI *r_open_stream)(void *, const char *, int);
static void  (WINAPI *r_close_stream)(void *);
static void  (WINAPI *r_release_sample)(void *);
static HANDLE (WINAPI *r_CreateMutexA)(void *, BOOL, const char *);
static BOOL  (WINAPI *r_CloseHandle)(HANDLE);
static void miles_on(void)  { if (m_lock) m_lock(); }
static void miles_off(void) { if (m_unlock) m_unlock(); }
static void pause_stream(void *h, int on) { ((void (WINAPI *)(void *, int))AT(void *, 0x66B6C0))(h, on); }

/* ---- things outside the game's memory that the game's memory points to ----
 * One entry per ownership the game holds. Giving one up is held back like a heap
 * free while a point still needs it; a rewind takes it back. For Direct3D only
 * calls that come from GTR2.exe count: D3DX, the driver and overlays keep their
 * own memory, which does not go back in time, so their references stay as they are. */
enum { STREAM, SAMPLE, MUTEX, D3D };
typedef struct { void *h; uint32_t birth, death; uint8_t kind, ended; } Res;
#define NRES 65536u
static Res g_res[NRES];
static unsigned g_nres, g_overflow;

typedef struct { void **vt; ULONG (WINAPI *addref)(void *), (WINAPI *release)(void *); } Class;
static Class g_class[96];
static volatile unsigned g_nclass;
static const Class *class_of(void *o)
{
    void **vt = *(void ***)o; unsigned i, n = g_nclass;
    for (i = 0; i < n; i++) if (g_class[i].vt == vt) return &g_class[i];
    return NULL;
}
static void res_close(const Res *r)
{
    const Class *c;
    switch (r->kind) {
    case STREAM: r_close_stream(r->h); break;
    case SAMPLE: r_release_sample(r->h); break;
    case MUTEX:  r_CloseHandle(r->h); break;
    default:     if ((c = class_of(r->h))) c->release(r->h);
    }
}
static void res_drop(unsigned i) { g_res[i] = g_res[--g_nres]; }
static Res *res_add(void *h, int kind, uint32_t birth, uint32_t death)
{
    if (g_nres == NRES) { ++g_overflow; return NULL; }
    g_res[g_nres] = (Res){ h, birth, death, (uint8_t)kind, 0 };
    return &g_res[g_nres++];
}
/* The game gives up h. 1 = held back. 0 = no point knows it: really close it now. */
static int res_hold(void *h, int kind)
{
    unsigned i, best = NRES;
    for (i = g_nres; i-- > 0;) {
        if (g_res[i].h != h || g_res[i].kind != kind || g_res[i].death != SN_NONE) continue;
        if (g_res[i].birth >= g_s.next) { res_drop(i); return 0; }
        if (best == NRES) best = i;
    }
    if (best != NRES) g_res[best].death = g_s.next;
    else if (!res_add(h, kind, 0, g_s.next)) return 0;
    return 1;
}
static void res_after_capture(void)
{
    unsigned i;
    for (i = g_nres; i-- > 0;) {
        Res r = g_res[i];
        if (r.death != SN_NONE) { if (r.death <= g_s.oldest) { res_drop(i); res_close(&r); } }
        else if (r.kind != STREAM && r.birth <= g_s.oldest) res_drop(i);
    }
}
static void res_restore(uint32_t k, unsigned *back, unsigned *gone)
{
    unsigned i; *back = *gone = 0;
    for (i = g_nres; i-- > 0;) {
        Res r = g_res[i];
        if (r.birth > k) { res_drop(i); res_close(&r); ++*gone; }
        else if (r.death != SN_NONE && r.death > k) { g_res[i].death = SN_NONE; ++*back; if (r.kind == STREAM) pause_stream(r.h, 0); }
    }
}
static void res_flush(void)
{
    while (g_nres) { Res r = g_res[--g_nres]; if (r.death != SN_NONE) res_close(&r); }
}

/* ---- Direct3D 9 ---- */
static void **g_dev;                                      /* device table, once hooked */
static void *g_device;
static void *g_real[119];
static LONG g_made[119], g_made_game[119], g_made_seen[119], g_rel_game, g_ref_game;
static void *g_from[12]; static unsigned g_nfrom;         /* who creates vertex buffers */
static void *g_block[SN_MAX];                             /* render state at each point */
static void leave_track(void);

static ULONG WINAPI d_AddRef(void *o)
{
    void *ra = __builtin_return_address(0); const Class *c = class_of(o); ULONG r = c->addref(o);
    if (g_s.armed && from_game(ra)) {
        EnterCriticalSection(&g_cs); ++g_ref_game;
        if (g_s.armed) res_add(o, D3D, g_s.next, SN_NONE);
        LeaveCriticalSection(&g_cs);
    }
    return r;
}
static ULONG WINAPI d_Release(void *o)
{
    void *ra = __builtin_return_address(0); const Class *c = class_of(o); ULONG r = 0; int held = 0; unsigned i;
    if (g_s.armed && from_game(ra)) {
        if (GAME_STATE != 5) leave_track();
        EnterCriticalSection(&g_cs); ++g_rel_game;
        if (g_s.armed && (held = res_hold(o, D3D))) {
            c->addref(o); r = c->release(o);
            for (i = 0; i < g_nres; i++) if (g_res[i].h == o && g_res[i].kind == D3D && g_res[i].death != SN_NONE && r) --r;
        }
        LeaveCriticalSection(&g_cs);
    }
    return held ? r : c->release(o);
}
static int patch(void **p, void *fn) 
{
    DWORD old;
    if (!VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old)) return 0;
    InterlockedExchange((volatile LONG *)p, (LONG)(uintptr_t)fn);
    VirtualProtect(p, 4, old, &old);
    return 1;
}
static void class_hook(void *o)
{
    void **vt;
    if (!o || class_of(o) || g_nclass == 96) return;
    vt = *(void ***)o;
    if (vt[1] == (void *)d_AddRef || vt[2] == (void *)d_Release) return;
    g_class[g_nclass].vt = vt; memcpy(&g_class[g_nclass].addref, vt + 1, 4); memcpy(&g_class[g_nclass].release, vt + 2, 4);
    ++g_nclass;                                           /* complete before the table is changed */
    patch(vt + 1, (void *)d_AddRef); patch(vt + 2, (void *)d_Release);
}
static void obtained(void *o, void *ra)
{
    if (!o) return;
    class_hook(o);
    if (g_s.armed && from_game(ra)) {
        EnterCriticalSection(&g_cs);
        if (g_s.armed) res_add(o, D3D, g_s.next, SN_NONE);
        LeaveCriticalSection(&g_cs);
    }
}
static void made(unsigned slot, LONG hr, void **pp, void *ra)
{
    unsigned i;
    if (hr < 0 || !pp) return;
    InterlockedIncrement(&g_made[slot]);
    if (from_game(ra)) InterlockedIncrement(&g_made_game[slot]);
    if (slot == 26 && g_s.armed) {
        for (i = 0; i < g_nfrom && g_from[i] != ra; i++) ;
        if (i == g_nfrom && i < 12) {
            HMODULE m = NULL; char f[MAX_PATH] = "?"; const char *s;
            g_from[g_nfrom++] = ra;
            if (GetModuleHandleExA(6, (LPCSTR)ra, &m)) GetModuleFileNameA(m, f, sizeof f);
            s = strrchr(f, '\\');
            say("vertex buffers are created by %s +0x%X", s ? s + 1 : f, (unsigned)((uintptr_t)ra - (uintptr_t)m));
        }
    }
    obtained(*pp, ra);
}
typedef uint32_t U;
#define RA __builtin_return_address(0)
#define FN2(n, o)  static LONG WINAPI n(U a, U b) { LONG r = ((LONG (WINAPI *)(U,U))g_real[SLOT_##n])(a,b); made(SLOT_##n, r, (void **)o, RA); return r; }
#define FN3(n, o)  static LONG WINAPI n(U a, U b, U c) { LONG r = ((LONG (WINAPI *)(U,U,U))g_real[SLOT_##n])(a,b,c); made(SLOT_##n, r, (void **)o, RA); return r; }
#define FN5(n, o)  static LONG WINAPI n(U a, U b, U c, U d, U e) { LONG r = ((LONG (WINAPI *)(U,U,U,U,U))g_real[SLOT_##n])(a,b,c,d,e); made(SLOT_##n, r, (void **)o, RA); return r; }
#define FN7(n, o)  static LONG WINAPI n(U a, U b, U c, U d, U e, U f, U g) { LONG r = ((LONG (WINAPI *)(U,U,U,U,U,U,U))g_real[SLOT_##n])(a,b,c,d,e,f,g); made(SLOT_##n, r, (void **)o, RA); return r; }
#define FN8(n, o)  static LONG WINAPI n(U a, U b, U c, U d, U e, U f, U g, U h) { LONG r = ((LONG (WINAPI *)(U,U,U,U,U,U,U,U))g_real[SLOT_##n])(a,b,c,d,e,f,g,h); made(SLOT_##n, r, (void **)o, RA); return r; }
#define FN9(n, o)  static LONG WINAPI n(U a, U b, U c, U d, U e, U f, U g, U h, U i) { LONG r = ((LONG (WINAPI *)(U,U,U,U,U,U,U,U,U))g_real[SLOT_##n])(a,b,c,d,e,f,g,h,i); made(SLOT_##n, r, (void **)o, RA); return r; }
#define FN10(n, o) static LONG WINAPI n(U a, U b, U c, U d, U e, U f, U g, U h, U i, U j) { LONG r = ((LONG (WINAPI *)(U,U,U,U,U,U,U,U,U,U))g_real[SLOT_##n])(a,b,c,d,e,f,g,h,i,j); made(SLOT_##n, r, (void **)o, RA); return r; }
enum { SLOT_d_backbuf = 18, SLOT_d_tex = 23, SLOT_d_vol, SLOT_d_cube, SLOT_d_vb, SLOT_d_ib, SLOT_d_rt, SLOT_d_ds, SLOT_d_off = 36, SLOT_d_getrt = 38,
       SLOT_d_getds = 40, SLOT_d_block = 59, SLOT_d_endblock = 61, SLOT_d_gettex = 64, SLOT_d_decl = 86, SLOT_d_getdecl = 88, SLOT_d_vs = 91, SLOT_d_getvs = 93,
       SLOT_d_getstream = 101, SLOT_d_getib = 105, SLOT_d_ps = 106, SLOT_d_getps = 108, SLOT_d_query = 118 };
FN5(d_backbuf, e) FN9(d_tex, h) FN10(d_vol, i) FN8(d_cube, g) FN7(d_vb, f) FN7(d_ib, f) FN9(d_rt, h) FN9(d_ds, h) FN7(d_off, f)
FN3(d_getrt, c) FN2(d_getds, b) FN3(d_block, c) FN2(d_endblock, b) FN3(d_gettex, c) FN3(d_decl, c) FN2(d_getdecl, b) FN3(d_vs, c) FN2(d_getvs, b)
FN5(d_getstream, c) FN2(d_getib, b) FN3(d_ps, c) FN2(d_getps, b) FN3(d_query, c)
#define SLOT(n) { SLOT_##n, (void *)n }
static const struct { unsigned slot; void *fn; } g_devfn[] = { SLOT(d_backbuf), SLOT(d_tex), SLOT(d_vol), SLOT(d_cube), SLOT(d_vb), SLOT(d_ib), SLOT(d_rt), SLOT(d_ds),
    SLOT(d_off), SLOT(d_getrt), SLOT(d_getds), SLOT(d_block), SLOT(d_endblock), SLOT(d_gettex), SLOT(d_decl), SLOT(d_getdecl), SLOT(d_vs), SLOT(d_getvs),
    SLOT(d_getstream), SLOT(d_getib), SLOT(d_ps), SLOT(d_getps), SLOT(d_query) };

/* A texture hands out its surfaces with a reference too. */
static struct { void **vt; void *fn; } g_level[24]; static unsigned g_nlevel;
static void *level_real(void *o) { unsigned i; void **vt = *(void ***)o; for (i = 0; i < g_nlevel; i++) if (g_level[i].vt == vt) return g_level[i].fn; return NULL; }
static LONG WINAPI d_level(void *o, U l, void **pp) { LONG r = ((LONG (WINAPI *)(void *, U, void **))level_real(o))(o, l, pp); if (r >= 0 && pp) obtained(*pp, RA); return r; }
static LONG WINAPI d_face(void *o, U f, U l, void **pp) { LONG r = ((LONG (WINAPI *)(void *, U, U, void **))level_real(o))(o, f, l, pp); if (r >= 0 && pp) obtained(*pp, RA); return r; }
static void level_hook(void *o, void *fn)
{
    void **vt = *(void ***)o;
    if (g_nlevel == 24 || level_real(o) || vt[18] == fn) return;
    g_level[g_nlevel].vt = vt; g_level[g_nlevel].fn = vt[18]; ++g_nlevel;
    patch(vt + 18, fn);
}

/* D3DX creates for the game: the reference it returns is the game's. */
static LONG (WINAPI *r_xtex)(U,U,U,U,U,U,U,void **), (WINAPI *r_xcube)(U,U,U,U,U,U,void **), (WINAPI *r_xvol)(U,U,U,U,U,U,U,U,void **);
static LONG WINAPI x_tex(U a, U b, U c, U d, U e, U f, U g, void **pp)  { LONG r = r_xtex(a,b,c,d,e,f,g,pp); if (r >= 0 && pp) { obtained(*pp, RA); level_hook(*pp, (void *)d_level); } return r; }
static LONG WINAPI x_cube(U a, U b, U c, U d, U e, U f, void **pp)      { LONG r = r_xcube(a,b,c,d,e,f,pp); if (r >= 0 && pp) { obtained(*pp, RA); level_hook(*pp, (void *)d_face); } return r; }
static LONG WINAPI x_vol(U a, U b, U c, U d, U e, U f, U g, U h, void **pp) { LONG r = r_xvol(a,b,c,d,e,f,g,h,pp); if (r >= 0 && pp) obtained(*pp, RA); return r; }

static void drop_blocks(void)
{
    unsigned i;
    for (i = 0; i < SN_MAX; i++) if (g_block[i]) { (*(ULONG (WINAPI ***)(void *))g_block[i])[2](g_block[i]); g_block[i] = NULL; }
}
static unsigned block_slot(uint32_t q) { return q % (g_keep + 2); }
static void block_capture(uint32_t q)                     /* all render state, as the game believes it to be */
{
    void **b = &g_block[block_slot(q)]; LONG r;
    if (!g_dev) return;
    if (*b) r = (*(LONG (WINAPI ***)(void *))*b)[4](*b);
    else r = ((LONG (WINAPI *)(void *, U, void **))g_real[59])(g_device, 1, b);
    if (r < 0) { say("  render state not saved (%08X)", (unsigned)r); if (*b) (*(ULONG (WINAPI ***)(void *))*b)[2](*b); *b = NULL; }
}
static LONG block_apply(uint32_t q)
{
    void *b = g_block[block_slot(q)];
    return b ? (*(LONG (WINAPI ***)(void *))b)[5](b) : -1;
}

/* message: a plain 5x7 font filled straight into the picture, no render state touched */
static const uint8_t g_font[43][5] = {
    {0x3E,0x51,0x49,0x45,0x3E},{0,0x42,0x7F,0x40,0},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},{0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},
    {0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},{0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0,0x36,0x36,0,0},{0},{0},{0},{0},{0},{0},
    {0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},{0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},
    {0x3E,0x41,0x49,0x49,0x7A},{0x7F,0x08,0x08,0x08,0x7F},{0,0x41,0x7F,0x41,0},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},{0x7F,0x40,0x40,0x40,0x40},
    {0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},{0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},
    {0x46,0x49,0x49,0x49,0x31},{0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},{0x63,0x14,0x08,0x14,0x63},
    {0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43} };
static LONG fill(void *surf, LONG x, LONG y, LONG w, LONG h, U color)
{
    RECT r = { x, y, x + w, y + h };
    return ((LONG (WINAPI *)(void *, void *, const RECT *, U))g_dev[35])(g_device, surf, &r, color);
}
static void draw_message(void)
{
    void *s = NULL; U desc[8]; int z, x, y, n = (int)strlen(g_msg), i, c, a, b; LONG r;
    if (((LONG (WINAPI *)(void *, U, U, U, void **))g_real[18])(g_device, 0, 0, 0, &s) < 0 || !s) return;
    if ((*(LONG (WINAPI ***)(void *, void *))s)[12](s, desc) >= 0) {
        int W = (int)desc[6], H = (int)desc[7];
        z = H / 270; if (z < 2) z = 2;
        while (z > 1 && n * 6 * z + 8 * z > W) --z;
        x = (W - n * 6 * z) / 2; y = H / 6;
        r = fill(s, x - 4 * z, y - 4 * z, n * 6 * z + 7 * z, 15 * z, 0xFF101010);
        { static int told; if (r < 0 && !told) { told = 1; say("message cannot be drawn (%08X)", (unsigned)r); } }
        for (i = 0; i < n && r >= 0; i++, x += 6 * z) {
            int g = g_msg[i] - '0';
            if (g < 0 || g > 42) continue;
            for (c = 0; c < 5; c++) for (a = 0; a < 7; a = b + 1) {
                for (b = a; b < 7 && (g_font[g][c] >> b & 1); b++) ;
                if (b > a) fill(s, x + c * z, y + a * z, z, (b - a) * z, 0xFFFFD040);
            }
        }
    }
    (*(ULONG (WINAPI ***)(void *))s)[2](s);
}
static LONG WINAPI d_Present(void *d, U a, U b, U c, U e)
{
    if (d == g_device && (g_holding || now_ms() < g_msg_until)) draw_message();
    return ((LONG (WINAPI *)(void *, U, U, U, U))g_real[17])(d, a, b, c, e);
}
static void disarm(const char *why);
static LONG WINAPI d_Reset(void *d, void *pp)             /* fails while anyone still holds video memory */
{
    if (d == g_device) {
        miles_on(); EnterCriticalSection(&g_cs);
        int waiting = g_holding;                          /* "press any key" must still work afterwards */
        disarm("graphics reset"); drop_blocks(); g_holding = waiting;
        LeaveCriticalSection(&g_cs); miles_off();
    }
    return ((LONG (WINAPI *)(void *, void *))g_real[16])(d, pp);
}
static void dummies(void)                                 /* one object of every class, to learn the tables */
{
    static const U decl[] = { 0, 2, 0xFF, 17 };           /* position; end */
    static const U vs[] = { 0xFFFE0101, 0x0000001F, 0x80000000, 0x900F0000, 0x00000001, 0xC00F0000, 0x90E40000, 0x0000FFFF };
    static const U ps[] = { 0xFFFF0101, 0x00000001, 0x800F0000, 0xA0E40000, 0x0000FFFF };
    U d = (U)(uintptr_t)g_device, p; void *o, *s;
#define TRY(slot, T, A, POST) do { o = NULL; if (((LONG (WINAPI *)T)g_real[slot])A >= 0 && o) { class_hook(o); POST; class_of(o)->release(o); } } while (0)
#define SURF do { s = NULL; if (((LONG (WINAPI *)(void *, U, void **))(*(void ***)o)[18])(o, 0, &s) >= 0 && s) { class_hook(s); class_of(s)->release(s); } } while (0)
#define PP (U)(uintptr_t)&o
    for (p = 0; p < 3; p++) {                             /* default, managed, system memory */
        TRY(23, (U,U,U,U,U,U,U,U,U), (d, 4, 4, 1, 0, 21, p, PP, 0), SURF; level_hook(o, (void *)d_level));
        TRY(25, (U,U,U,U,U,U,U,U), (d, 4, 1, 0, 21, p, PP, 0), level_hook(o, (void *)d_face));
        TRY(24, (U,U,U,U,U,U,U,U,U,U), (d, 4, 4, 4, 1, 0, 21, p, PP, 0), (void)0);
        TRY(26, (U,U,U,U,U,U,U), (d, 64, 0, 0, p, PP, 0), (void)0);
        TRY(26, (U,U,U,U,U,U,U), (d, 64, 0x208, 0, p, PP, 0), (void)0);
        TRY(27, (U,U,U,U,U,U,U), (d, 64, 0, 101, p, PP, 0), (void)0);
        TRY(27, (U,U,U,U,U,U,U), (d, 64, 0x208, 101, p, PP, 0), (void)0);
        TRY(36, (U,U,U,U,U,U,U), (d, 4, 4, 21, p, PP, 0), (void)0);
    }
    TRY(23, (U,U,U,U,U,U,U,U,U), (d, 4, 4, 1, 1, 21, 0, PP, 0), SURF; level_hook(o, (void *)d_level));      /* render target */
    TRY(28, (U,U,U,U,U,U,U,U,U), (d, 4, 4, 21, 0, 0, 0, PP, 0), (void)0);
    TRY(29, (U,U,U,U,U,U,U,U,U), (d, 4, 4, 75, 0, 0, 0, PP, 0), (void)0);
    TRY(18, (U,U,U,U,U), (d, 0, 0, 0, PP), (void)0);
    TRY(59, (U,U,U), (d, 3, PP), (void)0);
    TRY(86, (U,U,U), (d, (U)(uintptr_t)decl, PP), (void)0);
    TRY(91, (U,U,U), (d, (U)(uintptr_t)vs, PP), (void)0);
    TRY(106, (U,U,U), (d, (U)(uintptr_t)ps, PP), (void)0);
    TRY(118, (U,U,U), (d, 9, PP), (void)0);
}
static void device_hook(void)
{
    static int said; uintptr_t r = AT(uintptr_t, 0xF3C7F4), dev; size_t i;
    if (g_dev) return;
    if (!readable(r + 0x254C, 4) || !readable(dev = *(uintptr_t *)(r + 0x254C), 4) || !readable(*(uintptr_t *)dev, sizeof g_real)) {
        if (!said) { said = 1; say("Direct3D device not there yet"); }
        return;
    }
    g_device = (void *)dev; g_dev = *(void ***)dev; memcpy(g_real, g_dev, sizeof g_real);
    dummies();
    for (i = 0; i < sizeof g_devfn / sizeof *g_devfn; i++) patch(g_dev + g_devfn[i].slot, g_devfn[i].fn);
    patch(g_dev + 17, (void *)d_Present); patch(g_dev + 16, (void *)d_Reset);
    say("Direct3D followed: %u object classes, %u with surfaces", g_nclass, g_nlevel);
}
static void d3d_report(void)
{
    static const struct { unsigned s; const char *n; } t[] = { {23,"texture"}, {25,"cube"}, {24,"volume"}, {26,"vertex buffer"}, {27,"index buffer"}, {28,"render target"},
        {29,"depth"}, {36,"surface"}, {59,"state block"}, {86,"declaration"}, {91,"vertex shader"}, {106,"pixel shader"}, {118,"query"} };
    char line[500]; size_t len = 0, i; line[0] = 0;
    for (i = 0; i < sizeof t / sizeof *t; i++) if (g_made[t[i].s] != g_made_seen[t[i].s] && len < sizeof line - 60) {
        len += (size_t)snprintf(line + len, sizeof line - len, " %s %ld (game %ld in all)", t[i].n, (long)(g_made[t[i].s] - g_made_seen[t[i].s]), (long)g_made_game[t[i].s]);
        g_made_seen[t[i].s] = g_made[t[i].s];
    }
    say("  Direct3D new:%s; game calls: release %ld, addref %ld; entries kept %u", len ? line : " none", (long)g_rel_game, (long)g_ref_game, g_nres);
    g_rel_game = g_ref_game = 0;
}

/* ---- sound objects: driver is static (0x6FC038), channels as in F1C ---- */
#define DRV VA(0x6FC038)
static uint32_t *stream_next(uint32_t **node)             /* NULL ends the walk */
{
    for (;;) {
        uint32_t *o;
        if (AT(uint32_t, 0x6FC038) != VA(0x66C504)) return NULL;
        *node = *node ? (uint32_t *)(uintptr_t)(*node)[1] : *(uint32_t **)(DRV + 0x18);
        if (!*node) return NULL;
        o = (uint32_t *)(uintptr_t)(*node)[0];
        if (o && *o == VA(0x66C4DC)) return o;
    }
}
static void note_ended(void)                              /* streams whose end the game already knows */
{
    uint32_t *node = NULL, *o; unsigned i;
    while ((o = stream_next(&node))) {
        void *h = (void *)(uintptr_t)o[3];
        if (!h || o[19] != 1) continue;
        for (i = 0; i < g_nres; i++) if (g_res[i].h == h && g_res[i].kind == STREAM) break;
        if (i == g_nres && !res_add(h, STREAM, 0, SN_NONE)) return;
        g_res[i].ended = 1;
    }
}
static int was_ended(void *h) { unsigned i; for (i = 0; i < g_nres; i++) if (g_res[i].h == h && g_res[i].kind == STREAM) return g_res[i].ended; return 0; }
static void streams_after(void)
{
    uint32_t *node = NULL, *o; unsigned total = 0, busy = 0, ended = 0;
    while ((o = stream_next(&node))) {
        void *h = (void *)(uintptr_t)o[3];
        ++total;
        if (o[19] != 2) continue;
        ++busy;
        if (h && !was_ended(h) && (!m_status || m_status(h) != 2)) continue;
        ++ended;
        ((char (THIS *)(void *, int))VA(0x40B3E0))(o, 1);
    }
    say("  streams: %u, %u marked playing, %u of them had ended (released)", total, busy, ended);
}
static unsigned reset_channels(void)
{
    uint8_t *ch = *(uint8_t **)(DRV + 0x48); int i, n = *(int32_t *)(DRV + 0x4C); unsigned done = 0;
    if (AT(uint32_t, 0x6FC038) != VA(0x66C504) || !ch) return 0;
    for (i = 0; i < n && i < 256; ++i, ch += 20) {
        void *owner = *(void **)ch, *sample = *(void **)(ch + 16);
        if (owner && *(uint32_t *)owner == VA(0x66C47C) && *(uint8_t **)((uint8_t *)owner + 0x58) == ch) ((void (THIS *)(void *))VA(0x40AAA0))(owner);
        else if (sample) { ((void (WINAPI *)(void *))AT(void *, 0x66B6D4))(sample); ((void (WINAPI *)(void *))AT(void *, 0x66B6D8))(sample); *(void **)ch = NULL; }
        ++done;
    }
    return done;
}

/* ---- heap tracking. Every free on the game heap runs inside the lock (GTR2 has other threads) ---- */
static LPVOID (WINAPI *r_HeapAlloc)(HANDLE, DWORD, SIZE_T);
static BOOL   (WINAPI *r_HeapFree)(HANDLE, DWORD, LPVOID);
static LPVOID (WINAPI *r_HeapReAlloc)(HANDLE, DWORD, LPVOID, SIZE_T);
static void real_free(void *p) { r_HeapFree(GAME_HEAP, 0, p); }
/* What another thread gave up stays given up after a rewind: that thread does not go back in time. */
static struct { void *p; uint32_t death; } g_far[4096]; static unsigned g_nfar;
static void far_after_capture(void) { unsigned i; for (i = g_nfar; i-- > 0;) if (g_far[i].death <= g_s.oldest) g_far[i] = g_far[--g_nfar]; }
static void far_after_restore(uint32_t k)
{
    unsigned i;
    for (i = g_nfar; i-- > 0;) if (g_far[i].death > k) { sn_free_block(&g_s, g_far[i].p); g_far[i].death = g_s.next; }
}
static void disarm(const char *why)                       /* caller holds the Miles lock and g_cs */
{
    double t;
    if (!g_s.armed) return;
    t = now_ms(); sn_disarm(&g_s); res_flush();
    g_holding = 0; g_last_restored = 0; g_first = 0; g_resume_in = 0;
    say("saving off: %s (%d points, clean-up %.0f ms)", why, g_points, now_ms() - t);
}
static void leave_track(void)
{
    miles_on(); EnterCriticalSection(&g_cs); disarm("left the track"); LeaveCriticalSection(&g_cs); miles_off();
}
static LPVOID WINAPI my_HeapAlloc(HANDLE h, DWORD f, SIZE_T n)
{
    LPVOID p;
    if (h != GAME_HEAP) return r_HeapAlloc(h, f, n);
    tr_enter(); p = r_HeapAlloc(h, f, n); tr_leave();
    /* What another thread allocates stays its own: it does not go back in time either. */
    if (p && g_s.armed && GetCurrentThreadId() == g_main) {
        EnterCriticalSection(&g_cs);
        if (g_s.armed) { ++g_allocs; sn_add_block(&g_s, p, (uint32_t)n); }
        LeaveCriticalSection(&g_cs);
    }
    return p;
}
static BOOL WINAPI my_HeapFree(HANDLE h, DWORD f, LPVOID p)
{
    BOOL r = TRUE;
    if (!p || h != GAME_HEAP) return r_HeapFree(h, f, p);
    if (g_s.armed && GAME_STATE != 5) leave_track();
    EnterCriticalSection(&g_cs);
    if (g_s.armed) ++g_frees;
    if (!g_s.armed || !sn_free_block(&g_s, p)) r = r_HeapFree(h, f, p);
    else if (GetCurrentThreadId() != g_main && g_nfar < 4096) { g_far[g_nfar].p = p; g_far[g_nfar++].death = g_s.next; }
    LeaveCriticalSection(&g_cs);
    return r;
}
static LPVOID WINAPI my_HeapReAlloc(HANDLE h, DWORD f, LPVOID p, SIZE_T n)
{
    LPVOID q; SIZE_T old;
    if (h != GAME_HEAP || !p) return r_HeapReAlloc(h, f, p, n);
    if (g_s.armed && GAME_STATE != 5) leave_track();
    EnterCriticalSection(&g_cs);
    if (!g_s.armed) { tr_enter(); q = r_HeapReAlloc(h, f, p, n); tr_leave(); }
    else if (f & HEAP_REALLOC_IN_PLACE_ONLY) q = NULL;
    else {
        old = HeapSize(h, 0, p);
        q = old == (SIZE_T)-1 ? NULL : my_HeapAlloc(h, f & HEAP_ZERO_MEMORY, n);
        if (q) { memcpy(q, p, old < n ? old : n); my_HeapFree(h, 0, p); }
    }
    LeaveCriticalSection(&g_cs);
    return q;
}
static void born(void *h, int kind)
{
    if (!h || !g_s.armed) return;
    EnterCriticalSection(&g_cs);
    if (g_s.armed) res_add(h, kind, g_s.next, SN_NONE);
    LeaveCriticalSection(&g_cs);
}
static int closing(void *h, int kind)
{
    int held = 0;
    if (!h || !g_s.armed) return 0;
    if (GAME_STATE != 5) { leave_track(); return 0; }
    miles_on(); EnterCriticalSection(&g_cs);
    if (g_s.armed) {
        if (kind == STREAM) note_ended();                 /* before the game clears it */
        held = res_hold(h, kind);
        if (held && kind == STREAM) pause_stream(h, 1);
    }
    LeaveCriticalSection(&g_cs); miles_off();
    return held;
}
static void *WINAPI my_open_stream(void *d, const char *name, int mem) { void *h = r_open_stream(d, name, mem); born(h, STREAM); return h; }
static void WINAPI my_close_stream(void *h)   { if (!closing(h, STREAM)) r_close_stream(h); }
static void WINAPI my_release_sample(void *h) { if (!closing(h, SAMPLE)) r_release_sample(h); }
static HANDLE WINAPI my_CreateMutexA(void *a, BOOL o, const char *n) { HANDLE h = r_CreateMutexA(a, o, n); born(h, MUTEX); return h; }
static BOOL WINAPI my_CloseHandle(HANDLE h)
{
    uintptr_t ra = (uintptr_t)__builtin_return_address(0);
    if (ra - VA(0x481030) < 0x20 && closing(h, MUTEX)) return TRUE;   /* the game's mutex class only */
    return r_CloseHandle(h);
}
static int iat_hook(uint32_t va, void *fn, void *orig)
{
    void **p = (void **)VA(va); DWORD old;
    if (!*p || !VirtualProtect(p, 4, PAGE_READWRITE, &old)) return 0;
    memcpy(orig, p, 4);                                   /* before the swap: other threads may call at once */
    InterlockedExchange((volatile LONG *)p, (LONG)(uintptr_t)fn);
    VirtualProtect(p, 4, old, &old);
    return 1;
}

/* ---- keyboard: hide R (Instant Replay) from the game while Ctrl+Shift is held ---- */
#ifdef RL_TEST
static uint8_t g_testkeys[256];
static int down(int vk) { return g_testkeys[vk]; }
static int focused(void) { return 1; }
#else
static int down(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
static int focused(void) { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
#endif
static LONG (WINAPI *r_state)(void *, DWORD, uint8_t *);
static LONG (WINAPI *r_data)(void *, DWORD, uint8_t *, DWORD *, DWORD);
static int hiding(void *d) { return d == AT(void *, 0x949BD0) && down(VK_CONTROL) && down(VK_SHIFT); }
static LONG WINAPI k_state(void *d, DWORD n, uint8_t *b) { LONG r = r_state(d, n, b); if (r >= 0 && n == 256 && hiding(d)) b[0x13] = 0; return r; }
static LONG WINAPI k_data(void *d, DWORD size, uint8_t *b, DWORD *n, DWORD f)
{
    LONG r = r_data(d, size, b, n, f); DWORD i;
    if (r >= 0 && b && n && size >= 8 && hiding(d))
        for (i = 0; i < *n; i++) { DWORD ofs; memcpy(&ofs, b + i * size, 4); if (ofs == 0x13) memset(b + i * size + 4, 0, 4); }
    return r;
}
static void keyboard_hook(void)
{
    void **d = AT(void **, 0x949BD0), **vt;
    if (r_state || !readable((uintptr_t)d, 4) || !readable((uintptr_t)(vt = *(void ***)d), 44)) return;
    memcpy(&r_data, vt + 10, 4); memcpy(&r_state, vt + 9, 4);
    say("keyboard hook: %s", patch(vt + 9, (void *)k_state) && patch(vt + 10, (void *)k_data) ? "ok" : "failed, R may start Instant Replay");
}

/* ---- GTR2's own other threads stand still during a rewind ---- */
static HANDLE g_thr[8]; static unsigned g_nthr;
static void find_threads(void)
{
    LONG (WINAPI *q)(HANDLE, int, void *, ULONG, ULONG *) = NULL; FARPROC p = GetProcAddress(GetModuleHandleA("ntdll"), "NtQueryInformationThread");
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); THREADENTRY32 te = { .dwSize = sizeof te };
    memcpy(&q, &p, sizeof q);
    while (g_nthr) CloseHandle(g_thr[--g_nthr]);
    if (s == INVALID_HANDLE_VALUE) return;
    if (q && Thread32First(s, &te)) do {
        void *start = NULL; HANDLE t;
        if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId() || g_nthr == 8) continue;
        if (!(t = OpenThread(THREAD_QUERY_INFORMATION | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID))) continue;
        if (q(t, 9, &start, sizeof start, NULL) >= 0 && from_game(start)) { g_thr[g_nthr++] = t; say("  other game thread: 0x%08X", (unsigned)((uintptr_t)start - g_base + PREFERRED)); }
        else CloseHandle(t);
    } while (Thread32Next(s, &te));
    CloseHandle(s);
}
/* Holding the heap lock first means none of them is stopped inside the heap. */
static void hold_threads(int on)
{
    unsigned i; CONTEXT c;
    if (on) HeapLock(GAME_HEAP);
    for (i = 0; i < g_nthr; i++) {
        if (!on) ResumeThread(g_thr[i]);
        else if (SuspendThread(g_thr[i]) != (DWORD)-1) { c.ContextFlags = CONTEXT_CONTROL; GetThreadContext(g_thr[i], &c); }   /* waits until it really stands */
    }
    if (!on) HeapUnlock(GAME_HEAP);
}

/* ---- the replay file: position is outside the game's memory ---- */
static void *replay_file(uint32_t holder)
{
    uint8_t *rec = AT(uint8_t *, holder), *f; int32_t kind; static int told;
    if (RECORDER != 1 || !readable((uintptr_t)rec + 0x6F4, 0x20)) return NULL;
    if (*(uint32_t *)(rec + 0x6F4) != VA(0x6AE434) && *(uint32_t *)(rec + 0x6F4) != VA(0x6AE4CC)) return NULL;
    f = *(uint8_t **)(rec + 0x6F8); kind = *(int32_t *)(rec + 0x708);
    if (f && kind && kind != 5) f = readable((uintptr_t)f, 0x60) ? *(uint8_t **)(f + 0x40) : NULL;   /* packed stream: its file */
    if (f && !told) { told = 1; say("  replay file: kind %d", (int)kind); }
    return kind == 5 || !readable((uintptr_t)f, 0x20) ? NULL : f;
}
static void file_seek(void *f, int32_t off, int how) { ((int (__cdecl *)(void *, int, int))VA(0x63CC5D))(f, off, how); }
static const uint32_t g_holder[2] = { 0xB697D4, 0xB697F4 };

/* ---- points ---- */
static void read_pages(void) { if (g_page) { tr_query(g_page, !g_page_open, &g_regions, &g_written); g_page_open = 1; } }
static void pages_clean(void) { unsigned a, b; if (g_page) { tr_query(g_page, 1, &a, &b); g_page_open = 0; } }   /* after a rewind memory equals the point */
static unsigned free_mb(void) { MEMORYSTATUSEX m = { .dwLength = sizeof m }; GlobalMemoryStatusEx(&m); return (unsigned)(m.ullAvailVirtual >> 20); }
/* GTR2 allocates part of its memory before plugins start. Done once per race, while everything waits. */
static void adopt(void)
{
    static uint8_t *cand[2048], *want[2048]; static uint8_t mark[2048]; MEMORY_BASIC_INFORMATION m; PROCESS_HEAP_ENTRY e; HANDLE h = GAME_HEAP;
    uint8_t *p = NULL, *last = NULL; unsigned n = 0, k = 0, i, done; int lost; double t = now_ms(); SIZE_T bytes;
    if (!g_page || !h || free_mb() < 200) return;
    HeapLock(h);
    while (VirtualQuery(p, &m, sizeof m)) {
        if (m.State != MEM_FREE && m.Type == MEM_PRIVATE && m.AllocationProtect == PAGE_READWRITE && (uint8_t *)m.AllocationBase != last) {
            last = m.AllocationBase;
            if (n < 2048 && last != (uint8_t *)h && !tr_tracked(last)) { mark[n] = 0; cand[n++] = last; }
        }
        if ((uintptr_t)m.BaseAddress + m.RegionSize <= (uintptr_t)p) break;
        p = (uint8_t *)m.BaseAddress + m.RegionSize;
    }
    memset(&e, 0, sizeof e);
    while (n && HeapWalk(h, &e)) if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) {
        unsigned lo = 0, hi = n;                          /* the last candidate at or below this block */
        while (hi - lo > 1) { unsigned mid = (lo + hi) / 2; if (cand[mid] <= (uint8_t *)e.lpData) lo = mid; else hi = mid; }
        if (cand[lo] <= (uint8_t *)e.lpData && !mark[lo] && VirtualQuery(e.lpData, &m, sizeof m) && m.AllocationBase == cand[lo]) mark[lo] = 1;
    }
    for (i = 0; i < n; i++) if (mark[i]) want[k++] = cand[i];
    bytes = tr_adopt(want, k, &done, &lost);
    HeapUnlock(h);
    say("older memory: %u of %u regions, %.1f MB made trackable in %.0f ms%s", done, k, bytes / 1048576.0, now_ms() - t, lost ? "; AN ADDRESS WAS LOST" : "");
    if (done < k) say("  refused: type %u, protection %u, scattered %u, section %u, view %u, release %u, watch %u (error %u)", tr_why[0], tr_why[1], tr_why[2], tr_why[3], tr_why[4], tr_why[5], tr_why[6], tr_why[7]);
}
static int arm(void)
{
    /* Restored: everything the game owns. Left alone: the C runtime's data (open files, locks, heap handle). */
    static const uint32_t stat[][2] = { { 0x6E0000, 0x6FA830 }, { 0x6FBE80, 0xF40970 } }, pin[][2] = { { 0x6FA830, 0x6FBE80 }, { 0xF40970, 0xF42928 } };
    PROCESS_HEAP_ENTRY e; HANDLE h = GAME_HEAP; double t = now_ms(); uint32_t n = 0; uint64_t bytes = 0; int ok = 1; unsigned i, mb = free_mb();
    if (!h || mb < 500) { say("not saving: only %u MB of address space left", mb); return 0; }
    for (i = 0; i < 2; i++) {
        g_s.stat[i] = (SnRange){ (uint8_t *)VA(stat[i][0]), stat[i][1] - stat[i][0] };
        g_s.pin[i]  = (SnRange){ (uint8_t *)VA(pin[i][0]),  pin[i][1] - pin[i][0] };
    }
    g_s.nstat = g_s.npin = 2; g_s.after_restore = pages_clean; g_nres = g_nfar = 0; g_main = GetCurrentThreadId();
    if (!sn_arm(&g_s, g_keep >> g_tries, (uint64_t)g_undo_mb << 20, real_free)) { say("not saving: out of memory"); return 0; }
    memset(&e, 0, sizeof e);
    HeapLock(h);
    while (ok && HeapWalk(h, &e))
        if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) { ok = sn_add_block(&g_s, e.lpData, e.cbData); ++n; bytes += e.cbData; }
    ok = ok && GetLastError() == ERROR_NO_MORE_ITEMS;
    HeapUnlock(h);
    ok = ok && sn_reserve(&g_s, 1100000);
    say("listed %u blocks, %.1f MB, %.0f ms; %u MB of address space free", (unsigned)n, bytes / 1048576.0, now_ms() - t, mb);
    if (!ok) disarm("could not list the heap");
    return ok;
}
static double g_st_sum, g_st_max, g_point_ms, g_trim_sum; static unsigned g_st_n; static int g_after_point;
static void store_some(double ms)                         /* the slow half of a point, a little every frame */
{
    double t; int done;
    if (!g_s.pending) return;
    t = now_ms(); done = sn_work(&g_s, ms); t = now_ms() - t;
    g_st_sum += t; ++g_st_n; if (t > g_st_max) g_st_max = t;
    if (done) say("  stored: %.1f ms of work over %u frames, longest %.2f ms; changed %u KB, undo %.0f MB; clean-up since the last point %.1f ms",
                  g_st_sum, g_st_n, g_st_max, (unsigned)(g_s.changed_bytes >> 10), g_s.undo_bytes / 1048576.0, g_trim_sum);
    if (done) g_trim_sum = 0;
}
static int capture(void)
{
    uint32_t user[4] = {0}; double t = now_ms(), t1, t2, t3; int ok, i; unsigned mb;
    for (i = 0; i < 2; i++) {
        void *f = replay_file(g_holder[i]);
        if (!f) continue;
        file_seek(f, 0, 1);                               /* writes out the buffer */
        user[i * 2] = (uint32_t)(uintptr_t)f;
        user[i * 2 + 1] = (uint32_t)((int (__cdecl *)(int, int, int))VA(0x647D82))(*(int32_t *)((uint8_t *)f + 16), 0, 1);
    }
    block_capture(g_s.next); t1 = now_ms();
    if (g_s.pre && g_page_open) sn_pre_done(&g_s, g_page);
    read_pages(); t2 = now_ms();
    if (g_s.pending) say("  the last point was not stored in time: finishing it now");
    ok = sn_capture(&g_s, CLOCK, user); g_page_open = 0; ++g_points; t3 = now_ms();
    g_st_sum = g_st_max = 0; g_st_n = 0;
    if (ok) { res_after_capture(); far_after_capture(); }
    mb = free_mb();
    if (mb < 300 && g_s.keep > 3) { g_s.keep -= mb < 200 && g_s.keep > 6 ? 3 : 1; say("  memory is short (%u MB): keeping %u points", mb, (unsigned)g_s.keep); }
    say("point %u at %.2f s: %s %.1f ms (state %.1f, pages %.1f, copy %.1f; %.1f early), %u KB copied (+%u before, %u untracked), blocks %u+%u held, copy %.0f MB, undo %.0f MB, allocs %u, frees %u, pages %u of %u regions, %u MB free",
        (unsigned)(g_s.next - 1), CLOCK, ok ? "ok" : "FAILED", g_point_ms = now_ms() - t, t1 - t, t2 - t1, t3 - t2, g_early_ms, (unsigned)g_s.ncopy * 4u, (unsigned)(g_s.staged - g_s.ncopy) * 4u, (unsigned)g_s.untracked * 4u, (unsigned)g_s.live_blocks,
        (unsigned)g_s.dead_blocks, g_s.shadow_bytes / 1048576.0, g_s.undo_bytes / 1048576.0, (unsigned)g_allocs, (unsigned)g_frees, g_written, g_regions, mb);
    g_after_point = 1; g_early_ms = 0; g_allocs = g_frees = 0; g_last_capture = CLOCK;
    return ok;
}
static void tell(const char *m) { snprintf(g_msg, sizeof g_msg, "%s", m); g_msg_until = now_ms() + 3000; say("message: %s", m); }
static void failed(const char *why)
{
    disarm(why);
    if (++g_tries >= 3) { g_failed = 1; say("rewinding stays off in this race"); return; }
    g_failed = 2; g_retry = CLOCK + 10; say("trying again in 10 s with fewer points");
}
static void set_pause(int on)                             /* what the pause key does (0x59DCF0) */
{
    ((void (THIS *)(void *, int))VA(0x432900))((void *)VA(0x944608), on);
    ((void (THIS *)(void *))VA(on ? 0x5480E0u : 0x548100u))((void *)VA(0xB6A308));
}
/* Input and stopwatch readings belong to the present, not to the point. */
static uint8_t g_live[65536];
static void keep_live(int put)
{
    uint8_t *a[2] = { (uint8_t *)VA(0x949F4C), AT(uint8_t *, 0xF3AE78) }; uint32_t n[2] = { 0x100, (uint32_t)AT(int32_t, 0x6F9C98) * 0x60 }, o = 0; int i;
    for (i = 0; i < 2; i++) {
        if (!n[i] || o + n[i] > sizeof g_live || !readable((uintptr_t)a[i], n[i])) continue;
        if (put) memcpy(a[i], g_live + o, n[i]); else memcpy(g_live + o, a[i], n[i]);
        o += n[i];
    }
}
static void rewind_now(void)
{
    double from = CLOCK, t; uint32_t k, low, user[4]; int ok, i; unsigned back, gone, ch; LONG hr;
    if (!g_first) return;
    low = g_first > g_s.oldest ? g_first : g_s.oldest;
    if (g_holding && g_last_restored) {
        if (g_last_restored <= low) { snprintf(g_msg, sizeof g_msg, "NO EARLIER POINT: PRESS ANY KEY"); return; }
        k = g_last_restored - 1;
    } else for (k = g_s.next - 1; k > low && sn_get(&g_s, k)->clock > from - g_interval * 0.6; --k) ;
    memcpy(user, sn_get(&g_s, k)->user, sizeof user);
    for (i = 0; i < 2; i++) {
        void *f = replay_file(g_holder[i]);
        if ((uint32_t)(uintptr_t)f != user[i * 2]) { say("  replay file %d changed: it will not be wound back", i); user[i * 2] = 0; }
        if (f) file_seek(f, 0, 1);
    }
    say("REWIND to point %u: %.2f s -> %.2f s", (unsigned)k, from, sn_get(&g_s, k)->clock);
    if (g_page) {
        uint32_t missed; t = now_ms(); read_pages(); missed = sn_verify(&g_s);
        say("  tracking check: %u missed, %.1f ms", (unsigned)missed, now_ms() - t);
        if (missed) { g_s.page = NULL; g_page = NULL; say("  tracking switched off, comparing everything from now on"); }
    }
    t = now_ms();
    note_ended();
    res_restore(k, &back, &gone);
    keep_live(0); hold_threads(1);
    ok = sn_restore(&g_s, k);
    if (ok) far_after_restore(k);
    keep_live(1); hold_threads(0);
    if (!ok) { say("  FAILED"); failed("rewind failed"); return; }
    for (i = 0; i < 2; i++) if (user[i * 2]) file_seek((void *)(uintptr_t)user[i * 2], (int32_t)user[i * 2 + 1], 0);
    say("  memory back in %.1f ms, clock %.2f; outside objects: %u taken back, %u closed", now_ms() - t, CLOCK, back, gone);
    hr = block_apply(k);
    ch = reset_channels();
    say("  render state %s (%08X), %u sound channels emptied", hr >= 0 ? "back" : "NOT back", (unsigned)hr, ch);
    streams_after();
    g_last_restored = k; g_last_capture = CLOCK; ++g_rewinds; g_since = 0;
    set_pause(1);
    g_holding = 1; g_keys_clear = 0; g_resume_in = 0; g_msg_until = 0;
    snprintf(g_msg, sizeof g_msg, "REWOUND TO %d:%02d   PRESS ANY KEY", (int)CLOCK / 60, (int)CLOCK % 60);
}

/* ---- once per frame, game thread ---- */
static int any_key(void)
{
    int vk;
    for (vk = 1; vk < 255; ++vk) {
        if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || (vk >= VK_LSHIFT && vk <= VK_RMENU) || vk == 'R' || vk == VK_ESCAPE) continue;
        if (down(vk)) return 1;
    }
    return 0;
}
static int is_racing(void) { return GAME_STATE == 5 && SESSION == 6 && PHASE != 8 && RECORDER != 2 && CLOCK < 1e5; }
static double g_prev, g_worst, g_sum; static unsigned g_nf; static int g_skip, g_adopted;
static void on_frame(int hot)
{
    static int32_t old_phase = -1, old_paused = -1; double t = now_ms(), frame; int edge = hot && !g_hot_prev;
    g_hot_prev = hot;
    if (PHASE != old_phase || PAUSED != old_paused) {
        old_phase = PHASE; old_paused = PAUSED;
        say("session %d, phase %d, paused %d, recorder %d, clock %.3f", (int)SESSION, (int)old_phase, (int)old_paused, (int)RECORDER, CLOCK);
    }
    frame = g_prev > 0 ? t - g_prev : 0;
    if (g_after_point) { g_after_point = 0; say("  the whole frame with the point: %.1f ms", frame); }
    if (g_prev > 0 && !g_skip) { double d = t - g_prev; g_sum += d; ++g_nf; if (d > g_worst) g_worst = d; }
    g_prev = t; g_skip = 0;
    if (g_since != 0xFFFFFFFFu && ++g_since <= 1000 && (g_since == 1 || g_since == 10 || g_since == 100 || g_since == 1000)) say("  %u frames after the rewind", g_since);
    if (edge && !g_holding && GAME_STATE == 5 && RECORDER != 2) {   /* never leave the key without an answer */
        const char *m = SESSION != 6 ? "REWIND WORKS ONLY IN A RACE" : PHASE == 8 ? "RACE IS OVER: NO REWIND" : g_failed ? "REWIND IS OFF: SEE THE LOG" :
                        PAUSED ? "CONTINUE THE RACE FIRST" : !g_s.armed || !g_first ? "NO POINT SAVED YET" : NULL;
        if (m) { device_hook(); tell(m); }
    }
    if (!is_racing()) { g_failed = g_tries = 0; g_adopted = 0; disarm(RECORDER == 2 ? "replay playback" : PHASE == 8 ? "race over" : "session changed"); g_holding = 0; return; }
    if (g_s.armed && !g_holding && CLOCK < g_last_capture - 0.001) disarm("clock went back (restart)");
    if (!g_adopted) { g_adopted = 1; adopt(); g_skip = 1; }
    if (g_s.armed) {
        store_some(frame * 0.1 < 0.3 ? 0.3 : frame * 0.1 > 1.5 ? 1.5 : frame * 0.1);
        if (g_s.failed) { say("  engine: %s", g_s.failed == 2 ? "a new block was not on the stage" : "out of memory"); if (g_holding) set_pause(0); failed("a point could not be stored"); return; }
    }
    if (g_holding) {
        if (!PAUSED) { g_holding = 0; g_last_restored = 0; g_resume_in = 0; say("resumed by the game"); }
        else if (edge && g_s.armed) { g_resume_in = 0; g_skip = 1; rewind_now(); }
        else if (g_resume_in) { if (!--g_resume_in) { set_pause(0); g_holding = 0; g_last_restored = 0; say("resumed"); } }
        else if (!g_keys_clear) g_keys_clear = !any_key() && !hot;
        else if (focused() && any_key()) g_resume_in = 5;  /* the pause key also resumes by itself: let it */
        return;
    }
    if (g_s.armed) {
        double a = now_ms(), lim = frame * 0.06 < 0.15 ? 0.15 : frame * 0.06 > 1 ? 1 : frame * 0.06, d;
        do { sn_trim(&g_s, 50); d = now_ms() - a; } while (d < lim && g_s.heldpos < g_s.nheld && g_s.blk[g_s.held[g_s.heldpos]].death <= g_s.oldest);
        g_trim_sum += d;
    }
    if (g_failed == 2 && (CLOCK >= g_retry || CLOCK < g_retry - 11)) g_failed = 0;
    if (PAUSED || g_failed || (PHASE != 4 && PHASE != 5) || CLOCK < 2.5) return;
    if (!g_s.armed) {
        g_skip = 1; g_points = 0;
        if (!offline()) { g_failed = 1; say("not saving: online session"); return; }
        device_hook(); keyboard_hook(); find_threads();
        if (!g_dev) { g_failed = 1; say("not saving: no Direct3D device"); return; }
        if (!arm() || !capture()) { failed("not available"); return; }
        if (PHASE == 5) g_first = g_s.next - 1;
        say("first copy made in phase %d, %.0f ms in all", (int)PHASE, now_ms() - t);
        return;
    }
    if (!g_first && PHASE == 5) {
        g_skip = 1; g_worst = g_sum = 0; g_nf = 0;
        if (!capture()) { failed("a point failed"); return; }
        g_first = g_s.next - 1; say("green: rewinding possible from here");
        return;
    }
    if (edge) { g_skip = 1; rewind_now(); return; }
    sn_pre_work(&g_s, frame * 0.1 < 0.4 ? 0.4 : frame * 0.1 > 1.5 ? 1.5 : frame * 0.1);
    if (g_page && !g_page_open && CLOCK - g_last_capture >= g_interval - 0.25 && !g_s.pending) { double a = now_ms(); read_pages(); sn_pre(&g_s); g_early_ms = now_ms() - a; }
    else if (CLOCK - g_last_capture >= g_interval && (!g_s.pending || CLOCK - g_last_capture >= g_interval * 1.5)) {
        if (g_nf) say("  %u frames since the last point: average %.2f ms, longest %.1f ms", g_nf, g_sum / g_nf, g_worst);
        g_worst = g_sum = 0; g_nf = 0; g_skip = 1;
        if (!capture()) { failed("a point failed"); return; }
        if (g_overflow) { g_overflow = 0; failed("too many outside objects"); return; }
        if (g_points % 6 == 0) d3d_report();
    }
}

/* A crash that the game or Windows would swallow still leaves a line here. */
static LONG CALLBACK on_exception(EXCEPTION_POINTERS *x)
{
    static LONG n; DWORD c = x->ExceptionRecord->ExceptionCode; uintptr_t a = (uintptr_t)x->ExceptionRecord->ExceptionAddress;
    if ((c == EXCEPTION_ACCESS_VIOLATION || c == EXCEPTION_ILLEGAL_INSTRUCTION || c == EXCEPTION_STACK_OVERFLOW || c == EXCEPTION_INT_DIVIDE_BY_ZERO || c == 0xC0000374) &&
        g_ready && InterlockedIncrement(&n) <= 12) {
        HMODULE m = NULL; char f[MAX_PATH] = "?"; const char *s;
        if (GetModuleHandleExA(6, (LPCSTR)a, &m)) GetModuleFileNameA(m, f, sizeof f);
        s = strrchr(f, '\\');
        say("EXCEPTION %08X in %s at 0x%08X, address %08X, %u rewinds so far, frame %d after the last", (unsigned)c, s ? s + 1 : f,
            (unsigned)(from_game((void *)a) ? a - g_base + PREFERRED : a - (uintptr_t)m), (unsigned)(x->ExceptionRecord->NumberParameters > 1 ? x->ExceptionRecord->ExceptionInformation[1] : 0), g_rewinds, (int)g_since);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

/* ---- start and stop, called by the game's plugin loader ---- */
static void start(void)
{
    char path[MAX_PATH], prev[MAX_PATH], ini[MAX_PATH], *s; HMODULE pin, mss; DWORD_PTR pm = 0, sm = 0; unsigned cores = 0, n; uint32_t bad; FARPROC p; int v;
    if (g_log) return;
    if (!g_base) g_base = (uintptr_t)GetModuleHandleA(NULL);
    QueryPerformanceFrequency(&g_freq); QueryPerformanceCounter(&g_t0);
    ini[0] = 0;
    if (GetModuleFileNameA(g_self, path, sizeof path - 24) && (s = strrchr(path, '\\'))) {
        strcpy(s + 1, "rewind.ini"); strcpy(ini, path);
        strcpy(s + 1, "rewind_log_prev.txt"); strcpy(prev, path);
        strcpy(s + 1, "rewind_log.txt"); CopyFileA(path, prev, FALSE); g_log = fopen(path, "w");
    }
    say("GTR2 rewind " VERSION " (Ctrl+Shift+R), program loaded at 0x%08X", (unsigned)g_base);
    if (!GetPrivateProfileIntA("Rewind", "Enabled", 1, ini)) { say("switched off in rewind.ini"); return; }
    v = (int)GetPrivateProfileIntA("Rewind", "SecondsBetweenPoints", 5, ini); if (v >= 2 && v <= 60) g_interval = v;
    v = (int)GetPrivateProfileIntA("Rewind", "PointsKept", 12, ini);          if (v >= 2 && v <= 40) g_keep = (uint32_t)v;
    v = (int)GetPrivateProfileIntA("Rewind", "MaxUndoMB", 1000, ini);         if (v >= 100 && v <= 4000) g_undo_mb = (uint32_t)v;
#ifndef RL_TEST
    if ((bad = program_differs())) { say("not the expected GTR2.exe (0x%08X differs): nothing hooked", (unsigned)bad); return; }
#else
    (void)bad;
#endif
    if (!GetModuleHandleExA(5 /* pin, from address */, (LPCSTR)(void *)&start, &pin)) { say("cannot stay loaded: nothing hooked"); return; }
    InitializeCriticalSection(&g_cs);
    if ((mss = GetModuleHandleA("mss32.dll"))) {
        p = GetProcAddress(mss, "_AIL_lock@0");           memcpy(&m_lock, &p, 4);
        p = GetProcAddress(mss, "_AIL_unlock@0");         memcpy(&m_unlock, &p, 4);
        p = GetProcAddress(mss, "_AIL_stream_status@4");  memcpy(&m_status, &p, 4);
        if (!m_lock || !m_unlock) m_lock = m_unlock = NULL;
    }
    if (tr_init()) g_page = VirtualAlloc(NULL, TR_PAGES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    g_s.page = g_page;
    if (!iat_hook(0x66B1F0, my_HeapFree, &r_HeapFree) || !iat_hook(0x66B1D0, my_HeapReAlloc, &r_HeapReAlloc) || !iat_hook(0x66B1CC, my_HeapAlloc, &r_HeapAlloc) ||
        !iat_hook(0x66B6F4, my_open_stream, &r_open_stream) || !iat_hook(0x66B694, my_close_stream, &r_close_stream) || !iat_hook(0x66B68C, my_release_sample, &r_release_sample) ||
        !iat_hook(0x66B0C8, my_CreateMutexA, &r_CreateMutexA) || !iat_hook(0x66B0C4, my_CloseHandle, &r_CloseHandle) ||
        !iat_hook(0x66B630, x_tex, &r_xtex) || !iat_hook(0x66B640, x_cube, &r_xcube) || !iat_hook(0x66B644, x_vol, &r_xvol)) { say("import table hook failed: rewinding stays off"); return; }
    AddVectoredExceptionHandler(0, on_exception);
    GetProcessAffinityMask(GetCurrentProcess(), &pm, &sm);
    for (; pm; pm &= pm - 1) ++cores;
    n = cores >= 12 ? 6 : cores > 5 ? 4 : cores > 1 ? cores - 1 : 0;
    sn_threads(n);
    say("ready: a point every %.0f s, %u kept, up to %u MB; page tracking %s, %u helpers, sound lock %s", g_interval, (unsigned)g_keep, (unsigned)g_undo_mb,
        g_page ? "on" : "NOT AVAILABLE", n, m_lock ? "found" : "missing");
    g_ready = 1;
}
static void stop(void)
{
    if (!g_ready) return;
    miles_on(); EnterCriticalSection(&g_cs); g_ready = 0; disarm("game closing"); say("stopped, %u rewinds", g_rewinds); LeaveCriticalSection(&g_cs); miles_off();
}

/* ---- objects the loader expects (0x51CE60); see README ---- */
static THIS int m_zero(void *t)  { (void)t; return 0; }
static THIS int m_start(void *t) { (void)t; start(); return 0; }
static THIS int m_stop(void *t)  { (void)t; stop(); return 0; }
static __attribute__((thiscall, force_align_arg_pointer)) int m_frame(void *t)
{
    int hot, lock; (void)t;
    if (!g_ready) return 0;
    hot = down(VK_CONTROL) && down(VK_SHIFT) && down('R') && focused();
    /* Miles calls the game's file functions from its own thread, and those need g_cs: take its lock first, but only when needed. */
    lock = g_s.armed ? hot || !is_racing() || CLOCK < g_last_capture || CLOCK - g_last_capture >= g_interval || (!g_first && PHASE == 5)
                     : is_racing() && !PAUSED && g_failed != 1 && CLOCK >= 2.5;
    if (lock) miles_on();
    EnterCriticalSection(&g_cs); on_frame(hot); LeaveCriticalSection(&g_cs);
    if (lock) miles_off();
    return 0;                                             /* no, we do not want graphics data */
}
static THIS void *m_delete(void *t, int flag) { (void)flag; return t; }
static const void *const g_object_vt[] = { m_delete, m_zero, m_zero, m_zero, m_zero, m_zero, m_start, m_stop, m_zero, m_zero,
    m_zero, m_zero, m_frame /* +0x30 */, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero, m_zero };
static struct { const void *const *vt; } g_object = { g_object_vt };
static THIS const char *i_name(void *t) { (void)t; return "Rewind"; }
static THIS const char *i_desc(void *t) { (void)t; return "Ctrl+Shift+R: go back about 5 seconds in an offline race."; }
static THIS const char *i_sub(void *t)  { (void)t; return "Internals"; }
static THIS int i_one(void *t) { (void)t; return 1; }
static THIS void *i_object(void *t) { (void)t; return &g_object; }
static const void *const g_info_vt[] = { m_delete, i_name, i_name, i_desc, i_one, i_sub, i_one, i_object, m_zero, m_zero };
static struct { const void *const *vt; } g_info = { g_info_vt };

EXPORT const char *__cdecl GetPluginName(void) { return "Rewind"; }
EXPORT unsigned __cdecl GetPluginVersion(void) { return 3; }
EXPORT void *__cdecl GetPluginObjectInfo(unsigned i) { return i == 0 ? (void *)&g_info : NULL; }
#ifdef RL_TEST
EXPORT void __cdecl TestSetBase(uintptr_t b) { g_base = b; }
EXPORT void __cdecl TestKey(int vk, int on) { g_testkeys[vk] = (uint8_t)on; }
EXPORT uint32_t __cdecl TestSigs(uintptr_t b) { uintptr_t o = g_base; uint32_t r; g_base = b; r = program_differs(); g_base = o; return r; }
#endif
BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r)
{
    (void)r;
    if (why == DLL_PROCESS_ATTACH) { g_self = h; DisableThreadLibraryCalls(h); }
    return TRUE;
}
