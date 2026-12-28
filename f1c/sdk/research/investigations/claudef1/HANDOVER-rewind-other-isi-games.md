# Handover: Race Rewind for GTR2 and rFactor 1

Written 2026-12-24 for a new Claude session. Goal: Ctrl+Shift+R jumps an
offline race back about 5 s per press, then waits paused, as in
`mods/race_rewind` for F1 Challenge 99-02 (F1C). That version works in game
(0.3.0: 12 rewinds, no missed changes).

Labels: **FACT** = read from the files or seen in game. **CHECK** = assumption.
Nothing here has been tried in GTR2 or rFactor yet.

**Update 2026-12-26:** GTR2 is done (`gtr2/README.md`). For rFactor use [HANDOVER-rewind-rfactor.md](HANDOVER-rewind-rfactor.md).

## 1. First task: a feasibility report, no plugin code

Answer section 5 for one game, then report to the owner: go, no-go or open
points. **Start with the Steam GTR2.** Its program file is readable.

## 2. The installed programs (FACT, file headers read 2026-12-24)

All are 32-bit with base `0x400000`, Direct3D 9, DirectInput 8 and Miles sound
(`mss32.dll`). LAA = may use 4 GB instead of 2 GB.

| Program | SHA-256 starts | LAA | Readable on disk | Notes |
|---|---|---|---|---|
| GTR2, Steam `GTR2.exe` | `0d355d96975d1748` | **no** | **yes** | ASLR flag set and relocations present: addresses can move |
| GTR2, second install (HQ mod pack) `GTR2.exe` | `deab4c12d1acfcd1` | yes | no, packed | different build; addresses will not match |
| rFactor `rFactor.exe` | `efa7c9efea593dd7` | yes | no, encrypted (sections `stxt774`, `stxt371`) | the one the start script runs |
| rFactor `rFactor.orig.exe` | `4f50be388a1c9b69` | yes | no, encrypted (section `.bind`) | |
| `rFactor Dedicated.exe` | `51b40f64d1318525` | yes | **yes** | server; linked 3 minutes after `rFactor.orig.exe` |

**Copy protection: do not remove, unpack or bypass it**, and do not look for
altered program files. For rFactor use the official plugin interface and the
readable dedicated server as a map of the shared code (its addresses differ).
If that is not enough, report it as a blocker.

### Steam GTR2: leads (FACT, addresses at base 0x400000)
- `HeapCreate` is called in one place (`0x651455`); `HeapAlloc` in three
  (`0x641a57`, `0x654c93`, `0x6588c8`), `HeapReAlloc` in one (`0x6419a4`),
  `HeapFree` in two (`0x63fb89`, `0x65894b`). F1C has the same pattern: one
  private C runtime heap.
- Import slots: HeapAlloc `0x66b1cc`, HeapReAlloc `0x66b1d0`, HeapFree
  `0x66b1f0`, HeapSize `0x66b194`, AIL_open_stream `0x66b6f4`,
  AIL_close_stream `0x66b694`, AIL_release_sample_handle `0x66b68c`,
  AIL_pause_stream `0x66b6c0`, AIL_end_sample `0x66b6d4`, AIL_init_sample `0x66b6d8`.
- Sound code sits at `0x40aab2`-`0x40cd43`. In F1C the matching classes are at
  `0x4057F0`-`0x4078A0`; `0x40aab2` (end + init sample) looks like F1C's `0x4059F0`.
