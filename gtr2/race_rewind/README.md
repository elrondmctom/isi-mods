# GTR2 rewind 0.6.0 (experimental)

Ctrl+Shift+R in an offline race: back about 5 s per press, then paused until a key is pressed (or the game's own
pause key). ESC does not resume by itself. Same idea and engine as `f1c/mods/race_rewind` (F1 Challenge 99-02).
**Status: passes all tests outside the game. Works in GTR2: 0.6.0 ran a full race with 4 rewinds, no exceptions.
The frame with a point takes 7-13 ms (others about 3 ms). Tried so far: one smaller race (417 MB); not yet the 827 MB size.**

Loaded by GTR2's own plugin loader: copy `GTR2Rewind.dll` to `Plugins\`. Only the readable `GTR2.exe` (Steam / "Digital");
it stays off if code bytes differ. Evidence and addresses: `../FINDINGS.md`, `../docs/rewind-investigation.md`.
Optional `Plugins\rewind.ini`, section `[Rewind]`: `Enabled` 1, `SecondsBetweenPoints` 5, `PointsKept` 12 (one minute, owner's choice), `MaxUndoMB` 1000.
Log: `Plugins\rewind_log.txt`, the one before as `rewind_log_prev.txt`.

## How it works
- **Memory:** GTR2 can only use 4 GB. The first full copy and the undo records therefore live in page-file sections outside its address
  space, seen through small windows (`snap_core.c`, a fork of the F1C engine; same calls). Cost inside: about 80 MB instead of 940 MB for a
  775 MB race, plus about 130 MB reserved for block lists and up to 160 MB for the stage. It needs about 1-2 GB of free PC memory.
- **No stutter:** at a point the game only waits while the pages written since the last one are copied aside ("stage"). `sn_work` sorts them
  into the history afterwards, 0.3-1.5 ms per frame. A page is staged only while a tracked block lives on it (it may be gone otherwise).
- **Copying ahead:** 0.25 s before a point the pages written so far are listed and copied in small slices; the point itself copies only
  those written since (`sn_pre`).
- **Older memory:** GTR2 has part of its heap before plugins start, and Windows can only track memory reserved for it. On the first frame of a
  race `tr_adopt` stops all other threads and puts trackable memory with the same contents at the same addresses (`page_track.c`, a fork).
- The key always answers: if no rewind is possible, a message says why. After a failed point it tries again, up to three times.
- Everything runs on the game thread in the game's per-frame question "do you want graphics data?" (`0x51DEB0`, after Present).
- A point covers the game's static data (`0x6E0000`-`0xF40970` without the C runtime part `0x6FA830`-`0x6FBE80`) and its heap.
- **Direct3D:** GTR2's own references are treated like heap blocks. Giving one up is held back while a point needs the object;
  a rewind takes it back, and releases what was obtained later. Only calls from `GTR2.exe` count, because D3DX, the driver and
  overlays keep memory that does not go back in time. All render state is saved per point in a state block, because
  the game remembers which states it has set. Before a device reset (Alt-Tab) everything held is let go.
- Sound streams, samples and mutex handles are held back the same way; channels are emptied after a rewind, ended speech is released.
- Miles' lock is always taken before the plugin's own lock: Miles calls the game's file functions from its own thread.
- Memory allocated or freed by other threads does not go back. GTR2's two other threads are stopped during the restore.
- Kept from the present: keyboard state (`0x949F4C`) and the frame stopwatch (`*(0xF3AE78)`, `+0x30`), or time would jump.
- The replay file is flushed at each point and sought back. R is hidden from the game while Ctrl+Shift is held.
- Crashes leave an `EXCEPTION` line in the log (address, frames since the last rewind).

## Limits
- Contents of textures and vertex buffers do not go back (skid marks may stay). Other programs do not either.
- Files the game opens or closes between a point and a rewind are not tracked, except sound streams and the replay.
- Offline races only; stops at race over and during replay playback.

## Tests (`build.bat`, output in `%TEMP%\gtr2-rewind`)
- `test_rewind.exe <test dll> <blocks> <game seconds> <seed> [GTR2.exe]`: a fake game with a known checksum for every frame.
  9 runs, 185 rewinds, 179 of them compared in full: no difference; about 38,000 frames played again identically, no leaks. 1.32 million blocks: about 90 ms per rewind.
  With `GTR2.exe` it also compares the code signatures (the file is mapped, never run).
- `test_d3d.exe <test dll> <pure 0/1> <samples 0/4> <bmp>`: the real Direct3D driver; references, render state, message, reset.
- `bench_big.exe 6 16 0.4`: size and free memory of the 827 MB race; first copy 0.5 s, 1.3 ms per point (1.8 at worst), 78 ms of work in slices
  of at most 0.6 ms, check 0.15 s, rewind 0.4 s. **Measure with little address space free:** 0.4.1 looked fine with 3 GB free.
- `test_core.exe <seed>`: random model test, also with the work cut into random slices; 12 seeds, about 6,000 restores, all exact.
- `test_loader.exe <dll>`: refuses an unknown program, unloads cleanly.

## Earlier steps
0.1.0 `rewind_log.c`: logging only. 0.2.0: points without rewinding, one race, 57 points, 43-56 ms each.
0.3.0: first with rewind; full copy inside the game's memory, saving failed 25 s after green on a 775 MB race.
