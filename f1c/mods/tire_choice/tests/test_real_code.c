/* Runs the plugin's hook on the game's own pit menu code, outside the game.
 * Usage: test_real_code.exe PATH_TO_F1.exe
 * Real: menu setup 0x4A5330, list 0x4A5820, count 0x4A57F0, next 0x4A5750, previous
 * 0x4A57A0, compound by index 0x4D7570. Fake: tire data and the tire file lookup. */
#include "../tire_choice.c"
#include <stdlib.h>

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
typedef struct { const char *name; int wet; } Kind;
static uint8_t g_comp[8 * COMPOUND_SIZE], g_setup[8000], g_menu[600], g_net[0x4000];
static uint32_t g_brand[6];
#define M(o) (*(int32_t *)(g_menu + (o)))
#define COUNT M(0xA8)
#define POS   M(0xAC)
#define PLAYER 0x5EC6D8
#define OTHER  (0x5EC6D8 + 18624)

static void tires(const Kind *k, int n)
{
    int i;
    memset(g_comp, 0, sizeof g_comp);
    for (i = 0; i < n; ++i) { *(const char **)(g_comp + i * COMPOUND_SIZE) = k[i].name; g_comp[i * COMPOUND_SIZE + 20] = (uint8_t)k[i].wet; }
    g_brand[4] = (uint32_t)n; g_brand[5] = (uint32_t)(uintptr_t)g_comp;
}
/* a car enters a session on compound `on`, as the game does it */
static void enter(uint32_t veh, int session, int on)
{
    memset(g_menu, 0, sizeof g_menu); memset(g_setup, 0, sizeof g_setup);
    M(0) = (int32_t)veh; M(MENU_LOCK) = -1; g_menu[181] = 1;      /* 181: the tire line wraps around */
    *(int32_t *)(g_setup + 0xBC4) = on;
    SESSION_TYPE = session;
    ((void (__attribute__((thiscall)) *)(void *, void *))0x4A5330)(g_menu, g_setup);
}
static int at(int pos)                                            /* compound index on offer at a menu position, -1 = none */
{
    uint8_t *c = ((void *(__attribute__((thiscall)) *)(void *, int))LIST_FN)(g_menu, pos);
    return c ? (int)((c - g_comp) / COMPOUND_SIZE) : -1;
}
static const char *list(void)
{
    static char s[64]; int i, n = 0;
    *s = 0;
    for (i = 1; i < COUNT; ++i) n += snprintf(s + n, sizeof s - (size_t)n, "%d", at(i));
    return s;
}
static void press(uint32_t fn) { ((void (__attribute__((thiscall)) *)(void *, int))(uintptr_t)fn)(g_menu, 2); }
static void expect(const char *what, const char *want, int on)
{
    const char *l = list();
    CHECK(!strcmp(l, want) && at(POS) == on, "%s: offers %s, set to %d", what, l, at(POS));
}

int main(int argc, char **argv)
{
    static const Kind std5[] = { { "Hard Compound", 0 }, { "Soft Compound", 0 }, { "Intermediate Compound", 1 }, { "Wet Compound", 1 }, { "Monsoon Compound", 1 } };
    static const Kind p6[] = { { "Soft Compound", 0 }, { "Medium Compound", 0 }, { "Hard Compound", 0 }, { "Intermediate Compound", 1 }, { "Wet Compound", 1 }, { "Monsoon Compound", 1 } };
    static const Kind one[] = { { "Soft Compound", 0 } }, noname[] = { { NULL, 0 }, { "Soft Compound", 0 } };
    uint8_t look[8] = { 0xB8, 0, 0, 0, 0, 0xC2, 4, 0 }; void *p = g_brand; int i, lock;
    char seen[16] = "";

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) return 2;
    if (argc < 3) return parent(argv[0], argv[1]);
    if (!map_exe(argv[1])) { puts("cannot read the game program"); return 2; }
    memcpy(look + 1, &p, 4); memcpy((void *)0x4D7880, look, 8);   /* tire file lookup: always g_brand */
    I32(0x7C54E8) = PLAYER; I32(0x7CD25C) = (int32_t)(uintptr_t)g_net; I32(0x8AFED4) = 0;
    tires(p6, 6);

    puts("- the game alone");
    enter(PLAYER, 7, 1); expect("race, started on 1", "1345", 1);

    puts("- with the mod");
    CHECK(start(), "hook installed"); CHECK(!start(), "a second time is refused");
    enter(PLAYER, 7, 1); expect("race, started on 1", "012345", 1);
    CHECK(M(MENU_LOCK) == 1, "the game's lock is still stored");
    for (i = 0; i < 7; ++i) { press(0x4A5750); snprintf(seen + strlen(seen), 4, "%d ", at(POS)); }
    CHECK(!strcmp(seen, "2 3 4 5 -1 0 1 "), "next, seven times: %s(-1 = no change)", seen);
    *seen = 0;
    for (i = 0; i < 3; ++i) { press(0x4A57A0); snprintf(seen + strlen(seen), 4, "%d ", at(POS)); }
    CHECK(!strcmp(seen, "0 -1 5 "), "previous, three times: %s", seen);
    for (i = 0; i < 6; ++i) { enter(PLAYER, 7, i); if (at(POS) != i || strcmp(list(), "012345")) break; }
    CHECK(i == 6, "started on any of the 6: all offered, the starting one is set");
    tires(std5, 5); enter(PLAYER, 7, 0); expect("race, usual tire file", "01234", 0);
    tires(one, 1); enter(PLAYER, 7, 0); expect("race, only one compound", "0", 0);
    tires(noname, 2); enter(PLAYER, 7, 1); expect("race, compound without a name", "01", 1);
    tires(p6, 6);

    puts("- what must stay as it was");
    enter(OTHER, 7, 1); expect("AI car in the race", "1345", 1);
    for (i = 0, lock = 1; i < 12; ++i) { press(0x4A5750); if (at(POS) == 0 || at(POS) == 2) lock = 0; }
    CHECK(lock, "AI car never reaches another dry compound");
    enter(PLAYER, 5, 1); expect("session 5, dry", "1", 1);
    enter(PLAYER, 6, 1); expect("session 6", "1345", 1);
    enter(PLAYER, 2, 1); expect("session 2, dry", "012", 1);
    *(int32_t *)(g_net + 0x3FC4) = 3; enter(PLAYER, 7, 1); expect("online race", "1345", 1); *(int32_t *)(g_net + 0x3FC4) = 0;
    I32(0x7C54E8) = 0; enter(0, 7, 1); expect("no player car", "1345", 1); I32(0x7C54E8) = PLAYER;
    CHECK(f1c_detour_remove(&g_hook) == F1C_DETOUR_OK && !memcmp((void *)LIST_FN, g_sig, sizeof g_sig), "removed, game code as before");
    enter(PLAYER, 7, 1); expect("race without the mod", "1345", 1);
    printf(g_fail ? "%d FAILED\n" : "all passed\n", g_fail);
    return g_fail != 0;
}
