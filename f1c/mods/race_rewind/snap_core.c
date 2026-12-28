#include "snap_core.h"
#include <string.h>

/* ---- parallel compare ----------------------------------------------------
 * Read-only on game memory. The caller takes part, so a helper that never
 * gets CPU time costs nothing except the slice it already claimed. */
#define SLICE 2048u
static struct { Snap *s; volatile LONG next, left; HANDLE go, done; unsigned n; } g_par;
static int unwritten(const Snap *s, const SnBlk *b)
{
    uint32_t p = (uint32_t)(uintptr_t)b->a >> 12, e = ((uint32_t)(uintptr_t)b->a + (b->n ? b->n - 1 : 0)) >> 12;
    if (!s->page || b->next) return 0;
    for (; p <= e; ++p) if (s->page[p] != 1) return 0;
    return 1;
}
static void par_work(void)
{
    Snap *s = g_par.s;
    for (;;) {
        uint32_t i = (uint32_t)InterlockedExchangeAdd(&g_par.next, SLICE), e;
        if (i >= s->nblk) return;
        e = s->nblk - i < SLICE ? s->nblk : i + SLICE;
        for (; i < e; ++i) {
            SnBlk *b = &s->blk[i];
            s->dirty[i] = 0;
            if (!b->a || b->death != SN_NONE) continue;
            if (b->birth == SN_NONE) s->dirty[i] = 1;
            else if (unwritten(s, b)) { if (s->verify && memcmp(b->a, b->sh, b->n)) InterlockedIncrement(&s->missed); }
            else {
                s->dirty[i] = memcmp(b->a, b->sh, b->n) != 0;
                if (b->next && !s->verify) b->next = 0;      /* the capture brings the shadow up to date */
            }
        }
    }
}
static DWORD WINAPI par_thread(void *x)
{
    (void)x;
    for (;;) {
        WaitForSingleObject(g_par.go, INFINITE);
        par_work();
        if (!InterlockedDecrement(&g_par.left)) SetEvent(g_par.done);
    }
    return 0;
}
void sn_threads(unsigned helpers)
{
    if (g_par.n || !helpers) return;
    g_par.go = CreateSemaphoreA(NULL, 0, 64, NULL);
    g_par.done = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!g_par.go || !g_par.done) return;
    while (g_par.n < helpers) {
        HANDLE t = CreateThread(NULL, 65536, par_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (!t) break;
        SetThreadPriority(t, THREAD_PRIORITY_ABOVE_NORMAL);
        CloseHandle(t); ++g_par.n;
    }
}
static int find_dirty(Snap *s)
{
    if (s->dirtycap < s->nblk) {
        if (s->dirty) HeapFree(s->heap, 0, s->dirty);
        s->dirtycap = s->nblk + s->nblk / 4;
        if (!(s->dirty = HeapAlloc(s->heap, 0, s->dirtycap))) { s->dirtycap = 0; return 0; }
    }
    g_par.s = s; g_par.next = 0; g_par.left = (LONG)g_par.n;
    if (g_par.n) ReleaseSemaphore(g_par.go, (LONG)g_par.n, NULL);
    par_work();
    if (g_par.n) WaitForSingleObject(g_par.done, INFINITE);
    return 1;
}

static uint32_t hash_ptr(const void *p) { uint32_t x = (uint32_t)(uintptr_t)p >> 3; x *= 2654435761u; return x ^ (x >> 15); }

static int map_grow(Snap *s)
{
    uint32_t nc = s->mapcap ? s->mapcap * 2 : 65536, i;
    uint32_t *m = HeapAlloc(s->heap, HEAP_ZERO_MEMORY, nc * sizeof *m);
    if (!m) return 0;
    s->mapused = 0;
    for (i = 0; i < s->nblk; ++i) if (s->blk[i].a) {
        uint32_t h = hash_ptr(s->blk[i].a) & (nc - 1);
        while (m[h]) h = (h + 1) & (nc - 1);
        m[h] = i + 1; ++s->mapused;
    }
    if (s->map) HeapFree(s->heap, 0, s->map);
    s->map = m; s->mapcap = nc;
    return 1;
}
static uint32_t map_find(const Snap *s, const void *p)
{
    uint32_t h;
    if (!s->mapcap) return SN_NONE;
    for (h = hash_ptr(p) & (s->mapcap - 1); s->map[h]; h = (h + 1) & (s->mapcap - 1))
        if (s->blk[s->map[h] - 1].a == p) return h;
    return SN_NONE;
}
static void map_del(Snap *s, const void *p)
{
    uint32_t m = s->mapcap - 1, h = map_find(s, p), j;
    if (h == SN_NONE) return;
    s->map[h] = 0; --s->mapused;
    for (j = (h + 1) & m; s->map[j]; j = (j + 1) & m) {     /* backward shift */
        uint32_t want = hash_ptr(s->blk[s->map[j] - 1].a) & m;
        if (((j - want) & m) >= ((j - h) & m)) { s->map[h] = s->map[j]; s->map[j] = 0; h = j; }
    }
}
static void blk_drop(Snap *s, uint32_t i, int real)
{
    SnBlk *b = &s->blk[i];
    void *p = b->a;
    map_del(s, p);
    if (b->sh) { HeapFree(s->heap, 0, b->sh); s->shadow_bytes -= b->n; }
    memset(b, 0, sizeof *b);
    b->next = s->freelist; s->freelist = i;
    if (real) s->real_free(p);
}

