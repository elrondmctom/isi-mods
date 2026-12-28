/* Race Rewind snapshot engine, variant for games that fill their 4 GB.
 * Fork of f1c/mods/race_rewind/snap_core.h (same calls). The first full copy and the
 * undo records live in page-file sections, outside this process's address space,
 * and are looked at through a few small windows. Blocks born later are small and
 * change often: their copies stay in a normal heap.
 *
 * A point does not stop the game for long: sn_capture only copies the pages written
 * since the last point to one side ("stage"). sn_work, called every frame with a
 * small time budget, then sorts them into the shadow and the undo record.
 *
 * One shadow copy holds the state at the newest snapshot. Each older snapshot
 * is an undo record (the chunks that differ from the next newer one).
 * Heap blocks freed while an older snapshot still needs them are held back
 * ("dead") so their address stays valid if that snapshot is restored.
 * Single-threaded by contract except where the caller holds its own lock. */
#pragma once
#include <windows.h>
#include <stdint.h>

#define SN_CHUNK 256u
#define SN_NONE  0xFFFFFFFFu
#define SN_MAX   64u

typedef struct { uint8_t *a; uint32_t n; } SnRange;
typedef void (*SnFreeFn)(void *p);

typedef struct { uint8_t *a; uint32_t n, birth, death; uint8_t *sh; uint32_t next; } SnBlk; /* sh: odd = place in the base section / 16, * 2 + 1. next: free list. birth: first snapshot that has it */
#define SN_UCHUNK (4u << 20)
#define SN_UMAX 128u
typedef struct { HANDLE part[SN_UMAX]; uint32_t fill[SN_UMAX], nparts; double clock; uint32_t user[4]; int used; } SnSnap;

typedef struct {
    int armed;
    SnRange stat[16]; uint8_t *stat_sh[16]; unsigned nstat; /* restored statics */
    SnRange pin[8];   unsigned npin;  /* statics scanned for pinned pointers    */
    SnBlk *blk; uint32_t nblk, cap, freelist;
    uint32_t *map; uint32_t mapcap, mapused;               /* addr -> index+1   */
    SnSnap snap[SN_MAX]; uint32_t oldest, next, keep;
    uint64_t undo_bytes, undo_limit, shadow_bytes;
    SnFreeFn real_free; HANDLE heap;
    uint32_t *held; uint32_t nheld, heldcap, heldpos;      /* dead blocks, oldest death first; before heldpos: done */
    const uint8_t *page;  /* optional, per 4 KB page: 1 = not written since the last capture */
    volatile LONG missed;
    void (*after_restore)(void);                           /* optional: forget the writes the restore itself made */
    HANDLE base; uint32_t base16;                          /* the first full copy, and its size / 16 */
    uint8_t *uview;                                        /* the undo part being written */
    int failed;                                            /* out of memory     */
    /* the newest snapshot, while it is only on the stage */
    int pending, live, pre; uint32_t pre_n, pre_at, untracked, ncopy; uint32_t dg_stat, dg_blk, dg_off, dg_n, staged;  /* live: the stage did not fit, read the game's own memory */
    uint8_t *stat_st[16];
    uint32_t changed_bytes, live_blocks, dead_blocks;
} Snap;

/* Start helper threads for the compare step (once, optional). */
void sn_threads(unsigned helpers);
int  sn_arm(Snap *s, uint32_t keep, uint64_t undo_limit, SnFreeFn real_free);
int  sn_add_block(Snap *s, void *p, uint32_t n);
/* 1 = held back or freed by the engine, 0 = unknown block: caller frees it */
int  sn_free_block(Snap *s, void *p);
/* After listing the heap: room for this many more blocks, so nothing has to grow in the race. */
int  sn_reserve(Snap *s, uint32_t extra);
/* Go on sorting the stage in, for about ms milliseconds (< 0: to the end). 1 = nothing left to do. */
int  sn_work(Snap *s, double ms);
/* Shortly before a snapshot, after a page query: note the pages written so far. Copying them in
 * advance is right as long as the last query before sn_capture names all pages written after this
 * one: sn_pre_done prepares the table for that query. No effect while a snapshot is on the stage. */
int  sn_pre(Snap *s);
void sn_pre_work(Snap *s, double ms);
void sn_pre_done(Snap *s, uint8_t *page);
int  sn_capture(Snap *s, double clock, const uint32_t user[4]);
/* Compare everything against the page table: blocks changed on pages it calls
 * unwritten. Call right after refreshing the table; 0 is the only good answer. */
uint32_t sn_verify(Snap *s);
int  sn_restore(Snap *s, uint32_t seq);
/* Release up to n held blocks that no snapshot needs any more. Call every frame. */
void sn_trim(Snap *s, uint32_t n);
void sn_disarm(Snap *s);
static inline SnSnap *sn_get(Snap *s, uint32_t q) { return &s->snap[q % SN_MAX]; }
