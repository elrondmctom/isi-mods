#include "page_track.h"
#include "f1c_hook.h"
#include <string.h>

typedef LONG (NTAPI *AllocFn)(HANDLE, void **, ULONG_PTR, SIZE_T *, ULONG, ULONG);
typedef struct { uint8_t *b; SIZE_T n; int known; } Region;
static F1CDetour g_hook;
static DWORD g_tls = TLS_OUT_OF_INDEXES;
static CRITICAL_SECTION g_lock;          /* leaf lock: no heap calls inside */
static Region g_reg[4096];
static unsigned g_nreg;

static void add_region(uint8_t *b, SIZE_T n)
{
    unsigned i;
    EnterCriticalSection(&g_lock);
    for (i = g_nreg; i-- > 0;)           /* stale entry of released memory */
        if (g_reg[i].b < b + n && b < g_reg[i].b + g_reg[i].n) g_reg[i] = g_reg[--g_nreg];
    if (g_nreg < 4096) g_reg[g_nreg++] = (Region){ b, n, 0 };
    LeaveCriticalSection(&g_lock);
}
static LONG NTAPI my_alloc(HANDLE p, void **b, ULONG_PTR z, SIZE_T *n, ULONG t, ULONG prot)
{
    AllocFn real = (AllocFn)g_hook.trampoline;
    if (p == (HANDLE)-1 && ((t & MEM_RESERVE) || !*b)) {
        DWORD err = GetLastError(); void *on = TlsGetValue(g_tls);
        SetLastError(err);
        if (on) {
            void *b0 = *b; SIZE_T n0 = *n;
            LONG r = real(p, b, z, n, t | MEM_RESERVE | MEM_WRITE_WATCH, prot);
            if (r >= 0) { add_region(*b, *n); return r; }
            *b = b0; *n = n0;
        }
    }
    return real(p, b, z, n, t, prot);
}
int tr_init(void)
{
    static const uint8_t want[5] = { 0xB8, 0x18, 0, 0, 0 };   /* mov eax, service number */
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    void *f = nt ? (void *)GetProcAddress(nt, "NtAllocateVirtualMemory") : NULL;
    if (!f || memcmp(f, want, 5) || (g_tls = TlsAlloc()) == TLS_OUT_OF_INDEXES) return 0;
    InitializeCriticalSection(&g_lock);
    if (f1c_detour_install_internal(&g_hook, f, my_alloc, want, 5, 1) == F1C_DETOUR_OK) return 1;
    TlsFree(g_tls); g_tls = TLS_OUT_OF_INDEXES;
    return 0;
}
void tr_enter(void) { if (g_tls != TLS_OUT_OF_INDEXES) TlsSetValue(g_tls, (void *)1); }
void tr_leave(void) { if (g_tls != TLS_OUT_OF_INDEXES) { DWORD e = GetLastError(); TlsSetValue(g_tls, NULL); SetLastError(e); } }

void tr_query(uint8_t *page, int fresh, unsigned *regions, unsigned *written)
{
    static void *hit[512];
    unsigned i, w = 0;
    if (fresh) memset(page, 0, TR_PAGES);
    EnterCriticalSection(&g_lock);
    for (i = g_nreg; i-- > 0;) {
        Region r = g_reg[i]; ULONG_PTR c, k, cap = r.n >> 12 < 512 ? r.n >> 12 : 512; ULONG gran; int first = 1;
        do {
            c = cap;                     /* WOW64 converts the whole buffer: keep it small */
            if (GetWriteWatch(WRITE_WATCH_FLAG_RESET, r.b, r.n, hit, &c, &gran) || gran != 4096) {
                memset(page + ((uintptr_t)r.b >> 12), 0, r.n >> 12);
                g_reg[i] = g_reg[--g_nreg];
                break;
            }
            if (first && (fresh || !r.known)) memset(page + ((uintptr_t)r.b >> 12), 1, r.n >> 12);
            first = 0; g_reg[i].known = 1;
            for (k = 0; k < c; ++k) page[(uintptr_t)hit[k] >> 12] = 2;
            w += (unsigned)c;
        } while (c == cap);
    }
    if (regions) *regions = g_nreg;
    LeaveCriticalSection(&g_lock);
    if (written) *written = w;
}
