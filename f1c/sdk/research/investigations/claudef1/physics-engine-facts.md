# Physics and engine facts (F1.exe)

From the F1C SDK (`C:\Formula1\git\isi-mods\f1c\sdk`), checked 2026-11-25.
Sources are given so they can be re-checked.

## Player engine power
Engine torque each physics tick =
**torque table × throttle × stress cut × fuel gate**.

- **Stress cut** (address 0x7C91D4, player only, max 0.6): torque × (1 − v²·stress),
  a rev-dependent misfire. Stress only builds up after an engine failure
  (engine life below −15.4).
  Source: `sdk/research/dev_mods/sdk_extended_vanilla_features/docs/ENGINE_FAILURE.md`.
- **Fuel gate** (`sub_447B10`): only cuts power below 0.9 L of fuel.
  Source: `mods/mechanical_failures/src/engine_failure.c` around line 3722.
- **So there is no cold-engine or warm-up power loss.** `OptimumOilTemp` only
  sets the overheating threshold, and overheating does reduce power. The game's
  thermostat holds oil at OptimumOilTemp − 10 K until the water warms up.
- The PLR "Mechanical failure rate" timers only affect AI cars. The player has
  its own engine life/stress model.

## How car files are found
`.veh`, `.hdv`, `.tbc`, engine.ini, GearFile and DamageFile are looked up
**by file name** across the season's Vehicles search path. The folder a file
sits in doesn't decide which car uses it. Same-name files in another folder,
even a disabled car's, can collide. To check, group the season's files by name
and compare hashes. The game reads a `damage.ini` in the car's own folder
before the shared one.

## Errors in the SDK docs
- `sdk/docs/12-globals-reference.md` calls `DAT_0059eef8` "OilTempBlendFactor"
  and offset +0x19C "oil temperature". It is actually **fuel** (this+412).
- `sdk/docs/46-player-specific-mechanical-failures.md` uses the wrong offset
  base; see the errata in ENGINE_FAILURE.md.
- Race position is at veh+0x4060, not veh+0x32D0 (that one is the slot index).

## Tyre data by era (TBC)
- OptimumTemp is about 95–120 °C in every era.
- The tyre file shared by 23 1965 cars (including Honda RA272.tbc) cools
  faster (Transfer 8.5e-3) than most others (about 6.1e-3).
- Rolling resistance: historic 1000–3000, modern 1435/1610.
- Some 1965 tyre files swap the curve names (`TractiveCurve=Braking`,
  `BrakingCurve=Traction`). The curves differ by only about 2 %.

## Handbrake
Only historic cars have one: `HandbrakePressRange` is (0.50, 0.05, 11 or 22)
on most 1950/1956/1965 cars and (0.00, …, 1) on all 2000/2020 cars.
A handbrake binding that reads "pulled" therefore only hurts the old cars.
It brakes the rear wheels only.
