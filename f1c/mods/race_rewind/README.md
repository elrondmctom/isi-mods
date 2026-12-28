# Race Rewind 0.3.0 (experimental)

Ctrl+Shift+R in an offline race: back about 5 s per press, then paused until a
key (or the game's own pause button) is pressed. ESC does not resume.

## How it works
- One hook at `0x4FA7E0` (end of frame, single game thread). All capture and
  restore work happens there, so no engine code is half-way through anything.
- A point covers the engine's static data plus its private CRT heap
  (handle at `0x8D4904`, listed with HeapWalk, then tracked through the
  HeapAlloc/HeapReAlloc/HeapFree import slots).
- `snap_core.c`: one shadow copy of the newest point plus undo records for
  older ones. Freed blocks are held back while a point needs them.
- Not restored: frame timers (`0x8B75A8..0x8B7F28`), C runtime data, and heap
  blocks the C runtime points to directly (open files, locks).
- Closed audio streams/samples are held back the same way.
- The replay recorder's file is flushed at each point and sought back.
- `R` alone stays Instant Replay; it is hidden from the game (`0x44F460`)
  only while Ctrl+Shift is held.
- Refuses to start if any expected code bytes differ. Offline races only.

## Known risks
- Direct3D objects created or released between a point and a rewind are not
  tracked.
- Other plugins (Mechanical Failures, Pit Stop Failures, Telemetry) keep their
  own memory, which does not go back in time.

## Tests
- `tests/test_core.c`: randomised model test, 8 seeds, about 4,000 restores, all exact, no leaks.
- `tests/test_walk.c`: HeapWalk finds exactly the live blocks and sizes.
- `tests/bench.c`: 500,000 blocks, 0 helpers 45.8 ms, 4 helpers 13.3 ms, 6 helpers 11.1 ms.
- In game (0.1.0, 2026-12-23, VB 2000 Austria, 22 cars): 9 rewinds of 4 to 8 s,
  22-24 ms each, no crash, race finished, replay saved. 498,832 blocks,
  160 MB, about 1.3 MB changed per 5 s, about 20 ms per point.
- 0.1.0 left the sound wrong after a rewind until the camera was changed to
  external and back (owner's report). 0.2.1 empties all sound channels after a
  rewind; looping sounds should restart by themselves.
- 0.2.1 in game (2021 Austria, 6 rewinds): car sounds right again; 37-39 ms per
  rewind, about 22 ms per point (300 MB heap); stops at race end. No finish commentary.
- 0.2.2 releases commentary streams that a rewind brought back as "playing"
  although they had ended. In game (2024 Austria, 13 rewinds): finish commentary
  plays, stuck streams were released twice, no failed points. 506 MB heap:
  about 38 ms per point and 59 ms per rewind, so the cost grows with the season.
- 0.3.0 in game (1972 season, 306 MB heap, 12 rewinds): 0 missed changes, no
  failed points, median 12 ms per point (timer steps of 4 ms), 40-44 ms per rewind.
  Not yet measured on a 500 MB season. `page_track.c` detours `NtAllocateVirtualMemory` so
  memory reserved for the game heap gets `MEM_WRITE_WATCH`; `GetWriteWatch` then
  names the changed pages and only those are compared. Memory it cannot track is
  still compared in full. Each rewind compares everything and logs
  `tracking check: N missed` (must be 0; otherwise tracking is switched off).
  Simulated 2024-sized heap: 28 ms -> 7.7 ms per point plus 2.2 ms a few frames earlier.
  The first copy (about 0.2 s) is now made on the grid; points count from the green light. Log: `plugins\lightloader\race_rewind_log.txt`.
