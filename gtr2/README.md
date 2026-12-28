# GTR2 (GTR 2 - FIA GT Racing Game)

Work on GTR2, a sister game of F1 Challenge 99-02 with a closely related engine.

| Path | Content |
|---|---|
| [race_rewind/](race_rewind/) | Plugin: Ctrl+Shift+R goes back about 5 seconds in an offline race. Source, tests, build script |
| [class_list/](class_list/) | Plugin: shows all car classes in one list on the class page, with a setup tool for reinstalls and mod changes. Source, tests, build script, menu addresses |
| [FINDINGS.md](FINDINGS.md) | Reusable results: engine addresses, memory, Direct3D, sound, what was tried and failed |
| [docs/rewind-investigation.md](docs/rewind-investigation.md) | The full record: which program, address checklist, every live run with its numbers |

The F1 Challenge version is `f1c/mods/race_rewind`. The handover that started this work is
`f1c/sdk/research/investigations/claudef1/HANDOVER-rewind-other-isi-games.md`.

State on 2026-12-26: rewind version 0.6.0 works in the game, tested in one full race with 4 rewinds. No game files and no
ready-made DLL are in this repository.
