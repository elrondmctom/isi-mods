/* HeapWalk must report exactly the live blocks, with their exact sizes, also for low-fragmentation blocks. */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static struct { void *p; SIZE_T n; int hit; } b[60000];
static int cmp(const void *a, const void *c) { return *(char *const *)a < *(char *const *)c ? -1 : *(char *const *)a > *(char *const *)c; }
int main(void)
{
    HANDLE h = HeapCreate(1, 0x1000, 0); PROCESS_HEAP_ENTRY e = {0}; int i, n = 0, extra = 0, bad = 0, miss = 0; LARGE_INTEGER a, z, f;
    h = HeapCreate(0, 0x1000, 0); srand(3);
    for (i = 0; i < 60000; ++i) { b[i].n = i % 500 ? (SIZE_T)(rand() % 900 + 1) : 700000; b[i].p = HeapAlloc(h, 0, b[i].n); }
    for (i = 0; i < 60000; ++i) if (rand() % 4) b[n++] = b[i]; else HeapFree(h, 0, b[i].p);
    qsort(b, n, sizeof b[0], cmp);
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); HeapLock(h);
    while (HeapWalk(h, &e)) if (e.wFlags & PROCESS_HEAP_ENTRY_BUSY) {
        int lo = 0, hi = n - 1, m = -1;
        while (lo <= hi) { int q = (lo + hi) / 2; if (b[q].p == e.lpData) { m = q; break; } if ((char *)b[q].p < (char *)e.lpData) lo = q + 1; else hi = q - 1; }
        if (m < 0) ++extra; else { ++b[m].hit; if (b[m].n != e.cbData) ++bad; }
    }
    i = GetLastError() == ERROR_NO_MORE_ITEMS; HeapUnlock(h); QueryPerformanceCounter(&z);
    for (int k = 0; k < n; ++k) if (b[k].hit != 1) ++miss;
    printf("walk: %d blocks, missing %d, extra %d, wrong size %d, clean end %d, %.1f ms\n", n, miss, extra, bad, i, (z.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart);
    return miss || bad || !i;
}
