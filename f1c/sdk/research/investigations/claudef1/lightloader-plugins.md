# Lightloader plugins (state on 2026-11-25)

Folder: `C:\Formula1\plugins\lightloader\` — each plugin is `<mod>.dll` plus
`<mod>.ini` plus a log. Every .ini is read once at game start: edit with the
game closed, or in Lightloader. Switch plugins on and off in Lightloader
Manager (v2.4.7; loader 2.4.4), which writes `LightloaderDisabled.ini`
(`<dll>=1` = skipped). Source of all plugins: `C:\Formula1\git\isi-mods\f1c\mods\`.

| Plugin | Version | State | Notes |
|---|---|---|---|
| ESC Pause Menu | 1.1.4 | on | ESC opens a pause menu |
| Extended Damage Commentary | 1.0.5 | on | no settings file |
| Mechanical Failures | 1.0.7 | on | AI failures, over-rev damage, minor issues, engineer radio. Frequency follows Options > Realism > Mechanical Failures ("none" = off) |
| Pit Stop Failures | 1.1.4 | on | `PitStopFailures.ini`; 5 % chance per stop (allowed 5–10 %), weighted failure types incl. rare race-ending ones |
| Fast Loading | – | on | all speed-ups on, disk caches off |
| Telemetry (web_telemetry) | 1.2.4 | on | http://127.0.0.1:8080 while the game runs; TV Director off. See telemetry-howto.md |
| Safety Car | 0.10.46 | off | U twice = deploy/recall, I = emergency reset |
| Red Flag | – | off | T = manual red flag (T again to confirm); automatic detection configured |
| AI Brain Lab | – | off | research/development mod, not a public release |
| Race Rewind (own mod) | 0.3.0 | on | Ctrl+Shift+R; `race_rewind.ini`; source `mods/race_rewind/` |
| Multiplayer Overhaul | – | not installed | |

- **ControllerHub** (built into Lightloader) is on and sees the Fanatec CSL
  Elite wheel base. Remaps go in `plugins\lightloader\ControllerHub.ini`
  under `[Controller A]` / `[Controller B]`.
- Lightloader telemetry/diagnostics are off. `reports\usage\*.json` and
  `sessions\closed\*.json` are local logs only.
- `mechanical_failures.log` logs every car's engine file (`GRADE SRC` lines)
  and the player's engine model every 5 s (`MODEL` / `TEMPS` lines). Useful to
  see which engine.ini a car really loaded.
