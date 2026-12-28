# Recording and analysing live Telemetry

The Telemetry plugin (web_telemetry 1.2.4) serves JSON at
`http://127.0.0.1:8080` while the game runs. Read-only; it changes nothing in
the game.

## Useful endpoints
| URL | Content |
|---|---|
| `/health` | plugin status; also lists other loaded mods (e.g. `mods.mechfail`) |
| `/telemetry` | one live frame (session, weather, player physics, all cars) |
| `/trace/status`, `/trace/data?car=A&lap=N`, `/trace/export?car=A&lap=N&fmt=csv` | per-lap traces |
| `/laps`, `/pits`, `/incidents`, `/weather`, `/recordings` | others |

## Fields in `/telemetry` (verified 2026-11-25)
- Session: `ty` session type (7 = race), `ph` phase (2 grid, 4 start, 5 racing),
  `st` session time (s), `session_generation` (increases on restart),
  `trk` track layout, `trkl` lap length (m), `at` / `trkt` air / track temp.
- Player car temps: `btmp[4]` brake temps °C (FL, FR, RL, RR),
  `ttmp[4][3]` tyre temps (3 zones), `otp` oil, `wtp` water.
- Player physics `pch`: `ws[4]` wheel speeds in rad/s (negative = forward;
  × tyre radius = m/s), `gr[4]` grip, `opt[4]` tyre optimum temp,
  `disc[4]` **brake disc thickness (mm)**, `pr[4]` tyre pressure, `rh[4]` ride
  height, `fuel`, `rpm`, `drag`, `dragu`, `lift`, `bias` brake bias.
- Cars `c[]` (player = `id` 0): `s` speed m/s, `rpm`, `g` gear, `th` throttle,
  `br` brake pedal, `l` laps done, `px` / `pz` position, `glon` / `glat` g-forces,
  `ms` speed cap (99999 = none), `fl` fuel, `cn` car name.

## Tools (in `tools/`)
```powershell
python sdk\research\investigations\claudef1\tools\record_telemetry.py %TEMP%\run.jsonl --minutes 30
```
Writes one frame per line, about 5 per second. A 30-minute race session is
roughly 100–150 MB, so record into a temp folder.

```powershell
python sdk\research\investigations\claudef1\tools\analyse_run.py %TEMP%\run.jsonl
```
Prints, per race attempt: speed, rpm, gear, throttle, brake, brake temps,
disc thickness, wheel slip, tyre temps and oil/water every 3 seconds.

## What to look for
- **Brake temperature rising without brake pedal** → dragging brake or
  handbrake (rear only = handbrake).
- **Rear wheel speed × radius well above car speed** → wheelspin.
- **Flat-out speed plateau with throttle 1.0** → drag or power problem;
  compare `drag` and the engine model.

## Placeholder values
- `btmp` reads **-999** when the brake temperature is out of the sensor's range
  (seen above about 1,500 °C), not 0.
- After a session ends, `st` jumps to about **1,000,000,000** (the game's
  "no time" value). `analyse_run.py` skips those frames.
