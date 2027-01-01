# Changelog

Newest first. "Game files" means anything the game or Lightloader reads.

## 2027-01-01
- **Consolidation feasibility** (`consolidation-feasibility.md`): can F1 Challenge, rFactor 1 and GTR2 become one game? Files only read, no game file changed.

## 2026-12-28
- **Tire Choice 0.1.0** written (`mods/tire_choice`, owner's request): all dry compounds in the race pit menu, player's car only.
  Passes all tests on the real F1.exe menu code outside the game. Installed (owner's OK) as `plugins\lightloader\tire_choice.dll` + `.ini`; two new files, nothing replaced. Undo: delete them. Driven the same day: works (owner's report).

## 2026-12-27
- **Puncture feasibility report** (`puncture-feasibility.md`): feasible. Files only read, no game file changed, not tested in the game.
- **Puncture Test 0.1.0** written (`mods/puncture_test`). Passes all tests on the real F1.exe code outside the game. Installed (owner's OK) as `plugins\lightloader\puncture_test.dll` + `.ini`; two new files, nothing replaced. Undo: delete them.
  First start after the install failed for the owner (game ran 26 s, clean exit, no crash record); a later start worked with the same DLL. Cause unknown.
  First drive: sudden puncture good, slow one felt sudden at 60 s.
- **Puncture Test 0.2.0** installed (owner's OK), 0.1.0 and its drive log are in `_backup_puncture_test_0.1.0`: the slow puncture now fades in stiffness, damping, grip, tread and pressure
  together. Passes the tests on the real game code; not yet driven.
- **Puncture Test 0.3.0** installed (owner's OK), 0.2.0 is in `_backup_puncture_test_0.2.0`: on-screen lines (PUNCTURE / TIRE PRESSURE + corner, BOX FOR TIRES) through
  Mechanical Failures' own `mf_hud.h` and `mf_msg.h`. Tested outside the game only.
- **Puncture Test 0.4.0** installed (owner's OK), 0.3.0 is in `_backup_puncture_test_0.3.0`: test keys off by default (`Keys=0`), a hit on a tire now punctures it at random,
  suddenly or slowly (30-240 s). Tested on the real contact code outside the game.
  First drive (chance x10): 21 contacts, no puncture. Only 2 were credited to a tire: narrow radius of the game's wheel-breaking formula, and the wheel layout bug fixed in 0.4.2.
- **Puncture Test 0.4.1** installed (owner's OK), 0.4.0 and its drive log are in `_backup_puncture_test_0.4.0`: side hits go to the nearest tires on that side, other hits to tires within 1.6 m;
  the log shows where each contact landed. Driven (chance x10): two slow punctures from hits, messages shown, new tires restored
  everything; works together with Race Rewind (owner's report). Its log also showed that only the front left tire was tracked correctly.
- **Puncture Test 0.4.2** installed (owner's OK), 0.4.1 and its drive log are in `_backup_puncture_test_0.4.1`: correct wheel spacing in memory (slots 0x128, positions 0xF8 apart; I had assumed
  68 and 12), so all four tires count. The test now checks the spacing against the game's code. Not yet driven.
- **Puncture Test 0.5.0** installed (owner's OK), 0.4.2 is in `_backup_puncture_test_0.4.2`: the reach of a hit follows the car's own wheelbase, track and tire radius, read from
  the game (was fixed at 1.6 m and 3 m). Passes the tests outside the game, with typical 1950, 1997 and 2022 shapes.
  Driven with a 2022 car (chance x10): wheelbase 3.12 m, track 1.48/1.41 m, tire radius 0.325 m (same as the .tbc; wheelbase and track
  come from the 3D model, not compared). Hit of 1884 gave a slow puncture front left, flat after 43 s, new tire restored all values.
  A prewar car was driven too, but its log was overwritten by the next game start: nothing known about it. Rear tires not seen yet.
  The log stays limited to one game start (owner's decision, no growing logs): read it before the next start.

## 2026-12-26
- **GTR2 rewind feasibility report extended** (gtr2/docs/rewind-investigation.md): the pack's Digital
  program is the Steam one with 39 non-code bytes changed; clock, pause, race phase and session
  type located. Files only read, nothing changed in the game folder.
- **GTR2 mod pack switched to its "Digital" program** (owner's OK), the readable one. Backup and undo steps: `_backup_before_rewind_2026-12-26`.
- **GTR2 rewind logger 0.1.0** installed as `Plugins\RewindLogger.dll` (source `gtr2/race_rewind`).
  Reads only. Live runs: open practice and a full race (24 cars) both logged cleanly; results in gtr2/docs/rewind-investigation.md.
- **GTR2 rewind points 0.2.0** (owner's OK) replaces the logger: `Plugins\RewindPoints.dll`. Saves points, does not
  rewind. The logger and the race log are in `_backup_before_rewind_2026-12-26\logger_0.1.0`. First race: 57 points,
  no failure, about 50 ms each; see run 3 in gtr2/docs/rewind-investigation.md.
- **GTR2 rewind 0.3.0** (owner's OK) replaces it: `Plugins\GTR2Rewind.dll`, Ctrl+Shift+R. Passes the fake-game and real
  Direct3D tests; not yet run in GTR2. The old plugin is in `_backup_before_rewind_2026-12-26\points_0.2.0`.
- **GTR2 rewind 0.4.0** replaces 0.3.0, which ran out of memory 25 s after green (775 MB race). Copies now live outside the game's 4 GB;
  the key always shows a message. 0.4.1: one minute of history (12 points), owner's choice. 0.3.0 and its log are in the backup folder, `rewind_0.3.0`.
- **GTR2 rewind 0.5.0** replaces 0.4.1: the first rewind in the game worked, but each point froze it for 160-210 ms. Points now only copy
  the changed pages, the rest is spread over the following frames. 0.4.1 and its log are in the backup folder, `rewind_0.4.1`.
- **GTR2 rewind 0.6.0** replaces 0.5.0 (4 good rewinds in one race, frames of 28-30 ms every 5 s): memory older than the plugin is made
  trackable, touched pages are copied ahead of the point. 0.5.0 and its log are in the backup folder, `rewind_0.5.0`.
  Tested in the game: 4 rewinds, no exceptions, frame with a point 7-13 ms.
- GTR2 work moved to the top-level folder `gtr2/` (source, FINDINGS.md, investigation record).
- **rFactor 1 rewind feasibility report** (`rfactor1/docs/rewind-feasibility.md`): conditional go with the Steam program. Files only read.
- **rFactor 1 switched to the Steam program** (owner's OK): `rFactor.exe` is now a copy of `rFactor.orig.exe`. Backup with
  `RESTORE.txt` in `_backup_before_rewind_2026-12-26` (program, Config.ini, UserData). First drive: see the report, "Test drive 1".
- **rFactor 1 rewind logger 0.1.0** written (owner's OK, including the search in the running game): `rfactor1/race_rewind`. Passes all tests
  outside the game. Installed as `Plugins\RewindLogger.dll` (owner's OK). First race logged cleanly; results in
  `rfactor1/docs/rewind-feasibility.md`. 0.2.0 (finds the pause toggle another way) replaces it (owner's OK); 0.1.0 and its logs are in the backup folder, `logger_0.1.0`. A second race with 0.1.0 gave the same results.
  Race 3 with 0.2.0: pause, sound functions and both clocks found; sound driver layout differs from GTR2.
- **rFactor 1 rewind 0.3.0** written: Ctrl+Shift+R, 30 s of history (6 points, owner's choice). Passes all tests outside the game;
  installed as `Plugins\rFactorRewind.dll` (owner's OK). First race: 5 good rewinds, small stutters.
  0.3.1 (page list reset spread over frames) written, tested outside the game and installed (owner's OK); 0.3.0 and its log are in the backup folder, `rewind_0.3.0`; `gtr2/race_rewind/page_track.c` gained two functions for it, GTR2 itself behaves as before. The logger and its logs are in the backup folder, `logger_0.2.0`. Source `rfactor1/race_rewind/rf_rewind.c`.
- **rFactor 1 rewind published** (owner's request): folder renamed to `rfactor1/`, pushed to the fork as 72408ce. claudef1 files not included.
- Handover for rFactor 1 written, `tools/pe_lookup.py` added. rFactor files only read, nothing changed.

## 2026-12-24
- **GTR2 rewind feasibility report** written (gtr2/docs/rewind-investigation.md): go, if the
  mod pack's readable "Digital" program is used. Files only read, nothing changed.
- Handover written for porting Race Rewind to GTR2 and rFactor 1. Both games'
  program files were only read, nothing changed.
- **Race Rewind 0.3.0** installed and confirmed in game (1972 season, 12 rewinds,
  0 missed changes, about 12 ms per point). Asks Windows which
  memory pages changed instead of comparing everything, and makes the first copy
  on the grid. 0.2.2 kept in `mods\race_rewind\build_prev`.
- **Race Rewind 0.2.2 confirmed in game** (2024 Austria, 13 rewinds): car sounds
  and finish commentary are right. Still open: about 38 ms per point.

## 2026-12-23
- **Race Rewind 0.2.2** installed, not yet tested in game. 0.2.1 fixed the car
  sounds (owner's report), but the finish commentary was missing. 0.2.2 frees
  commentary streams stuck as "playing" after a rewind and logs stream states
  after each rewind and at race end. 0.2.1 kept in `mods\race_rewind\build_prev`.
- **Race Rewind 0.2.1** installed, not yet tested in game. Resets every sound
  channel after a rewind, because the owner heard wrong sound until a camera
  change. Also fixes an unset helper-thread count on PCs with under 12 cores.
  0.2.0 kept in `mods\race_rewind\build_prev`.
- **Race Rewind 0.2.0** installed after the owner's first test race. 0.1.0
  worked (9 rewinds, no crash) but cost about 20 ms per point and kept saving
  points after the finish. 0.2.0 compares on several cores and stops at race
  end. 0.1.0 kept as `mods\race_rewind\build_prev\race_rewind_0.1.0.dll`. 0.2.0 not yet tested in game.
- **Race Rewind 0.1.0** (owner's request: rewind with Ctrl+Shift+R, later save
  and resume mid-race). Source: `mods/race_rewind/` (uncommitted). Installed as
  two new files, `plugins\lightloader\race_rewind.dll` and `.ini`; no existing
  game file changed. Engine tested offline only; first in-game test passed the same day.
- Installed MSYS2 (`C:\msys64`) with mingw-w64-i686-gcc 16.2.0 (owner approved).
- Cloned `f1c-corpus` to `C:\Formula1\git\f1c-corpus` (owner approved) and
  linked it into `sdk/` with setup_corpus.py. The links `sdk/dev_mods`,
  `sdk/investigations` and `sdk/runtime_memory` show up as untracked in git.

## 2026-12-06
- **`C:\Formula1\1DriverFormF1C.cmd`** (the renamed DriverForm.cmd, owner's
  request): after menu option 1 and the year, it now asks
  `1 Show the changes` / `2 Hide the changes`. Hide writes the files the same
  way but prints only a one-line confirmation, not the table. Command line:
  `1DriverFormF1C.cmd randomize <year> hide`. Backup of the previous script:
  `1DriverFormF1C.cmd.bak`.
- Tested on a scratch copy of 2000 (via `DF_TESTROOT`): show, hide, invalid
  answer asks again, command line show and hide. Game files: none changed.
- Test note: piping input into the menu (`echo ... | cmd`) loops forever,
  because `set /p` gets all of the piped text at once; redirect from a file
  instead (`< input.txt`).

## 2026-12-04
- **Added `C:\Formula1\DriverForm.cmd`** (owner's request): per-round "weekend
  form" for driver AI. Option 1 backs up `Drivers Ability\<year>\X.rcd` once
  as `X.rcd.orig` (same folder) and rewrites X.rcd from the .orig with small
  random changes; options 2/3 restore one season / all seasons and remove the
  .orig files. Model and numbers: cases/2026-12-04-driver-form-randomizer.md.
- Tested only on a scratch copy of 1996 and 1964: randomize, status, restore
  all; restored files byte-identical; 1964 round subfolders untouched.
- Game files: **none changed** (the script has not been run on the install).

## 2026-11-27
- Created this `claudef1` knowledge base (docs, case write-up, tools) and
  moved it into this repository at `sdk/research/investigations/claudef1/`,
  following the repo's research layout. Not committed, not pushed.
- `analyse_run.py`: skip the ~1e9 s "no time" frames after a session; show
  -999 brake temps as "hi" (off scale).

## 2026-11-25
- **Installed Git 2.56.1** via `winget install --id Git.Git` (owner's request).
- **Cloned** https://github.com/mpsteppe/f1c-mods into `C:\Formula1\git\f1c-mods`
  (Lightloader mod sources + SDK, GPL-3.0, latest commit 1bb25de).
  Update with `git -C C:\Formula1\git\f1c-mods pull`.
- Surveyed the install, the seasons 1950/2000/2020, and the Lightloader plugins
  (see install-layout.md, file-formats.md, lightloader-plugins.md).
- **Diagnosed:** historic cars slow until the end of lap 1 → handbrake
  binding read as pulled (see cases/2026-11-25-historic-cars-handbrake.md).
  Proven with a live Telemetry recording. The owner rebinds the handbrake in
  the game per season.
- Game files: **none changed.** All diagnosis was read-only.
