# Case: old cars slow until the end of lap 1 (SOLVED)

**Date:** 2026-11-25 · **Status:** solved, root cause verified with live data ·
**Fix:** the owner rebinds the handbrake in the game, per season.

## Symptom
1965 Honda RA272 at Spa (similar in 1956): barely moves off the line and only
reaches about 230 km/h in 4th, then suddenly about 300 km/h near the end of
lap 1. The engine revs normally. Happens in Grand Prix mode with all assists
off, all mods off and only 40 L of fuel.

## Root cause
**The handbrake was applied from the start.**
- In every season's profile, `Control - Handbrake="(1, 104)"` sits right next
  to `Control - Clutch In="(1, 103)"`. These are most likely the two
  directions of one pedal axis, so a clutch pedal at rest reads as
  "handbrake pulled".
- Only historic cars have a handbrake (`HandbrakePressRange` 0.50 vs 0.00 on
  2000/2020 cars), so modern seasons were unaffected.
- The handbrake works on the rear wheels only.

## Evidence (Telemetry recording, 5 samples/s)
| Time | Rear brake temp | Front brake temp | Rear disc thickness | Speed |
|---|---|---|---|---|
| 15 s | 260 °C | 20 °C | 21.0 mm | launching |
| 35 s | 985 °C | 22 °C | 20.9 mm | |
| 100 s | 1,490 °C | 23 °C | 19.1 mm | flat out about 226–232 km/h in 4th at 9,700 rpm, no acceleration |
| 245 s | – | – | **0 mm** (worn through) | jumps to 267 km/h and more |

The brake pedal stayed at 0 throughout. No wheelspin: wheel speed × tyre
radius matched car speed within 2 %. Tyre grip 0.98–0.99. Engine normal.

## What was ruled out along the way (and why)
| Suspect | Ruled out by |
|---|---|
| Traction / stability control | Owner had already tested with all assists off |
| Lightloader mods | Owner tested with mods off |
| Fuel weight | 40 L for 4 laps; GP mode uses ×1 fuel |
| Pit limiter | Season files set the pit limit to 380/400 km/h |
| Cold engine | The engine code has no warm-up power loss (see physics-engine-facts.md) |
| Gearing / clutch | Shortest ratios used; clutch 1,230 Nm vs a 260 Nm engine |
| Cold tyres | Telemetry: no wheelspin, grip about 0.98 |

## Lessons
- Record Telemetry early. One recording found it; file reading couldn't.
- A sudden "power comes back" can be a dragging brake wearing away.
- Rear-only brake heat = handbrake.
- The owner spotted the key detail themself: only the old cars have
  handbrakes.

## Side findings (not the cause; see OPEN_ITEMS.md)
The Moskvitch same-name file collision, swapped tyre curve names, a rev limit
above the torque table.
