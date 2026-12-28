/* Tire Choice: every compound of the player's car in the race pit menu, offline only.
 *
 * The game builds the pit menu's tire list with 0x4A5820(menu, n) = n-th compound on
 * offer. It leaves out every dry compound except the one locked at menu+0x15C, which
 * 0x4A5330 sets to the starting compound. For the player's own menu this mod hides the
 * lock during that one call; AI cars have their own menus and keep it. See README.md. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include "f1c_hook.h"
#include "protected_plugin_abi.h"

#define MOD_ID "tire_choice"
#define MOD_VERSION "0.1.0"

#define I32(a) (*(volatile int32_t *)(uintptr_t)(a))
#define SESSION_TYPE I32(0x007C56A4u)      /* 7 = race */
#define PLAYER_VEH   ((uint32_t)I32(0x007C54E8u))
#define LIST_FN      0x004A5820u
#define MENU_BRAND   0x158                 /* tire file: +16 number of compounds, +20 compounds */
#define MENU_LOCK    0x15C                 /* index of the only dry compound allowed, -1 = no limit */
#define COMPOUND_SIZE 680                  /* +0 name, +20 WetWeather */

/* 0x4A5820 up to and including the read of menu+0x15C, so a changed layout is refused */
static const uint8_t g_sig[26] = { 0x53, 0x55, 0x8B, 0x6C, 0x24, 0x0C, 0x85, 0xED, 0x56, 0x57, 0x8B, 0xF9, 0x7E, 0x6A,
                                   0x8B, 0x87, 0x5C, 0x01, 0x00, 0x00, 0x33, 0xDB, 0x85, 0xC0, 0x7C, 0x0E };
#define STOLEN 6                           /* push ebx; push ebp; mov ebp,[esp+12] */
typedef void *(__attribute__((thiscall)) *ListFn)(void *, int);

static HMODULE g_module;
static char g_log[MAX_PATH], g_ini[MAX_PATH];
static F1CDetour g_hook;
static uint32_t g_said_brand;
static int g_said_lock = -1, g_lines;

static void say(const char *f, ...)
{
    char m[600]; va_list v; FILE *h;
    va_start(v, f); vsnprintf(m, sizeof m, f, v); va_end(v);
    if (++g_lines > 200 || !(h = fopen(g_log, "a"))) return;
    fprintf(h, "%s\n", m);
    fclose(h);
}
static int online(void) { uint32_t m = (uint32_t)I32(0x007CD25Cu); return m && I32(m + 0x3FC4u) != 0; }

/* One line per race with the compounds on offer. */
static void report(uint32_t brand, int lock)
{
    char m[500] = ""; int i, n, len = 0; uint32_t c;
    if (!brand || (brand == g_said_brand && lock == g_said_lock)) return;
    g_said_brand = brand; g_said_lock = lock;
    n = I32(brand + 16); c = (uint32_t)I32(brand + 20);
    for (i = 0; c && i < n && len < (int)sizeof m - 1; ++i, c += COMPOUND_SIZE) {
        const char *name = (const char *)(uintptr_t)I32(c);
        len += snprintf(m + len, sizeof m - (size_t)len, "%s%.40s%s%s", i ? ", " : "", name ? name : "(no name)",
                        *(volatile uint8_t *)(uintptr_t)(c + 20) ? " (wet)" : "", i == lock ? " (start)" : "");
    }
    say("race pit menu: %s", m);
}
/* Must answer the same way for the whole race: the menu stores a position in this list. */
static void *__attribute__((thiscall)) my_list(void *menu, int n)
{
    volatile int32_t *lock = (volatile int32_t *)((uint8_t *)menu + MENU_LOCK);
    int32_t was = *lock; void *r;
    if (was < 0 || SESSION_TYPE != 7 || !PLAYER_VEH || *(uint32_t *)menu != PLAYER_VEH || online())
        return ((ListFn)g_hook.trampoline)(menu, n);
    report(*(uint32_t *)((uint8_t *)menu + MENU_BRAND), was);
    *lock = -1;
    r = ((ListFn)g_hook.trampoline)(menu, n);
    *lock = was;
    return r;
}

static void sibling(char *out, const char *name)
{
    char *s; GetModuleFileNameA(g_module, out, MAX_PATH);
    if ((s = strrchr(out, '\\'))) lstrcpynA(s + 1, name, (int)(MAX_PATH - (s + 1 - out)));
}
static int start(void)
{
    sibling(g_log, MOD_ID "_log.txt"); sibling(g_ini, MOD_ID ".ini");
    DeleteFileA(g_log);
    if (!GetPrivateProfileIntA("TireChoice", "Enabled", 1, g_ini)) { say("disabled in " MOD_ID ".ini"); return 0; }
    if (memcmp((void *)LIST_FN, g_sig, sizeof g_sig)) { say("refused: unexpected game program, or another mod changed the tire list"); return 0; }
    if (f1c_detour_install_internal(&g_hook, (void *)LIST_FN, my_list, g_sig, STOLEN, 1) != F1C_DETOUR_OK) {
        say("refused: tire list hook failed"); return 0;
    }
    say("Tire Choice " MOD_VERSION " ready");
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
