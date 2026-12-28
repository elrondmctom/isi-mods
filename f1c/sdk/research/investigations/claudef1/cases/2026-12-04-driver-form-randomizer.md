# Driver form randomizer (`C:\Formula1\DriverForm.cmd`), 2026-12-04

**Goal (owner):** before each round, change driver skills slightly so good
drivers stay good and bad drivers stay bad, but P1 is not always the same
driver. Always start from the original files. Backups in the same folder,
no new folders.

## How it works
- One `.cmd` file; the batch part shows the menu, the PowerShell part (same
  file) does the work. Command line: `randomize <year>`, `restore <year|all>`,
  `status`. `DF_STRENGTH` at the top scales all variation (1.0 = normal).
- Randomize: for each top-level `X.rcd`, create `X.rcd.orig` once (never
  overwritten), then write `X.rcd` = .orig with new numbers. Only the number
  after `Key=` is replaced; comments, spacing, CRLF and ANSI encoding stay.
  Numbers use the invariant culture (German Windows would write commas).
- Restore: copy `.orig` back, check the hash, delete the `.orig`.
- Run with the game closed, then start the season with the VB launcher.

## Model (per driver, per run)
One "weekend form" draw `f ~ N(0,1)` clipped to ±2.2, shared by pace, quali
and rain, plus independent noise `g` per value:

| Key | Change | Bounds |
|---|---|---|
| RaceAbility | − (0.18 + 0.04·RA) · (0.85 f + 0.53 g) | ≥ 0 |
| RainAbility | − (0.22 + 0.05·v) · (0.6 f + 0.8 g) | ≥ 0 |
| QualifyingAbility | − (0.35 + 0.10·v) · (0.8 f + 0.6 g) | ≥ 0.5 |
| StartsDry/Wet | + 0.4 g | −4..4 |
| StartStalls | × exp(0.2 g) | |
| Passing | + 1.0 · (0.5 f + 0.87 g) | 0..100 |
| Crash | × exp(0.2 · (−0.4 f + 0.9 g)) | |

Unchanged: Recovery, CompletedLaps%, Cornering*, Script, driver info.
Why these sizes: SDK doc 41 says baseline pace = 1 − RA/100, so 0.2 RA ≈ 0.2 %
lap time, about a driver's real weekend-to-weekend swing against a teammate.
Top drivers vary less than back-markers.

## Check against 1996
5,000 simulated rounds, fastest driver by RaceAbility alone: Hill 60 %,
Villeneuve 18 %, M. Schumacher 17 %, Alesi 4 %, nobody else. Real 1996 wins:
Hill 8, Villeneuve 4, Schumacher 3, Panis 1 (of 16). Cars, strategy and
failures add more spread in the game.

## Open
- Not yet verified in a running game that a championship picks up new rcd
  values between rounds (the .bch save might store something). Check one
  driver's pace in the toolkit or a Telemetry recording.

## Update 2026-12-06: show/hide option
The script is now `C:\Formula1\1DriverFormF1C.cmd`. After option 1 and the
year it asks 1 = show the change table, 2 = hide it (files are changed either
way; hide prints only "new weekend form set (changes hidden)"). Command line:
`randomize <year> hide`. The env var `DF_SHOW` (1/0) carries the choice to the
PowerShell part.