int sn_arm(Snap *s, uint32_t keep, uint64_t undo_limit, SnFreeFn real_free)
{
    unsigned i;
    s->heap = HeapCreate(0, 0, 0);
    if (!s->heap) return 0;
    s->blk = NULL; s->nblk = s->cap = 0; s->freelist = SN_NONE;
    s->map = NULL; s->mapcap = s->mapused = 0;
    memset(s->snap, 0, sizeof s->snap);
    s->oldest = s->next = 1;
    s->keep = keep < 2 ? 2 : keep > SN_MAX - 1 ? SN_MAX - 1 : keep;
    s->undo_bytes = s->shadow_bytes = 0; s->undo_limit = undo_limit;
    s->real_free = real_free; s->failed = 0;
    s->dirty = NULL; s->dirtycap = 0; s->held = NULL; s->nheld = s->heldcap = s->heldpos = 0;
    for (i = 0; i < s->nstat; ++i)
        if (!(s->stat_sh[i] = HeapAlloc(s->heap, 0, s->stat[i].n))) { HeapDestroy(s->heap); s->heap = NULL; return 0; }
    s->armed = 1;
    return 1;
}

int sn_add_block(Snap *s, void *p, uint32_t n)
{
    uint32_t i, h;
    if (!p) return 1;
    if ((s->mapused + 1) * 2 > s->mapcap && !map_grow(s)) goto fail;
    if (map_find(s, p) != SN_NONE) return 1;
    if (s->freelist != SN_NONE) { i = s->freelist; s->freelist = s->blk[i].next; }
    else {
        if (s->nblk == s->cap) {
            uint32_t nc = s->cap ? s->cap * 2 : 32768;
            SnBlk *nb = s->blk ? HeapReAlloc(s->heap, 0, s->blk, nc * sizeof *nb) : HeapAlloc(s->heap, 0, nc * sizeof *nb);
            if (!nb) goto fail;
            s->blk = nb; s->cap = nc;
        }
        i = s->nblk++;
    }
    s->blk[i] = (SnBlk){ p, n, SN_NONE, SN_NONE, NULL, 0 };
    for (h = hash_ptr(p) & (s->mapcap - 1); s->map[h]; h = (h + 1) & (s->mapcap - 1)) {}
    s->map[h] = i + 1; ++s->mapused;
    return 1;
fail:
    s->failed = 1;
    return 0;
}

int sn_free_block(Snap *s, void *p)
{
    uint32_t h = map_find(s, p), i;
    if (h == SN_NONE) return 0;
    i = s->map[h] - 1;
    if (s->blk[i].death != SN_NONE) return 1;               /* double free: ignore */
    if (s->blk[i].birth == SN_NONE) blk_drop(s, i, 1);      /* in no snapshot */
    else {
        if (s->nheld == s->heldcap) {
            uint32_t nc = s->heldcap ? s->heldcap * 2 : 16384;
            uint32_t *nh = s->held ? HeapReAlloc(s->heap, 0, s->held, nc * 4) : HeapAlloc(s->heap, 0, nc * 4);
            if (!nh) { s->failed = 1; return 1; }        /* leak it; capture stops */
            s->held = nh; s->heldcap = nc;
        }
        s->held[s->nheld++] = i;
        s->blk[i].death = s->next;
    }
    return 1;
}

/* Undo record: tag (static range, or 16 + block index), offset, length, bytes.
 * A block index stays valid as long as any record can name it: the block was
 * alive in the next newer snapshot, so it cannot have been dropped yet. */
