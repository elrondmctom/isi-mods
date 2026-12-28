# Handover: Race Rewind for rFactor 1

Written 2026-12-26 for a new Claude session. Goal: Ctrl+Shift+R jumps an offline race back about 5 s per press, then
waits paused until a key is pressed. This works in game for F1 Challenge 99-02 (`mods/race_rewind`) and GTR2
(`gtr2/race_rewind`, 0.6.0). Game folder: `C:\Program Files (x86)\Steam\steamapps\common\rFactor`.

Labels: **FACT** = read from the files. **LIKELY** = inferred. **CHECK** = not known. Nothing has been tried in rFactor yet.
This file replaces the rFactor part of [HANDOVER-rewind-other-isi-games.md](HANDOVER-rewind-other-isi-games.md);
its sections 4 (lessons) and 7 (working with the owner) still hold.

**Report done 2026-12-26: `rfactor1/docs/rewind-feasibility.md`. It corrects section 4: the "sound thread" is the multiplayer
voice chat server (off here), and it adds that the active program was built with another compiler version than the server.**

## 1. First task: a feasibility report, no plugin code
Read files only. Answer sections 3 and 6, then tell the owner: go, no-go, or what is open.
Read first: this file, `gtr2/FINDINGS.md`, `gtr2/race_rewind/README.md`. Look things up in
`gtr2/docs/rewind-investigation.md` when needed.

## 2. The program files (FACT, 2026-12-26)
All 32-bit, base `0x400000`, LAA set (4 GB), **no ASLR: addresses do not move** (in GTR2 they did).

| File | SHA-256 starts | Linked | Code readable on disk? |
|---|---|---|---|
| `rFactor.exe` (**active**, file date 2025-07-01) | `efa7c9efea593dd7` | **2007-10-05** | no, encrypted; sections `stxt774`, `stxt371`; only 18 imports visible |
| `rFactor.orig.exe` | `4f50be388a1c9b69` | **2015-02-28 21:33** | no, `.text` encrypted, section `.bind` (Steam); all 357 imports and the texts are readable |
| `rFactor.exe.Backup` | `84cb37a9e8e63aba` | 2015-02-28 21:33 | same layout as `rFactor.orig.exe`, different bytes |
| `rFactor Dedicated.exe` | `51b40f64d1318525` | **2015-02-28 21:36** | **yes**, about 590,000 instructions |

**The active program is an older build than the dedicated server.** The earlier handover missed this. The server is a map
for the 2015 program, not for the active 2007 one. Why the owner uses the 2007 one is not known: ask.

**Copy protection: do not remove, unpack or bypass it, do not write a decoded program to disk, and do not look for altered
program files.**

## 3. The question that decides everything: how to get addresses
GTR2 was possible because one of its programs is readable. rFactor has none, only the server. Ways, best first:

1. **Official plugin interface** for all it offers: session, phase, clock, per-frame call, graphics start and stop.
2. **The Steam program (`rFactor.orig.exe`)** instead of the active one. Its import slots are readable (section 4) and it was linked
   3 minutes before the readable server, so shared code should be nearly the same (LIKELY). Needs the owner's OK, a backup,
   and a normal drive first: do all mods and plugins still work, does Steam have to run? (CHECK)
3. **Finding functions in the running game:** the plugin runs inside the game, where the code is present in clear. It could search
   memory for short byte patterns taken from the *server*, to find the same functions. It must not save or publish
   what it reads. This removes no protection, but **explain it to the owner and get a clear yes before doing it.**
4. If that is not acceptable or not enough: report no-go. Do not work around it.

What needs an address in any case: pause and resume, sound driver, replay recorder, static data range, heap handle,
keyboard. The heap handle can be learned from the first `HeapAlloc` calls. Direct3D and DirectInput can be hooked through their objects.

