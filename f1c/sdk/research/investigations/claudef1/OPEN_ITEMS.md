# Open items

Found while researching, not fixed. Back up before changing any of these, and
check with the owner first.

## 1. Handbrake binding (owner is fixing in game)
`Control - Handbrake="(1, 104)"` next to `Control - Clutch In="(1, 103)"` in
every season's PLR. The owner rebinds it in the game, per season. To verify:
rear brake temps (`btmp`) in Telemetry should stay near the fronts on a
straight. See cases/2026-11-25-historic-cars-handbrake.md.

## 2. Moskvitch / Honda same-name file collision (1965)
`SeasonData\Vehicles\1965\Moskvitch G5\` (car disabled: its VEH is renamed
`MEX21.txt`) contains files named like the Honda's but with different content:

| File | HondaRA272 folder | Moskvitch G5 folder |
|---|---|---|
| `Honda RA272.hdv` | BodyDragBase 0.105 | BodyDragBase **0.405** |
| `Honda RA272_engine.ini` | 345 hp table, EngineInertia 0.0536, LifetimeAvg 5700 | different torque table, EngineInertia 0.200, LifetimeAvg 2700 |
| `Honda RA272.tbc`, `_ratios.ini` | identical | identical |

The 2026-11-25 Telemetry run showed drag 0.118, which fits the Honda's own
HDV, so the Honda probably loads its own file. Still worth renaming the
Moskvitch copies. To confirm which engine.ini loads, see the `GRADE SRC` lines
in `plugins\lightloader\mechanical_failures.log`.
Also `65_Alfaspecial.tbc` exists in two different versions (65Alfaspecial vs LDSMK1).

## 3. Swapped tyre curve names (1965)
23 tyre files with the same content (incl. Honda RA272.tbc) use
`TractiveCurve=Braking` / `BrakingCurve=Traction`. The curves are within about
2 % of each other, so the effect is small. Cosmetic fix.

## 4. Rev limit above the torque table
The last saved Honda setup (`Save\1965\<profile>\tempGarage.svm`) has
`RevLimitSetting=27` → 9,400 + 27 × 100 = 12,100 rpm, but the engine's torque
table ends at 10,500 rpm. With Mechanical Failures' over-rev damage on, this
risks the engine. Suggest about 9,600–9,800 rpm (setting 2–4).

## 5. SDK documentation errors
See physics-engine-facts.md ("Errors in the SDK docs"). The SDK asks for
findings to be appended to `sdk/findings.jsonl` and sent upstream through a
pull request; nothing has been sent.

## 6. Not yet researched
.gen, terrain.ini, cmaps/cdb.mas, AIW files; how `F1 Challenge VB.exe` picks
the season (presumably it runs F1VB.BAT with the year).

## 7. Race Rewind and mid-race saves (in progress)
Rewind 0.1.0 worked in a real race; 0.2.2 works in game including sound and commentary.
A point costs about 22 ms (2021, 300 MB heap) to 38 ms (2024, 506 MB): a possible stutter every 5 s.
0.3.0 cut this to about 12 ms (1972, 306 MB); not yet measured on a 500 MB season. Next: save and resume across a game
restart. Raw memory cannot be reloaded in a new process, so resume must load
the same race and put back positions, laps, gaps, fuel, tyres and damage. The
owner accepts small differences in AI detail.

## 8. Race Rewind for GTR2 (works)
0.6.0 ran a full race with 4 rewinds. Still to see: a race with more than 700 MB heap, and whether the replay
plays correctly across a rewind. See `gtr2/README.md`.

## 10. Race Rewind for rFactor 1 (next goal)
Started; status in "rFactor 1 rewind (2026-12-26)" below.

## rFactor 1 rewind (2026-12-26)
Rewind 0.3.0 works in the game (5 rewinds), with small stutters. Run 4 was disturbed by 2,231 stuck bash processes of Claude (faulty test script, stopped 19:2x), so its stutters are no clean baseline. 0.3.1 is installed. Waiting for the owner: one race with the same mod and track to compare.
Still to check: replay and results after a rewind, a large mod. If 0.3.1 helps, the same change fits GTR2. Owner accepts that RFE LIKELY does not work with the Steam program. See `rfactor1/race_rewind/README.md`.

## Punctures (2026-12-27)
Works in the game: `mods/puncture_test`, player's car only. Hits puncture tires at random, suddenly or slowly, with on-screen messages.
Next (0.5.0 is installed): drive a prewar car with hits at the rear, read the log before the next game start, check the `car:` line (2022 is done) and compare the `contact:` and `hit over` lines in
`puncture_test_log.txt`, then tune the odds at `ChancePercent=100`. Kerb strikes and debris are not covered: they are not contacts.
AI cars, radio calls and sounds are not done. Open: why one game start failed on 2026-12-27; a later start with the same DLL worked.

## Tire Choice (2026-12-28)
`mods/tire_choice` 0.1.0 works in the game (owner's report). Possible extension, not requested: AI cars choosing another dry
compound. The AI always returns to its starting type on a dry track (`0x42A3D0`) and only knows the standard compound names (`0x4A4830`).

## One game for all three (2027-01-01)
Studied only, see `consolidation-feasibility.md`. On hold (owner's decision). Options: shared front end, conversion pilot into rFactor 1, or both.