#define UNDO_HEAD 12u
static int undo_put(Snap *s, SnSnap *u, uint32_t tag, uint32_t off, const uint8_t *old, uint32_t n)
{
    uint32_t need = UNDO_HEAD + ((n + 3) & ~3u), head[3] = { tag, off, n };
    if (u->len + need > u->cap) {
        uint32_t nc = u->cap ? u->cap + u->cap / 2 : 1u << 20;
        uint8_t *nb;
        while (nc < u->len + need) nc += nc / 2;
        nb = u->buf ? HeapReAlloc(s->heap, 0, u->buf, nc) : HeapAlloc(s->heap, 0, nc);
        if (!nb) { s->failed = 1; return 0; }
        s->undo_bytes += nc - u->cap;
        u->buf = nb; u->cap = nc;
    }
    memcpy(u->buf + u->len, head, UNDO_HEAD);
    memcpy(u->buf + u->len + UNDO_HEAD, old, n);
    u->len += need;
    return 1;
}
/* Record where live differs from the shadow, then bring the shadow up to date. */
static int diff_region(Snap *s, SnSnap *u, uint32_t tag, const uint8_t *live, uint8_t *sh, uint32_t n)
{
    uint32_t big, o, e;
    for (big = 0; big < n; big += 4096) {
        uint32_t bl = n - big < 4096 ? n - big : 4096;
        if (!memcmp(live + big, sh + big, bl)) continue;
        for (o = big; o < big + bl; o += SN_CHUNK) {
            e = big + bl - o < SN_CHUNK ? big + bl - o : SN_CHUNK;
            if (!memcmp(live + o, sh + o, e)) continue;
            if (u && !undo_put(s, u, tag, o, sh + o, e)) return 0;
            memcpy(sh + o, live + o, e);
            s->changed_bytes += e;
        }
    }
    return 1;
}
static void copy_back(uint8_t *live, const uint8_t *sh, uint32_t n)
{
    uint32_t o, l;
    for (o = 0; o < n; o += SN_CHUNK) {
        l = n - o < SN_CHUNK ? n - o : SN_CHUNK;
        if (memcmp(live + o, sh + o, l)) memcpy(live + o, sh + o, l);
    }
}
static void snap_clear(Snap *s, SnSnap *q)
{
    if (q->buf) { HeapFree(s->heap, 0, q->buf); s->undo_bytes -= q->cap; }
    memset(q, 0, sizeof *q);
}
static void drop_oldest(Snap *s)
{
    snap_clear(s, sn_get(s, s->oldest++));                /* its blocks go in sn_trim */
}
void sn_trim(Snap *s, uint32_t n)
{
    if (!s->armed) return;
    while (n-- && s->heldpos < s->nheld && s->blk[s->held[s->heldpos]].death <= s->oldest) blk_drop(s, s->held[s->heldpos++], 1);
    if (s->heldpos > 32768 && s->heldpos * 2 > s->nheld) {
        s->nheld -= s->heldpos;
        memmove(s->held, s->held + s->heldpos, s->nheld * 4);
        s->heldpos = 0;
    }
}

uint32_t sn_verify(Snap *s)
{
    s->missed = 0; s->verify = 1;
    if (!find_dirty(s)) s->missed = 1;
    s->verify = 0;
    return (uint32_t)s->missed;
}

int sn_capture(Snap *s, double clock, const uint32_t user[4])
{
    uint32_t q = s->next, i;
    int first = s->oldest == s->next;
    SnSnap *prev = first ? NULL : sn_get(s, q - 1), *cur;
    if (!s->armed || s->failed) return 0;
    s->changed_bytes = 0;
    s->dead_blocks = s->nheld - s->heldpos; s->live_blocks = s->mapused - s->dead_blocks;
    if (!find_dirty(s)) { s->failed = 1; return 0; }
    for (i = 0; i < s->nstat; ++i) {
        if (first) memcpy(s->stat_sh[i], s->stat[i].a, s->stat[i].n);
        else if (!diff_region(s, prev, i, s->stat[i].a, s->stat_sh[i], s->stat[i].n)) return 0;
    }
    for (i = 0; i < s->nblk; ++i) {
        SnBlk *b = &s->blk[i];
        while (!(i & 7u) && i + 8 <= s->nblk) {              /* skip runs of unchanged blocks */
            uint64_t w; memcpy(&w, s->dirty + i, 8);
            if (w) break;
            i += 8; b += 8;
        }
        if (i >= s->nblk) break;
        if (!s->dirty[i]) continue;
        if (b->birth == SN_NONE) {
            if (!b->sh) {
                if (!(b->sh = HeapAlloc(s->heap, 0, b->n ? b->n : 1))) { s->failed = 1; return 0; }
                s->shadow_bytes += b->n;
            }
            memcpy(b->sh, b->a, b->n);
            b->birth = q;
        } else if (!diff_region(s, prev, 16u + i, b->a, b->sh, b->n)) return 0;
    }
    cur = sn_get(s, q);
    memset(cur, 0, sizeof *cur);
    cur->used = 1; cur->clock = clock; memcpy(cur->user, user, sizeof cur->user);
    s->next = q + 1;
    while (s->next - s->oldest > s->keep || (s->undo_bytes > s->undo_limit && s->next - s->oldest > 2)) drop_oldest(s);
    return 1;
}

