# One game for F1 Challenge, rFactor 1 and GTR2? (2027-01-01)

Files only read; nothing converted or changed. No car or track has been tried in another engine yet.

## Result
- No engine loads all three sets as they are. One front end that starts the right game keeps everything.
- A real merge needs a converter. Best first target: **rFactor 1** (nearest formats). **rFactor 2** is the only newer engine
  worth a trial after that. Assetto Corsa would need new physics for every car; an own engine would take years (see `../../OPEN_SOURCE_REWRITE_FEASIBILITY_2026-10-06.md`).

## Inventory (FACT, static)
| | F1 Challenge | rFactor 1 | GTR2 |
|---|---|---|---|
| Size on disk | 150 GB | 125 GB | 72 GB |
| Car entries | 2,104 `.veh` | 10,553 `.veh` | 10,226 `.car` (`Teams`) |
| Physics files | 3,123 `.hdv` | 903 `.hdv` | 3,265 `.hdc` |
| Track layouts | 1,517 `.scn` (247 tracks) | 346 `.scn` | 407 `.trk` |
| Models in archives | 797,319 `.mts` | 260,274 `.gmt` | 324,419 `.gmt` |

Counts include duplicates, backups and shared parts. `GTR2HQ\png` (4 GB) and `GameData\Teams_bak` (4.5 GB) look like copies.
All three programs are 32-bit and large address aware.

## Parameter names also used by the installed rFactor 1 content (FACT, static)
Names only, from a sample of the files. Same name does not prove same meaning or same unit.

| | F1 Challenge | GTR2 |
|---|---|---|
| Physics | 321 of 333 | 345 of 371 |
| Tires | 45 of 49 | 45 of 45 |
| Car entry | 22 of 25 | 33 of 184 (the rest is mostly cockpit, displays, driver position) |

## Archives (FACT, tested)
One random model per archive unpacked with zlib: 10,214 of 10,215 worked. Shapes inside the models were not decoded.
After the file header comes a table of 256-byte entries, then the data; offsets count from the end of the table.

| Game | Header | Entry |
|---|---|---|
| F1C `.mas` | 24 bytes: `CUBEMAS4.10`, count at 16 | flags, offset, size, packed size, 0, name (from 20) |
| GTR2 `.gtr` | 24 bytes: `GMOTORMAS10`, count at 16 | flags, offset, size, packed size, name (from 16) |
| rFactor `.mas` | 28 bytes: scrambled signature, count at 20 | flags, name (from 4), offset at 240, size, packed size, 0 |

GTR2 `.gmt` files carry a scrambled signature at byte 8 that rFactor's lack. Most F1C models start with `CUBE_MTS_4.10`, older ones do not.

## What a merge would lose or need again
- Lightloader mods (safety car, failures, punctures, tire choice, live HUD) are tied to `F1.exe` addresses.
- GTR2: rain and changing weather, cockpit displays, driver position settings.
- F1C: season-wise launcher data and per-track liveries need mapping to rFactor `.rfm` files.
- AI talent and track AI lines need checking and tuning per car and track.

## Proposed pilot
One F1C 2000 car and one F1C track, one GTR2 car and one GTR2 track, into a separate rFactor copy. Compare lap time, top speed,
AI laps and looks with the original. Only then decide on batch conversion. Converted mods are for private use; authors' rights remain.
