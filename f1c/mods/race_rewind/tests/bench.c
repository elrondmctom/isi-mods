/* Capture cost with the block count and size measured in a real 22-car race. */
#include "../snap_core.h"
#include <stdio.h>
#include <stdlib.h>
static HANDLE h; static void rf(void *p) { HeapFree(h, 0, p); }
int main(int c, char **v)
{
    static Snap s; static uint8_t *p[500000]; uint32_t u[4] = {0}; int i, k; LARGE_INTEGER a, b, f; double sum = 0, mx = 0;
    sn_threads((unsigned)atoi(v[c - 1])); h = HeapCreate(0, 0, 0); sn_arm(&s, 24, 300u << 20, rf);
    for (i = 0; i < 500000; ++i) { uint32_t n = (uint32_t)rand() % 670 + 1; p[i] = HeapAlloc(h, HEAP_ZERO_MEMORY, n); sn_add_block(&s, p[i], n); }
    QueryPerformanceFrequency(&f); sn_capture(&s, 0, u);
    for (k = 0; k < 40; ++k) {
        for (i = 0; i < 5000; ++i) p[(rand() * 32768 + rand()) % 500000][0]++;
        Sleep(20); QueryPerformanceCounter(&a); if (!sn_capture(&s, k, u)) return 1; QueryPerformanceCounter(&b);
        double t = (b.QuadPart - a.QuadPart) * 1000.0 / f.QuadPart; sum += t; if (t > mx) mx = t;
    }
    printf("helpers %s: avg %.1f ms, max %.1f ms\n", v[c - 1], sum / 40, mx); return 0;
}
