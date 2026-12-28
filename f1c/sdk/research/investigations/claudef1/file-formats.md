# Season and car file formats

All are plain-text ISI gMotor formats (same family as rFactor). Examples come
from the 1950, 1956, 1965, 2000 and 2020 seasons.

## Season file (GDB) — `SeasonIcon\<year>\F1_<year>.gdb`
- `Game Name`, optional `Game Filter = AND: <class>`.
- `DefaultScoring{}`: session days/times/durations, `RaceLaps`, `RaceTime`,
  `RacePitKPH` / `NormalPitKPH` (historic seasons use 380/400 = no pit limiter).
- `SeasonScoringInfo{}`: points per place. 2000 = 10-6-4-3-2-1;
  2020 = 25-18-15-12-10-8-6-4-2-1 plus `FastestLapPoints=1`,
  `MinPosForFastestLapPoints=10`.
- `SceneOrder{}`: the calendar as track layouts `2000_<TRACK>_<year>`.
- Historic seasons also have `RoundNN.GDB` per race with their own
  `Game Filter` (e.g. `AND: 5001`, `AND: 6503`) for races with special entries.
- 2020 also ships `F1_2020_Original_Pre-Covid_Edition.gdb`.

## Class filters
A car appears in an event only if its VEH `Classes="..."` contains the filter
number, e.g. `Classes="FormulaOne, OpenWheel, 1950, 5001"`.

## Driver AI (RCD) — `Drivers Ability\<year>\<Initial><Surname>.rcd`
Block named `First-Last` (must match the VEH `Driver=`). Info (Abbreviation,
Nationality, DateofBirth, Starts/Poles/Wins), then stats: StartsDry/Wet,
StartStalls, QualifyingAbility, RaceAbility, RainAbility, Passing, Crash,
Recovery, CompletedLaps%, Script, CorneringAdd/CorneringMult.

## Car entry (VEH) — `SeasonData\Vehicles\<year>\<folder>\*.veh`
DefaultLivery, `HDVehicle=` (physics), `Graphics=` (.gen), GenString, Sounds,
CarNumber, Team, Driver, Description, Engine, Classes, team history fields.
Track-specific liveries: `TrackLivery="TRACK, PREFIX"`.
A VEH renamed to `.txt` disables that entry (e.g. `1965\Moskvitch G5\MEX21.txt`).

## Physics (HDV)
- `[GENERAL]`: `Mass` (excl. fuel), `TireBrand=` (tyre file name),
  `FuelRange=(base, step, count)` / `FuelSetting` (litres = base + setting × step).
- `[BODYAERO]`: `BodyDragBase`, radiator settings.
- `[CONTROLS]`: steering lock, brake bias, `HandbrakePressRange`
  (**historic cars 0.50; 2000/2020 cars 0.00 = no handbrake**),
  TractionControlLevel, ABS.
- `[ENGINE]`: `Normal=<engine.ini name>`.
- `[DRIVELINE]`: ClutchTorque, `GearFile=` (ratios file), `FinalDriveSetting`,
  `Gear1..5Setting` (index into the ratio list).
- Per wheel: suspension, `BrakeOptimumTemp`, `BrakeTorque`, `BrakeDiscRange`
  (disc thickness), brake heating/cooling.

## Engine (`<name>_engine.ini`)
`RPMTorque=(rpm, braking torque, power torque Nm)` rows, FuelConsumption,
EngineInertia, LaunchEfficiency / LaunchRPMLogic,
`RevLimitRange=(base, step, count)` + `RevLimitSetting`
(limit = base + setting × step; watch for limits beyond the torque table),
Lifetime* values, thermal values (OptimumOilTemp etc.).

## Gearbox (`<name>_ratios.ini`)
`[GEAR_RATIOS]` list of `ratio=(a, b)` and `[FINAL_DRIVE]` list; setup values
are indexes into these lists.

## Tyres (TBC)
`[SLIPCURVE]` Lateral / Traction / Braking, then `[COMPOUND]` blocks
(front then rear) with DryLatLong, WetLatLong, Heating, Transfer (cooling),
OptimumTemp, RollingResistance, `LatCurve` / `TractiveCurve` / `BrakingCurve`.

## Track GDB — `SeasonData\Circuits\0000F1VB\<CODE>\2000_<CODE>_<year>\*.gdb`
`Filter Properties` (class filter), `RaceLaps` (100 % distance),
`RoadDryGrip` / `RoadWetGrip`, history text (lap record, results).
Example: Spa 1965 = 32 laps × 14.1 km.

## Driver profile (PLR) — `Save\<year>\<profile>\<name>.PLR`
- Aids: `Throttle Control` (= traction control), `Stability Control`,
  `Antilock Brakes`, `Launch Control`, `Auto Clutch`.
- Per-mode fuel and tyre-wear multipliers and failure rates
  (CURNT/PRACT/QUICK/GPRIX/CHAMP/MULTI/RPLAY).
- Controls: `Control - <name>="(device, code)"`, e.g.
  `Control - Handbrake="(1, 104)"`, `Control - Clutch In="(1, 103)"`.

## Not yet researched
.gen, terrain.ini, cmaps/cdb.mas, AIW (track AI path) files.
