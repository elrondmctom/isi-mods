/* Fork of f1c/mods/race_rewind/page_track.h with tr_adopt.
 * Which pages of a heap were written since the last query (Windows write watch).
 * Memory the heap reserves between tr_enter and tr_leave is made trackable. */
#pragma once
#include <windows.h>
#include <stdint.h>
#define TR_PAGES (1u << 20)              /* 4 GB / 4 KB */
int  tr_init(void);                      /* 0 = not available, nothing changed */
void tr_enter(void);
void tr_leave(void);
/* Fill page[TR_PAGES]: 0 = untracked, 1 = not written, 2 = written.
 * fresh = 1 starts a new period; 0 adds the writes since the last query. */
void tr_query(uint8_t *page, int fresh, unsigned *regions, unsigned *written);
/* Used by the rFactor version: read without a new period; begin a new period a few regions at a time. */
void tr_query_keep(uint8_t *page, int fresh, unsigned *regions, unsigned *written);
int  tr_scan(uint8_t *page, int start, unsigned most, unsigned *written);
/* Memory made before tr_init: put trackable memory with the same contents in its place, at the same
 * addresses. The caller holds the heap's lock; every other thread stands still meanwhile.
 * Returns the bytes now tracked; *lost = 1: an address could not be had again (fatal). */
SIZE_T tr_adopt(uint8_t *const *base, unsigned n, unsigned *done, int *lost);
int tr_tracked(const void *base);
extern unsigned tr_why[8];               /* why regions were refused: type, protection, too scattered, no section, no view, release, no watch; Windows error */