## 4. Leads
### `rFactor.orig.exe`, import slots (FACT, readable without decoding)
HeapAlloc `0x6a20d0`, HeapReAlloc `0x6a2178`, HeapFree `0x6a2108`, HeapSize `0x6a2150`, HeapCreate `0x6a216c`, VirtualAlloc `0x6a2174`,
CreateMutexA `0x6a21e8`, CreateThread `0x6a221c`, CreateFileA `0x6a2260`, AIL_open_stream `0x6a2540`, AIL_close_stream `0x6a2544`,
AIL_release_sample_handle `0x6a254c`, Direct3DCreate9 `0x6a2490`, DirectInput8Create `0x6a2040`.
`.data` is `0x777000`, size `0x404004` (4 MB). It uses `d3dx9_30.dll` (GTR2: D3DX hooks were needed for textures).
CHECK that these slots hold the real functions once the game runs.
The active 2007 program shows one import per DLL, so its slots cannot be read from the file.

### `rFactor Dedicated.exe` (FACT; a map only, client addresses differ)
| What | Where |
|---|---|
| Heap | one `HeapCreate` (`0x5a0fdd`), C runtime `HeapAlloc` `0x5a154a`, `0x5a9a69`, `0x5a9da3`, `0x5a9dfa` (realloc), `0x5ac15d`: one private C runtime heap, as in F1C and GTR2 (LIKELY also in the client) |
| Old small-block heap | `VirtualAlloc` `0x5a1564` (1 MB pieces) and `0x5a15f1`. If the runtime uses it, small blocks never pass `HeapAlloc`. LIKELY unused on current Windows. CHECK early |
| Plugin loader | `0x4d0c6b` (`GetPluginObjectInfo`), `0x4d0c7c` (`GetPluginSystemVersion`) |
| **Sound thread** | `0x4de3f0`, started at `0x4de7f2`: loops with `Sleep`, `AIL_us_count` and a **critical section**. GTR2 had nothing like it. It must stand still outside that lock during a point and a rewind |
| Sound | end + init sample `0x4d96c2`, streams `0x4d9a3a`-`0x4da289`, release sample `0x4da58f`, `0x4dd5b2` |
| Other threads | web request `0x4ac5f0`; file transfer `0x4accc0`, `0x4ad3c0`, `0x4ad960`; dialog `0x4cc1d0`; purpose not found: `0x572440` and the one started at `0x4de2c3` |
| Pause | text "A multiplayer event can not be paused" used at `0x473882`, "PAUSED" at `0x473910` and `0x44e7bd` |
| Replay | temporary file `_vcr%u.tmp`, name built at `0x43478e` |

### Settings of this install (FACT)
- `Control - Instant Replay="(0, 19)"`: R, as in GTR2. Hide R from the game while Ctrl+Shift is held.
- `Record To Memory="0"`, **`Compress Replay="1"`**: the replay goes to a file through a packer. In GTR2 the file was plain, so winding back
  a packed one is **untested**. The packer's own state may sit in the heap (then it goes back) or not. CHECK.
- 21 opponents in quick race.
- Plugins present: `NetCommUtilPlugin`, `RaceCastPlugin`, `SteamPlugin`, `rFactorTrackIRPlugin`, `PodiumrFactorPlugin`, `RFETire`, `RFETrack`, `RFEWeather`, and
  `rFJRPlugin.dll` in the main folder. Which are active: CHECK. **Tyre, track and weather plugins keep state in their own memory, which would not
  go back.** Say so in the report; test first without them if the owner agrees.
- The folder is writable for normal users, so a log next to the DLL works.

### Loading a DLL (FACT)
`Plugins\*.dll` with exports `GetPluginName`, `GetPluginVersion`, `GetPluginObjectCount`, `GetPluginObjectInfo` (all 8 plugins there have these four).
GTR2 uses the same scheme, but **without** the object count and possibly with a different order of methods: check the order in the
server's loader or in ISI's public plugin header, do not copy GTR2's tables blindly.

