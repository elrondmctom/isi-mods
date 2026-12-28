/* Which pages of a heap were written since the last query (Windows write watch).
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
