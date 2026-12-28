# Punctures in the Mechanical Failures plugin: feasibility

Date: 2026-12-27. Method: decompiled corpus, plugin source, and a disassembly
check of the installed `F1.exe`. Nothing was run in the game for the report itself.
Update, same day: built and driven, see `mods/puncture_test`. Trigger, repair, slow leak,
messages and punctures from hits work in the game for the player's car.
Tiers: FACT (static) = read in the code; DERIVED = follows from it, untested.

**Verdict: feasible.** For the player's car the game already has a flat-tyre
state; the plugin only has to trigger it. AI cars have no such state and need a
mod-made one.

## Player car: the native flat tyre

`0x438130` runs for each wheel every physics step, player only.
Wheel record `W(w) = 0x7C7428 + 652 + 1124*w`, order FL, FR, RL, RR.
When tread (`W+916`, double, 1.0 = new) crosses 0.75 downwards, once:

| Field | Change | Meaning |
|---|---|---|
| `W+900` | x 0.18 | base vertical stiffness of the tyre |
| `W+564` | x 4 | vertical damping of the tyre |
| `W+632`, `W+648` (and copies `+1100`, `+1108`) | x 0.7 | lateral / longitudinal grip |
| `W+876` | pressure set to 25 % of the garage value, capped at 10 | pressure |

- FACT (static): final grip is also multiplied by tread and by a term for
  pressure and temperature outside their window (`W+924`). So the wheel keeps
  at most 0.7 x 0.75 = about 53 % of its grip, less with the pressure term.
- CORRECTION: the comment in `web_telemetry.c` ("Grip *0.18") is wrong.
  `W+900` is stiffness: `W+556 = pressure x W+908 + W+900` (`0x438100`), and
  `W+556 x deflection` is the tyre's vertical force (`0x436870`).
- FACT (static): `0x43DA10` (fit compound) rewrites every field in the table
  and sets tread to 1.0. A tyre change therefore repairs the puncture. In the
  pits it only runs if a tyre change was selected (`0x4A6340`).
- FACT (static): the installed `F1.exe` has the same writes at `0x438527`-`0x438604`.

**Trigger:** set `W+916` to just above 0.75; the next loaded step with wear
trips the native code. This needs a tyre wear multiplier above 0 (the owner's
profile has 1). With wear off, the plugin must do the table's writes itself.

**Where:** the plugin already hooks `0x43EF20` (EngineStressSimulation), which
`0x441650` calls right before the four wheel updates, on the game thread. No
new hook is needed for the player.

**Slow puncture:** lower `W+876` step by step. Hot pressure, stiffness and the
grip window follow from it every step (FACT static), and only a tyre change
resets it. End with the native flat.
CORRECTION after the first drive: pressure alone is not enough. From 130 to 15
the grip factor only fell from 0.98 to 0.82; the native flat then took the rest
in one step. All fields in the table and tread must fade together (0.2.0).

**First drive (2026-12-27, FACT, live):** the trigger works on track, the flat
takes grip factor `W+924` from 0.98 to 0.58 (and base grip x 0.7), and all
logged fields were exactly as before after the tyre was renewed, for both punctures.

## AI cars: no flat state

- FACT (static): AI wear (`0x4ED960`, once per game second) stops at 0.75 and
  has no failure step. AI cars have no tyre pressure (DERIVED, SDK notes).
- FACT (static): AI grip per wheel = dry/wet base grip (`veh+0x362C`/`+0x3630`,
  + 0xF8 per wheel) x tread x car factors. The table of what the car can do is
  rebuilt from it about every 5.5 s.
- DERIVED: lowering the two base values on one wheel slows the car in corners.
  A tyre change (`0x4F18C0`) rewrites them, so it repairs itself.
- Add a speed cap (`veh+0x4538`, already used by the plugin) and the pit call
  that was proven live in the SDK (`veh+0x4590` = current lap,
  `veh+0x413C` = 0). If the pits are too far, use the plugin's pull-off code.
- OPEN: the grip table is for the whole car, so an AI car will probably slow
  down without pulling to one side.

## Radio, sound, visuals

- Recorded engineer lines exist for all four corners (event ids 78, 79, 102,
  103) and "other driver has a puncture" (210). The game never plays them.
- The plugin already borrows 78/79/102/103 as carriers for its own lines, so
  a puncture call must go through its radio queue, not be posted directly.
- There is no bang or flapping sound; new WAV files are needed.
- No deflated tyre model was found. The player's car should sit lower on that
  corner because stiffness drops (DERIVED). Rubber pieces or a bare rim would
  need new art and are out of scope.

## Causes to model

Random debris (rate per km, higher off track), contact (the plugin already
hooks impacts at `0x4EC1A0`), worn or blistered tyres, long lock-ups. Rates by
era would be the realistic choice: punctures were far more common before about
1970. Follow the game's Mechanical Failures option like the other faults, plus
its own on/off switch.

## Risks

- `W+876`/`W+916` as write targets are untested here. The SDK once crashed the
  game by writing suspension fields directly, so test one wheel, on track, first.
- The physics block is zeroed or stale outside a session; use the plugin's
  existing session checks.
- Race Rewind restores game memory but may not restore the plugin's own state,
  so the plugin should read the puncture back from the game, not remember it.
- CO-OP: the other player's puncture is not synchronised. Leave it off there.
- The plugin is another author's work. Lightloader would overwrite a changed
  DLL on update, and the installed build is engine-only: gearbox, suspension
  and electronics sources are not in this repo. A separate `tyre_failures`
  plugin avoids both, but must then share the hooks and the radio.

## Proposed steps

1. Proof: small test plugin, one key per wheel, player only. Record with
   Telemetry: tread, pressure, grip, load, then a tyre change.
2. Player feature: causes, slow and sudden punctures, radio, sound, settings.
3. AI feature: grip, speed cap, pit call, pull-off.
4. Tune rates by era over full races.

Go / no-go after step 1: the car stays drivable to the pits and new tyres
restore it fully.
