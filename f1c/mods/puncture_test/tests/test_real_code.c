/* Runs the plugin's hook on the game's own wheel code, outside the game.
 * Usage: test_real_code.exe PATH_TO_F1.exe
 * Real: wheel step 0x438130 and tire fitting 0x43DA10. Fake: tire data, and the
 * three lookups in fitting that need loaded tire files. */
#include "../puncture_test.c"
#include <stdlib.h>
#include <math.h>

static int g_fail;
#define CHECK(c, ...) do { int ok_ = !!(c); printf("%s  ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); puts(""); if (!ok_) ++g_fail; } while (0)

static int map_exe(const char *path)
{
    FILE *f = fopen(path, "rb"); uint8_t *b, *base; long n; IMAGE_NT_HEADERS32 *nt; IMAGE_SECTION_HEADER *s; int i;
    if (!f) return 0;
    fseek(f, 0, SEEK_END); n = ftell(f); rewind(f); b = malloc((size_t)n);
    if (fread(b, 1, (size_t)n, f) != (size_t)n) return 0;
    fclose(f);
    nt = (IMAGE_NT_HEADERS32 *)(b + ((IMAGE_DOS_HEADER *)b)->e_lfanew);
    base = (uint8_t *)0x400000;                      /* reserved by parent() */
    s = IMAGE_FIRST_SECTION(nt);
    for (i = 0; i < nt->FileHeader.NumberOfSections; ++i)
        memcpy(base + s[i].VirtualAddress, b + s[i].PointerToRawData, s[i].SizeOfRawData);
    free(b); return 1;
}
/* The heap may take 0x400000 at start, so a parent reserves it in a suspended child. */
static int parent(char *exe, char *game)
{
    STARTUPINFOA si = { .cb = sizeof si }; PROCESS_INFORMATION pi; char cmd[1000]; DWORD r = 3;
    snprintf(cmd, sizeof cmd, "\"%s\" \"%s\" child", exe, game);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, CREATE_SUSPENDED, NULL, NULL, &si, &pi)) return 3;
    if (VirtualAllocEx(pi.hProcess, (void *)0x400000, 0x600000, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) {
        ResumeThread(pi.hThread);
        if (WaitForSingleObject(pi.hProcess, 40000)) TerminateProcess(pi.hProcess, 4);
        GetExitCodeProcess(pi.hProcess, &r);
    } else {
        MEMORY_BASIC_INFORMATION m; uint32_t a;
        printf("cannot reserve 0x400000 (error %lu):\n", GetLastError());
        for (a = 0x10000; a < 0xC00000 && VirtualQueryEx(pi.hProcess, (void *)(uintptr_t)a, &m, sizeof m); a = (uint32_t)(uintptr_t)m.BaseAddress + m.RegionSize)
            if (m.State != MEM_FREE) printf("  %08lX size %08lX type %lX state %lX\n", (unsigned long)(uintptr_t)m.BaseAddress, (unsigned long)m.RegionSize, m.Type, m.State);
 TerminateProcess(pi.hProcess, 3); }
    return (int)r;
}
static double g_compound[90];                       /* front at +24, rear at +352 bytes */
static double g_upright[40];
static void put(uint32_t a, const uint8_t *c, size_t n) { memcpy((void *)(uintptr_t)a, c, n); }
static void stubs(void)
{
    uint8_t look[8] = { 0xB8, 0, 0, 0, 0, 0xC2, 4, 0 }, one[5] = { 0xD9, 0xE8, 0xC2, 16, 0 };
    void *p = g_compound; memcpy(look + 1, &p, 4);
    put(0x4D7570, look, 8); put(0x4D75D0, look, 8);  /* return pointer, 1 argument */
    put(0x4D6830, one, 5);                           /* return 1.0, 2 doubles */
}
static void compound(void)
{
    int a;
    for (a = 0; a < 2; ++a) {
        double *c = (double *)((char *)g_compound + (a ? 352 : 24));
        c[0] = 1.8827; c[1] = 2.0686; c[2] = 1.4; c[3] = 1.5; c[4] = 0.33; c[5] = 0.012; c[6] = 0.3;
        c[7] = 65000; c[8] = 900; c[9] = 550; c[10] = 0; c[11] = 2000; c[12] = 0.8; c[13] = 0.1; c[14] = 0.12; c[15] = 4000;
        c[16] = 0.1; c[17] = 0.12; c[18] = 4000; c[19] = 0.05; c[20] = 1; c[21] = 0.9; c[22] = 0.3; c[23] = 1e-6; c[24] = 1e-3;
        c[25] = 1e-3; c[26] = 1e-3; c[27] = 1e-4; c[28] = 2e-3; c[35] = 100; c[36] = 90; c[37] = 0.02;
    }
}
static void fit(int i) { ((void (__attribute__((thiscall)) *)(void *, unsigned))0x43DA10)((void *)0x7C7428, (unsigned)i); }
static void step(int i, int n) { while (n--) { SESSION_CLOCK += 0.000625; ((StepFn)0x438130)(wheel(i), 0.0025); } }
static void setup(int i)
{
    char *w = wheel(i); void *u = g_upright;
    W_D(w, W_GARAGE_P) = i < 2 ? 135 : 130; W_D(w, W_LOAD) = 3500; W_D(w, W_DEFLECTION) = 0.012;
    W_D(w, 616) = 1; W_D(w, 188) = -200; memcpy(w + 348, &u, 4); *(int *)(w + 120) = i;
    fit(i);
}
static uint32_t fields_hash(int i)
{
    double v[PT_NF]; uint32_t h = 2166136261u; size_t k; pt_read(wheel(i), v);
    for (k = 0; k < sizeof v; ++k) h = (h ^ ((uint8_t *)v)[k]) * 16777619u;
    return h;
}
/* The message strip is only memory; the drawing itself needs the game. */
static uint8_t g_strip[8 * MFH_STRIDE + 0x40], g_veh[0x5000];
static const char *strip(int n) { return (char *)MFH_AT((uintptr_t)g_strip, n, MFH_TEXT); }
static DWORD strip_col(int n) { return *(DWORD *)MFH_AT((uintptr_t)g_strip, n, MFH_COLOUR); }
static void run_s(int i, double s) { step(i, (int)(s / 0.000625 + 0.5)); }
static void messages_test(void)
{
    static uint8_t net[0x4000]; int n;
    puts("- messages");
    I32(0x7CD204) = (int)(uintptr_t)g_strip; I32(0x7C54E8) = (int)(uintptr_t)g_veh; I32(0x7CD25C) = (int)(uintptr_t)net;
    I32(0x7D0C60) = 1; for (n = 0; n < 8; ++n) *(DWORD *)MFH_AT((uintptr_t)g_strip, n, MFH_COLOUR) = MFH_WHITE;
    strcpy((char *)strip(0), "GAME LINE"); *(float *)MFH_AT((uintptr_t)g_strip, 0, MFH_TIMER) = 3;
    memset(g_w, 0, sizeof g_w); setup(0); SESSION_CLOCK = 100; run_s(0, 1);
    CHECK(!strip(1)[0], "no message with good tires");
    pt_burst(&g_w[0], wheel(0)); run_s(0, 1);
    CHECK(!strcmp(strip(1), "PUNCTURE - FRONT LEFT") && strip_col(1) == MFH_WHITE, "sudden: \"%s\", white", strip(1));
    run_s(0, 4); CHECK(!strcmp(strip(1), PM_BOX) && strip_col(1) == MFH_YELLOW, "then \"%s\", yellow", strip(1));
    run_s(0, 4); CHECK(!strip(1)[0] && strip_col(1) == MFH_WHITE, "then gone, colour handed back");
    run_s(0, 37); CHECK(!strcmp(strip(1), PM_BOX), "reminder after 45 s");
    I32((uintptr_t)g_veh + 0x3450) = 2; run_s(0, .1); CHECK(!strip(1)[0], "gone in the pit lane");
    fit(0); run_s(0, .1); I32((uintptr_t)g_veh + 0x3450) = 0; run_s(0, 50); CHECK(!strip(1)[0], "nothing after new tires");
    g_leak_s[0] = 60; pt_leak(&g_w[0], wheel(0)); for (n = 0; n < 8000; ++n) { SESSION_CLOCK += 0.000625; my_step(wheel(0), 0.000625); }
    CHECK(!strip(1)[0], "slow: not noticed after 5 s");
    for (n = 0; n < 8000; ++n) { SESSION_CLOCK += 0.000625; my_step(wheel(0), 0.000625); }
    CHECK(!strcmp(strip(1), "TIRE PRESSURE - FRONT LEFT"), "slow, after 10 s: \"%s\"", strip(1));
    for (n = 0; n < 82000; ++n) { SESSION_CLOCK += 0.000625; my_step(wheel(0), 0.000625); }
    CHECK(!strcmp(strip(1), "PUNCTURE - FRONT LEFT"), "slow, flat: \"%s\"", strip(1));
    SESSION_CLOCK = 5; fit(0); run_s(0, .1); CHECK(!strip(1)[0], "gone after a restart");
    CHECK(!strcmp(strip(0), "GAME LINE"), "the game's own line was never touched");
}
/* Hits through the game's real contact code 0x4EBC60 -> our call -> 0x4EC1A0. */
static float g_n[3] = { 1, 0, 0 };                    /* direction of the push */
static void contact(float x, float z, float impulse)
{
    float ct[16] = { 0 };
    ct[1] = impulse; ct[5] = x; ct[6] = 0.3f; ct[7] = z; memcpy(ct + 8, g_n, sizeof g_n);
    ((char (__attribute__((thiscall)) *)(void *, float *, char))0x4EBC60)(g_veh + 12, ct, 1);
}
static void hits_test(void)
{
    uint8_t *b = g_veh + 12; int i, n, flat = 0, slow = 0, other = 0, N = 4000; double lo = 1e9, hi = 0;
    static const float at[4][3] = { {.7f,.3f,-1.6f}, {-.7f,.3f,-1.6f}, {.7f,.3f,1.4f}, {-.7f,.3f,1.4f} };
#define BF(o) (*(float *)(b + (o)))
    { static const uint8_t none[3] = { 0xC2, 8, 0 }; put(0x43E5D0, none, 3); }   /* pushing the car body needs a real car */
    puts("- hits"); CHECK(hook_hits(), "call patched"); CHECK(!hook_hits(), "a changed call is refused");
    /* the game's own wheel loop: lea eax,[esi+0x828]; lea edi,[esi+0x3590]; add eax,0x128; add edi,0xF8 */
    CHECK(*(uint32_t *)0x4ECD09 == WHEEL_SLOT(0) && *(uint32_t *)0x4ECD1B == WHEEL_POS(0) + 4 && *(uint32_t *)0x4ED006 == WHEEL_SLOT(1) - WHEEL_SLOT(0) &&
          *(uint32_t *)0x4ED00C == WHEEL_POS(1) - WHEEL_POS(0), "wheel layout is the one the game's code uses");
    *(uint32_t *)b = (uint32_t)(uintptr_t)g_veh; SESSION_CLOCK = 1000; I32(0x7D0014) = 50; GAME_STATE = 5;
    for (i = 0; i < 3; ++i) BF(4 * (3372 + 4 * i)) = 1;                         /* car not rotated */
    BF(0x3D78) = .5f; BF(0x3D7C) = .00015f; BF(0x3D80) = 1.6f;
    for (i = 0x3D84; i < 0x3E10; i += 4) BF(i) = 1e9f;                          /* nothing breaks off */
    BF(0x3D88) = 0;
    for (i = 0; i < 4; ++i) { *(uint32_t *)(b + WHEEL_SLOT(i)) = 1; b[WHEEL_SLOT(i) + 0x40] = 1; memcpy(b + WHEEL_POS(i), at[i], 12); setup(i); g_w[i].state = PT_OK; }
    g_seed = 12345; g_factor = 1; g_slow_min = 30; g_slow_max = 240; memset(g_hit, 0, sizeof g_hit);
    for (n = 0; n < N; ++n) {                                                   /* one hit = 20 contacts */
        SESSION_CLOCK += 2;
        for (i = 0; i < 20; ++i) { SESSION_CLOCK += .01; contact(-.7f, -1.6f, i == 7 ? 3000 : 500); }
        if (g_pending[1]) { ++flat; if (g_pending[1] == PH_SLOW) { double s = 30 * pow(8, g_hit[1].len); ++slow; if (s < lo) lo = s; if (s > hi) hi = s; } }
        if (g_pending[0] || g_pending[2] || g_pending[3]) ++other;
        memset(g_pending, 0, sizeof g_pending);
    }
    CHECK(fabs(g_hit[1].peak - 3000) < 1, "the whole hit reaches the wheel it lands on (%.0f)", g_hit[1].peak);
    CHECK(fabs(flat / (double)N - .25) < .025, "%d hits of 3000: %.1f %% puncture (25 expected), rolled once per hit", N, 100. * flat / N);
    CHECK(fabs(slow / (double)flat - .488) < .06, "%.0f %% of them slow, %.0f to %.0f s", 100. * slow / flat, lo, hi);
    CHECK(!other, "never another tire");
    for (n = flat = 0; n < 3000; ++n) { SESSION_CLOCK += 2; contact(-.7f, -1.6f, 290); contact(0, 0, 5000); flat += g_pending[0] + g_pending[1] + g_pending[2] + g_pending[3]; }
    CHECK(!flat, "never from rubbing or from a hit on the middle of the car");
    {   /* where the hit lands: strength at FL, FR, RL, RR for a contact of 2000 */
        static const struct { const char *what; float x, z, n[3]; int want[4]; } c[] = {
            { "wall along the right side, at the nose", -.7f, -2.6f, {1,0,0}, {0,1597,0,0} },
            { "side pod, right", -.7f, 0, {1,0,0}, {0,1118,0,1277} },
            { "straight on, left end of the wing", .7f, -2.6f, {0,0,1}, {884,0,0,0} },
            { "car floor on the road", .7f, -1.6f, {0,1,0}, {0,0,0,0} } };
        int k, ok;
        for (n = 0; n < 4; ++n) {
            SESSION_CLOCK += 2; memset(g_hit, 0, sizeof g_hit); memcpy(g_n, c[n].n, sizeof g_n); contact(c[n].x, c[n].z, 2000);
            for (k = 0, ok = 1; k < 4; ++k) if (fabs(g_hit[k].peak - c[n].want[k]) > 2) ok = 0;
            CHECK(ok, "%s: %.0f %.0f %.0f %.0f", c[n].what, g_hit[0].peak, g_hit[1].peak, g_hit[2].peak, g_hit[3].peak);
        }
        g_n[0] = 1; g_n[1] = g_n[2] = 0; memset(g_pending, 0, sizeof g_pending);
    }
    {
        PtCar c; read_car(b, &c);
        CHECK(fabs(c.base - 3) < 1e-6 && fabs(c.track[0] - 1.4) < 1e-6 && fabs(c.track[1] - 1.4) < 1e-6 && fabs(c.radius[0] - .33) < 1e-9 && fabs(c.radius[3] - .33) < 1e-9,
              "dimensions read from the game: wheelbase %.2f, track %.2f, tire %.3f", c.base, c.track[0], c.radius[0]);
        memset(&c, 0, sizeof c); BF(WHEEL_POS(0)) = NAN; BF(WHEEL_POS(2) + 8) = 1e9f; read_car(b, &c);
        CHECK(c.base == 3 && c.track[0] == 1.65, "impossible values are replaced"); memcpy(b + WHEEL_POS(0), at[0], 12); memcpy(b + WHEEL_POS(2), at[2], 12);
    }
    {   /* typical shapes; corner = widest and longest point, as the game builds its collision points */
        static const struct { const char *name; double base, track, radius, nose, side; } k[] = {
            { "1950", 2.5, 1.25, .341, .36, .09 }, { "1997", 2.99, 1.70, .325, .85, .12 }, { "2022", 3.6, 1.65, .36, 1.25, .16 } };
        for (n = 0; n < 3; ++n) {
            double x = k[n].track / 2, at1[3] = { x + k[n].side, 0, -k[n].nose }, mid[3] = { x + k[n].side, 0, k[n].base / 2 }, sd[3] = { -1, 0, 0 }, fr[3] = { 0, 0, 1 };
            double s = ph_share(at1, sd, x, 0, k[n].base, k[n].track, k[n].radius), f = ph_share(at1, fr, x, 0, k[n].base, k[n].track, k[n].radius);
            double m = ph_share(mid, sd, x, 0, k[n].base, k[n].track, k[n].radius), r = ph_share(at1, sd, x, k[n].base, k[n].base, k[n].track, k[n].radius);
            CHECK(s > .6 && f > .2 && m > .4 && m < .7 && r == 0, "%s: front corner from the side %.0f %%, head on %.0f %%, middle of the side %.0f %%", k[n].name, 100 * s, 100 * f, 100 * m);
        }
    }
    for (i = 0; i < 4; ++i) {                                                   /* each tire in turn */
        int k, ok = 1;
        SESSION_CLOCK += 2; memset(g_hit, 0, sizeof g_hit); contact(at[i][0], at[i][2], 2000);
        for (k = 0; k < 4; ++k) if (fabs(g_hit[k].peak - (k == i ? 2000 : 0)) > 2) ok = 0;
        CHECK(ok, "hit on the %s: %.0f %.0f %.0f %.0f", g_name[i], g_hit[0].peak, g_hit[1].peak, g_hit[2].peak, g_hit[3].peak);
    }
    memset(g_pending, 0, sizeof g_pending);
    g_factor = 100;
    I32(0x7D0014) = 0; SESSION_CLOCK += 2; contact(-.7f, -1.6f, 5000); CHECK(!g_pending[1], "none with damage off"); I32(0x7D0014) = 50;
    *(uint32_t *)b = 0; SESSION_CLOCK += 2; contact(-.7f, -1.6f, 5000); CHECK(!g_pending[1], "none for another car"); *(uint32_t *)b = (uint32_t)(uintptr_t)g_veh;
    b[WHEEL_SLOT(1) + 0x40] = 0; SESSION_CLOCK += 2; contact(-.7f, -1.6f, 5000); CHECK(!g_pending[1], "none when the wheel is off"); b[WHEEL_SLOT(1) + 0x40] = 1;
    I32(0x8AB6E4) = 2; SESSION_CLOCK += 2; contact(-.7f, -1.6f, 5000); CHECK(!g_pending[1], "none in a replay"); I32(0x8AB6E4) = 0;
    SESSION_CLOCK += 2; contact(-.7f, -1.6f, 5000); n = g_pending[1]; CHECK(n, "then one is due"); step(0, 8); step(1, 1);
    CHECK(g_w[1].state == (n == PH_SUDDEN ? PT_FLAT : PT_LEAK) && !g_pending[1], "and the wheel step carries it out");
    run_s(0, 1);
    { FILE *f = fopen(g_log, "r"); char l[400]; int ok = 0; while (f && fgets(l, sizeof l, f)) if (strstr(l, "contact: strength 5000 at -0.70 sideways, 0.30 up, -1.60 along; push 1.00")) ok = 1; if (f) fclose(f); CHECK(ok, "the contact point is logged"); }
}
static LONG CALLBACK crash(EXCEPTION_POINTERS *e)
{
    CONTEXT *c = e->ContextRecord; uint32_t *p = (uint32_t *)c->Esp; int i;
    printf("CRASH %lX at %08lX, address %08lX, ecx %08lX, stack:", e->ExceptionRecord->ExceptionCode, c->Eip, (DWORD)e->ExceptionRecord->ExceptionInformation[1], c->Ecx);
    for (i = 0; i < 40; ++i) if (p[i] > 0x401000 && p[i] < 0x59E000) printf(" %08X", p[i]);
    puts(""); ExitProcess(5);
}
int main(int c, char **v)
{
    int i; double fresh[4][PT_NF], x[PT_NF], g; uint32_t h; char *w;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (c == 2) return parent(v[0], v[1]);
    if (c < 3 || !map_exe(v[1])) return 2;
    strcpy(g_log, "test_log.txt"); DeleteFileA(g_log);
    AddVectoredExceptionHandler(1, crash);
    stubs(); compound(); for (i = 0; i < 4; ++i) g_leak_s[i] = 5;
    I32(0x7D0C60) = 1; *(float *)0x8AFEF0 = 25; *(float *)0x8AFEF4 = 35; *(float *)0x8AFEE4 = 1; GAME_STATE = 5;
    CHECK(!memcmp((void *)0x43857B, g_flat_sig, 6), "game code signature");
    CHECK(f1c_detour_install_internal(&g_hook, (void *)STEP_SITE, my_step, g_step_sig, 6, 1) == F1C_DETOUR_OK, "hook installed on the real function");
    CHECK(!pt_burst(&g_w[0], wheel(0)) && !pt_leak(&g_w[0], wheel(0)), "refused while the wheel record is empty");
    for (i = 0; i < 4; ++i) { setup(i); pt_read(wheel(i), fresh[i]); step(i, 400); }
    CHECK(W_D(wheel(0), W_TREAD) < 1 && W_D(wheel(0), W_TREAD) > 0.99, "normal wear runs through the hook (tread %.6f)", W_D(wheel(0), W_TREAD));
    CHECK(W_D(wheel(0), W_GRIP) > 0.3 && W_D(wheel(0), W_GRIP) <= 1, "healthy grip %.3f", W_D(wheel(0), W_GRIP));

    puts("- sudden, front left"); w = wheel(0); g = W_D(w, W_GRIP); h = fields_hash(1);
    CHECK(pt_burst(&g_w[0], w), "accepted"); step(0, 1);
    CHECK(g_w[0].state == PT_FLAT && W_D(w, W_TREAD) == 0.75, "the game made it flat in one step");
    pt_read(w, x);
    CHECK(fabs(x[0] / fresh[0][0] - 0.18) < 1e-9 && fabs(x[1] / fresh[0][1] - 4) < 1e-9 && fabs(x[2] / fresh[0][2] - 0.7) < 1e-9 && fabs(x[3] / fresh[0][3] - 0.7) < 1e-9,
          "stiffness x%.2f damping x%.1f grip x%.2f x%.2f", x[0] / fresh[0][0], x[1] / fresh[0][1], x[2] / fresh[0][2], x[3] / fresh[0][3]);
    step(0, 2000);
    CHECK(W_D(w, W_PRESSURE) > 0 && W_D(w, W_PRESSURE) < 15, "pressure %.1f, grip factor %.3f (was %.3f)", W_D(w, W_PRESSURE), W_D(w, W_GRIP), g);
    pt_read(w, x); CHECK(fabs(x[0] / fresh[0][0] - 0.18) < 1e-9, "applied once only");
    CHECK(!pt_burst(&g_w[0], w) && !pt_leak(&g_w[0], w), "second puncture refused");
    CHECK(fields_hash(1) == h, "other wheel untouched");
    fit(0); step(0, 1); pt_read(w, x);
    CHECK(!memcmp(x, fresh[0], sizeof x) && g_w[0].state == PT_OK, "new tire restores every field exactly");

    puts("- slow, rear right (5 s)"); w = wheel(3); CHECK(pt_leak(&g_w[3], w), "accepted");
    {   /* what the car feels: total grip and vertical stiffness, no jump anywhere */
        double g0 = W_D(w, W_GRIP_LAT) * W_D(w, W_GRIP), k0 = W_D(w, 556), gp = g0, kp = k0, gj = 0, kj = 0, gn, kn; int n;
        for (n = 1; n <= 2100; ++n) {
            step(3, 1); gn = W_D(w, W_GRIP_LAT) * W_D(w, W_GRIP); kn = W_D(w, 556);
            if (fabs(gn - gp) > gj) gj = fabs(gn - gp);
            if (fabs(kn - kp) > kj) kj = fabs(kn - kp);
            gp = gn; kp = kn;
            if (n % 500 == 0) printf("      %3d %%: grip %.0f %%, stiffness %.0f %%, pressure %.1f, tread %.3f\n", n / 20, 100 * gn / g0, 100 * kn / k0, W_D(w, W_PRESSURE), W_D(w, W_TREAD));
            if (n == 1000) CHECK(g_w[3].state == PT_LEAK && gn / g0 > 0.55 && gn / g0 < 0.85, "half way is in between");
        }
        CHECK(gj / g0 < 0.002 && kj / k0 < 0.002, "no jump: biggest step grip %.3f %%, stiffness %.3f %%", 100 * gj / g0, 100 * kj / k0);
    }
    pt_read(w, x);
    CHECK(g_w[3].state == PT_FLAT && W_D(w, W_TREAD) == 0.75, "flat at the end");
    {   /* same end state as the native flat on an identical tire */
        double y[PT_NF]; int k, same = 1;
        fit(3); step(3, 1); pt_burst(&g_w[3], w); step(3, 1); pt_read(w, y);
        for (k = 0; k < PT_NF; ++k) if (fabs(x[k] / y[k] - 1) > 1e-9) same = 0;
        CHECK(g_w[3].state == PT_FLAT && same, "ends on the values of the game's own flat");
    }
    fit(3); step(3, 1); pt_read(w, x); CHECK(!memcmp(x, fresh[3], sizeof x), "new tire restores it");

    puts("- new tire during a leak"); CHECK(pt_leak(&g_w[3], w), "accepted"); step(3, 800); fit(3); step(3, 4000); pt_read(w, x);
    CHECK(g_w[3].state == PT_OK && !memcmp(x, fresh[3], sizeof x), "leak stopped, fields good");
    puts("- sudden during a leak"); CHECK(pt_leak(&g_w[2], wheel(2)), "accepted"); step(2, 400); CHECK(pt_burst(&g_w[2], wheel(2)), "burst accepted"); step(2, 1);
    pt_read(wheel(2), x); CHECK(g_w[2].state == PT_FLAT && fabs(x[0] / fresh[2][0] - 0.18) < 1e-9 && fabs(x[2] / fresh[2][2] - 0.7) < 1e-9, "cut once, not twice");
    fit(2); step(2, 1); pt_read(wheel(2), x); CHECK(!memcmp(x, fresh[2], sizeof x) && !memcmp(g_w[2].before, fresh[2], sizeof x), "new tire restores it");

    puts("- worn tire reaches the limit during a leak"); W_D(wheel(2), W_TREAD) = 0.75 + 2e-9; CHECK(pt_leak(&g_w[2], wheel(2)), "accepted"); step(2, 30);
    pt_read(wheel(2), x); CHECK(g_w[2].state == PT_FLAT && fabs(x[0] / fresh[2][0] - 0.18) < 1e-9 && fabs(x[2] / fresh[2][2] - 0.7) < 1e-9, "cut once, not twice"); fit(2); step(2, 1);
    puts("- tire wear off"); I32(0x7D0C60) = 0; fit(1); pt_burst(&g_w[1], wheel(1)); step(1, 2000);
    CHECK(g_w[1].state == PT_ARMED && g_w[1].stuck_said, "reported, not flat");
    fit(1); step(1, 1); CHECK(pt_leak(&g_w[1], wheel(1)), "slow puncture accepted"); step(1, 2010); CHECK(g_w[1].state == PT_FLAT, "slow puncture works without wear");
    puts("- session cleared"); g_w[0].state = PT_FLAT; memset(wheel(0), 0, 1124); g_w[0].state = PT_LEAK; CHECK(pt_before(&g_w[0], wheel(0), 0.0025, 5) == PE_LEAK_STOPPED && W_D(wheel(0), W_PRESSURE_K) == 0, "zeroed record is not written");
    messages_test();
    hits_test();
    printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail != 0;
}