static void mark_pins(Snap *s, uint8_t *pinned)
{
    unsigned r; uint32_t o;
    memset(pinned, 0, s->nblk);
    for (r = 0; r < s->npin; ++r)
        for (o = 0; o + 4 <= s->pin[r].n; o += 4) {
            void *p; uint32_t h;
            memcpy(&p, s->pin[r].a + o, 4);
            if (p && (h = map_find(s, p)) != SN_NONE) pinned[s->map[h] - 1] = 1;
        }
}

int sn_restore(Snap *s, uint32_t k)
{
    uint32_t q, i, o;
    uint8_t *pinned;
    if (!s->armed || s->failed || k < s->oldest || k >= s->next) return 0;
    if (!(pinned = HeapAlloc(s->heap, 0, s->nblk + 1))) return 0;
    mark_pins(s, pinned);
    /* 1. Walk the shadow back: undo record q turns state q+1 into state q. */
    for (q = s->next - 1; q-- > k;) {
        const SnSnap *u = sn_get(s, q);
        for (o = 0; o < u->len;) {
            uint32_t head[3];
            uint8_t *base;
            memcpy(head, u->buf + o, UNDO_HEAD);
            base = head[0] < 16u ? s->stat_sh[head[0]] : s->blk[head[0] - 16u].sh;
            memcpy(base + head[1], u->buf + o + UNDO_HEAD, head[2]);
            o += UNDO_HEAD + ((head[2] + 3) & ~3u);
        }
    }
    /* 2. Heap: revive, restore, or release each block. */
    for (i = 0; i < s->nblk; ++i) {
        SnBlk *b = &s->blk[i];
        if (!b->a) continue;
        if (b->birth > k) {                       /* did not exist yet */
            if (pinned[i] && b->death == SN_NONE) b->birth = SN_NONE;
            else blk_drop(s, i, 1);
            continue;
        }
        if (b->death != SN_NONE && b->death <= k) continue; /* already freed at k; an older snapshot holds it */
        b->death = SN_NONE;
        if (!pinned[i]) copy_back(b->a, b->sh, b->n);
        else b->next = 1;                         /* differs from the shadow without a write */
    }
    for (i = s->heldpos, o = 0; i < s->nheld; ++i) {  /* o: write index */
        const SnBlk *b = &s->blk[s->held[i]];
        if (b->a && b->death != SN_NONE) s->held[o++] = s->held[i];
    }
    s->nheld = o; s->heldpos = 0;
    /* 3. Statics, then forget everything newer than k. */
    for (i = 0; i < s->nstat; ++i) copy_back(s->stat[i].a, s->stat_sh[i], s->stat[i].n);
    for (q = k + 1; q < s->next; ++q) snap_clear(s, sn_get(s, q));
    {
        SnSnap *u = sn_get(s, k);
        if (u->buf) { HeapFree(s->heap, 0, u->buf); s->undo_bytes -= u->cap; }
        u->buf = NULL; u->len = u->cap = 0;
    }
    s->next = k + 1;
    HeapFree(s->heap, 0, pinned);
    return 1;
}

void sn_disarm(Snap *s)
{
    uint32_t i;
    if (!s->armed) return;
    s->armed = 0;
    for (i = 0; i < s->nblk; ++i)
        if (s->blk[i].a && s->blk[i].death != SN_NONE) s->real_free(s->blk[i].a);
    HeapDestroy(s->heap);
    s->heap = NULL; s->blk = NULL; s->map = NULL; s->dirty = NULL; s->held = NULL;
    s->dirtycap = s->nheld = s->heldcap = s->heldpos = 0;
    s->nblk = s->cap = s->mapcap = s->mapused = 0;
    s->undo_bytes = s->shadow_bytes = 0;
}