## 5. What to reuse
| File | Reuse |
|---|---|
| `gtr2/race_rewind/snap_core.*`, `page_track.*` | **As is. Start with these, not with the older ones in `mods/race_rewind`** |
| `gtr2/race_rewind/gtr2_rewind.c` | Best pattern. Game-independent as they stand: Direct3D reference tracking, message drawing, device reset, keyboard hiding, held-back handles, frame logic. Every address and signature is GTR2's |
| `gtr2/race_rewind/rewind_log.c` | Pattern for the logging-only step |
| `gtr2/race_rewind/tests/` | `test_core`, `bench_big`, `test_d3d` as is; `test_rewind` (fake game) and `test_loader` need rFactor's addresses and interface |
| `tools/pe_lookup.py` | Finds imports, texts, callers and code in a readable program |

Order of calls: `tr_init` as early as possible -> `tr_adopt` once per race -> `sn_arm`, `sn_add_block` for every block, `sn_reserve` -> per point:
`tr_query` + `sn_pre` 0.25 s ahead, `sn_pre_work` each frame, then `sn_pre_done` + `tr_query` + `sn_capture`; `sn_work` and `sn_trim` each frame ->
rewind: `tr_query`, `sn_verify`, `sn_restore` -> `sn_disarm` at race end. See `capture` and `rewind_now` in `gtr2_rewind.c`.

Build with MinGW32 GCC (`C:\msys64\mingw32\bin`), see `build.bat`. Output goes to `%TEMP%`.

## 6. Checklist for the report
- [ ] Which program (section 3), and does the owner agree?
- [ ] Per-frame call on the game thread, after drawing: which plugin method, in which order in the frame?
- [ ] Session type, race phase, clock, on-track, paused, multiplayer: how much does the interface give?
- [ ] Pause and resume including sound
- [ ] Every thread that runs offline, above all the sound thread
- [ ] Heap: one or several, small-block heap, size and block count with a large mod and full grid
- [ ] Static data range; C runtime data, frame timers and keyboard state to leave out
- [ ] Sound driver object, channels, streams and their state
- [ ] Replay with packing on
- [ ] Which plugins are active and keep their own race state

## 7. Lessons from GTR2 (each cost a test race)
1. **Do not keep a second copy inside the 4 GB.** The engine keeps it outside. Heaps of 417-827 MB were normal.
2. **Benchmark with as little free address space as the game has.** A test with 3 GB free hid a freeze of 170 ms per point.
3. **Measure the whole frame with the point**, not just the saving. Below 16 ms the owner was content; 28 ms was still noticed.
4. **Log why.** Count untracked memory, copied bytes and each phase of a point from the first version. Two causes were found only through this.
5. **A plugin starts late.** 148 MB of heap already existed. `tr_adopt` solves it; do not wait for the stutter to show it.
6. **The key must always answer.** When saving had switched itself off, the owner saw only "did nothing".
7. **Count Direct3D references only for calls from the game program itself.**
8. **Lock order:** the Miles lock before your own. rFactor's sound thread adds one more lock to think about.
9. Fake-game tests before each install found real bugs several times (one crash, one leak, one race left paused). Keep them.

## 8. Steps, with an owner test after each
1. Report (sections 3 and 6).
2. If agreed: switch the program with a backup; the owner drives a normal race with the usual mods.
3. Logging-only DLL: state, clock, threads, heap size, block count, memory, active plugins, own per-frame call.
4. Rewind straight away with the 0.6.0 engine. The separate "save points only" step can be skipped: the engine is proven.
5. Then sound, speech, replay, results, a large grid.

## 9. Working with the owner
- They test in game and report in a few words ("stutters way less now"). Read the log yourself, and copy it before the next start.
- Ask before changing or adding anything in the game folder. Back up into a dated folder there, with a `RESTORE.txt`.
- For GTR2 they wanted **one minute of history** (12 points) and told Claude not to be timid once the plan was agreed.
- Never start test programs while a game runs. Only offline races.
- Commit or push only when asked. The fork is public: no personal details (the player folder in `UserData` is a real name), game
  files, decompiled code or DLLs. Use the GitHub no-reply identity of the earlier commits.
- New work goes into a top-level folder `rfactor1/`, laid out like `gtr2/`.