- `CreateThread` in four places: `0x48499a`, `0x48ade4`, `0x620c65`,
  `0x628bfa`. Find out what each thread does (F1C's game loop is single-threaded).
- Without LAA, game plus shadow copy must fit in 2 GB. Measure early.
  Changing the program file needs the owner's OK and a backup.

## 3. What to reuse from `mods/race_rewind`

| File | Reuse |
|---|---|
| `snap_core.c/.h` | As is. Snapshot engine, no game addresses |
| `page_track.c/.h` | As is. Needs `f1c_hook.h` and `f1c_runtime.h` from `sdk/tools/sdk`, for the detour only |
| `tests/test_core.c`, `tests/test_walk.c` | As is. Run after every engine change |
| `race_rewind.c` | Pattern only. Every address, signature and structure offset is F1C's |
| `protected_plugin_abi.h`, `f1c_mod_meta.h`, `build.bat` | Lightloader (F1C) only; write a new loader part and build script |

Build: MinGW32 GCC (`C:\msys64\mingw32\bin`), flags as in `build.bat`.
Licence: GPL-3.0; keep it and the credits.

Order of calls: `sn_arm` -> `sn_add_block` for every block found by `HeapWalk`
-> `tr_query` + `sn_capture` per point -> `sn_trim` every frame -> on rewind
`tr_query` + `sn_verify`, then `sn_restore` -> `sn_disarm` at race end.

## 4. Lessons from F1C (each one cost a test round)

1. **Do everything at one point of the frame**, on the game thread, after
   rendering and before the clock advances. No engine code may be half done.
2. **Restore static data plus the whole private heap**, not hand-picked
   variables. Leave out frame timers and C runtime data (open files, locks);
   heap blocks the C runtime points to stay live ("pinned").
3. **Hold back freed blocks** while a point needs them, or pointers dangle.
   The same goes for closed streams and released samples.
4. **Sound does not rewind.** Miles keeps playing the old channels, so end and
   init every sample channel after a rewind; looping sounds restarted by themselves.
5. **Finished speech blocks its channel.** A clip that ended after the point
   comes back as "playing", but the end callback fires only once. Report the
   end again. Do not rely on `AIL_stream_status` alone; also remember ended clips.
6. **Replay recorder:** flush its file at each point, seek back on rewind.
   Stop saving points during replay playback.
7. **Stop at race end.** F1C's session clock jumps to 1e9 at the results and
   the phase becomes 8.
8. **Speed:** comparing all memory cost 20-38 ms per point (160-506 MB) and was
   visible as a stutter risk. Windows write watch cut it to about 12 ms.
   Install the memory hook before the game loads its data. Size the
   `GetWriteWatch` buffer to the region, or WOW64 makes it very slow.
9. **Make the first full copy on the grid** (about 0.1-0.2 s), not at the green light.
10. **Self-check every rewind** (`sn_verify`) and log it. Refuse to start if the
    code bytes at any hook differ. Log every point and rewind.
11. **Other plugins keep their own memory**, which does not go back in time.
12. **Offline only.** Refuse to run in multiplayer.

## 5. What to find in each game

- [ ] Main loop and a safe hook at the end of the frame
- [ ] All threads, what they write, and how to hold them during a point
- [ ] Heap handle, and whether large data bypasses it (`VirtualAlloc`, `Net.dll`,
      `msvcr71.dll`, Direct3D 9 managed resources)
- [ ] Static data range; frame timers and C runtime parts to leave out
- [ ] Session type, on-track state, race phase, clock, multiplayer state
- [ ] Pause and resume functions, including sound
- [ ] Sound driver object, channel table, stream objects and their state field
- [ ] Replay recorder: in memory or in a file?
- [ ] Direct3D 9 objects created or released while racing
- [ ] Memory: heap size and total use with a large mod and full grid
- [ ] How to load a DLL: rFactor's `Plugins` folder (official interface);
      GTR2: CHECK whether it offers the same, otherwise a `dinput8.dll` proxy
- [ ] What Ctrl+Shift+R and R already do in the game

## 6. Suggested steps, with an owner test after each

1. Feasibility report from the files (section 5).
2. Logging-only DLL: loads, logs clock, phase, heap size and threads. Changes nothing.
3. Save points without rewinding: measure time and memory.
4. First rewind in a short test race, then sound, speech, replay and results.
5. Page tracking and the first copy on the grid.

## 7. Working with the owner

- Ask before changing or adding anything in a game folder, and back it up first.
- They test in game and report briefly. Read the log yourself, and say what is
  proven and what is not.
- Commit or push only when asked. No game files, decompiled code or personal
  details in the repository (`AGENTS.md`).
