# Puncture Test

A test plugin, not a finished mod. It checks whether the game's own flat tire can
be triggered for the player's car. Background:
`sdk/research/investigations/claudef1/puncture-feasibility.md`.

A hit on a tire (wall, barrier or another car) can puncture it. One roll per hit:

| Strength at the wheel | about, for a 600 kg car | Chance | of these sudden |
|---|---|---|---|
| under 300 | rubbing | 0 % | |
| 800 | 1.3 m/s | 3 % | 30 % |
| 1600 | 2.7 m/s | 10 % | 38 % |
| 3000 | 5 m/s | 25 % | 51 % |
| 6000 | 10 m/s | 50 % | 80 % |
| 10000 and up | 17 m/s | 75 % | 80 % |

The numbers are judgement, not measured data. Kerbs and debris do not count: the game
does not report them as contacts. A slow puncture takes 30 to 240 s, random.
With the game's damage setting at 0 nothing happens. Settings are in the ini,
including `Keys=1` for the old test keys (Ctrl+Shift+1 to 4 sudden, 5 to 8 slow).

- Player's car only, offline only, not in replays. No hit = nothing is changed.
- On screen, as in Mechanical Failures: `PUNCTURE - FRONT LEFT`, then `BOX FOR TIRES` (yellow, again every 45 s).
  A slow puncture first shows `TIRE PRESSURE - FRONT LEFT`, after 15 % of the leak. Only while out on the circuit.
- Repair: a pit stop with a tire change, or a restart.
- Needs a tire wear multiplier above 0.
- `puncture_test_log.txt`: every event with the wheel's values before and after.
  "ALL AS BEFORE" after a tire change means a full repair. Another compound gives other values.
- `puncture_test_data.csv`: tread, pressure, grip, load, tire deflection and temperature, 5 times a second.
  State 0 = good, 1 = leaking, 2 = triggered, 3 = flat. Rewritten at every game start.

## How it works
Hits: the call at `0x4EC00E` to the game's contact handler `0x4EC1A0` goes through the
mod. The handler itself is left alone because Mechanical Failures hooks it. A hit
from the side goes to the nearest tires on that side and fades out at the other axle, any
other hit fades out at one track width. Wheelbase, track and tire radius are read from the
game for the car being driven, so the rule fits cars of every season. The strength is not
scaled with the car's weight: what counts is how hard the tire is hit.
The log shows where on the car each contact was.

It hooks the game's wheel step `0x438130` (no other mod here uses it). A sudden
puncture sets tread just above the game's limit; the next step then runs the
game's own flat-tire code. A slow one fades the same changes in (stiffness, damping,
grip, tread, pressure) and ends on the same values. If something
else resets the pressure (new tires, restart, rewind), the leak stops.

Exceptions to `MOD_STANDARD.md`, because it is a short-lived test: no broker, no
usage report, and log lines are written on the game thread.

## Build and test
`build.bat` writes `%TEMP%\f1c-puncture-test\puncture_test.dll`.
`tests/run.sh PATH_TO_F1.exe` runs the hook on the game's real wheel and tire
fitting code outside the game. Do not run it while the game is running.
