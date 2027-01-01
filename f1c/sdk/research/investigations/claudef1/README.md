# claudef1 — knowledge base for F1 Challenge 99-02 (VB edition)

Research notes, a changelog and tools from Claude sessions on one player's VB
install (`C:\Formula1`). Lives in the isi-mods repo at
`f1c/sdk/research/investigations/claudef1/`. **New chat? Read this file first**,
then whichever doc below fits the task.

| File | What it covers |
|---|---|
| [CHANGELOG.md](CHANGELOG.md) | Everything done on this PC, dated. Game files: all stock. |
| [FINDINGS.md](FINDINGS.md) | Verified findings, tiered like the corpus findings.jsonl |
| [OPEN_ITEMS.md](OPEN_ITEMS.md) | Known problems found but not fixed yet |
| [install-layout.md](install-layout.md) | Folder layout and how the VB launcher switches seasons |
| [file-formats.md](file-formats.md) | GDB, RCD, VEH, HDV, engine.ini, ratios, TBC, track GDB, PLR |
| [physics-engine-facts.md](physics-engine-facts.md) | How F1.exe computes engine power, how car files are found, SDK doc errors |
| [lightloader-plugins.md](lightloader-plugins.md) | Installed plugins, on/off state and settings |
| [telemetry-howto.md](telemetry-howto.md) | Recording live data from the Telemetry plugin and analysing it |
| [cases/2026-11-25-historic-cars-handbrake.md](cases/2026-11-25-historic-cars-handbrake.md) | Solved case: old cars slow until the end of lap 1 |
| [cases/2026-12-04-driver-form-randomizer.md](cases/2026-12-04-driver-form-randomizer.md) | `DriverForm.cmd`: random per-round driver form, backup/restore |
| [HANDOVER-rewind-other-isi-games.md](HANDOVER-rewind-other-isi-games.md) | Porting Race Rewind to GTR2 and rFactor 1: file facts, lessons, checklist |
| [HANDOVER-rewind-rfactor.md](HANDOVER-rewind-rfactor.md) | Rewind for rFactor 1: file facts, leads, lessons from GTR2, steps |
| [puncture-feasibility.md](puncture-feasibility.md) | Punctures in the Mechanical Failures plugin: feasible, test plugin in `f1c/mods/puncture_test` |
| [consolidation-feasibility.md](consolidation-feasibility.md) | F1 Challenge, rFactor 1 and GTR2 in one game: inventory, archive formats, options |
| [gtr2/](../../../../../gtr2/README.md) | GTR2: rewind plugin, findings, investigation record (top-level folder) |
| [rfactor1/](../../../../../rfactor1/README.md) | rFactor 1: feasibility report, logging plugin |
| [tools/](tools/) | `record_telemetry.py`, `analyse_run.py`, `pe_lookup.py` (look things up in a readable program) |

## Ground rules that worked
- **Evidence before theories.** Record live Telemetry early. One recording
  solved what hours of file reading couldn't (see the handbrake case).
- **Edit per-year source folders, never `SeasonData` copies.** The launcher
  overwrites `SeasonData` on every season start.
- **Back up any game file before changing it**, and ask the owner first.
- Car files are found **by file name** across the season's Vehicles folder.
  Same-name files in another folder can collide.
- This repo's SDK is the reference for engine internals (start with
  `AGENTS.md` / `LLM_GUIDE.md`). Its docs have a few errors;
  see physics-engine-facts.md.

## About the owner's setup
- Game: F1 Challenge 99-02 "VB" community edition with every season 1949–2026,
  launched via `F1 Challenge VB.exe`; mods via Lightloader.
- Wheel: Fanatec CSL Elite base (through Lightloader ControllerHub).
- Driver profile folders are written as `Save\<year>\<profile>\` here.
- Seasons often used as examples: 1950, 1956, 1965, 2000, 2020.
- Windows 11 in German; PowerShell 5.1, Git (installed 2026-11-25), Python 3.12.
