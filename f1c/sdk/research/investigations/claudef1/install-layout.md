# Install layout and season switching

Verified 2026-11-25 by reading `F1VB.BAT` and the folders.

## Main programs in `C:\Formula1`
- `F1.exe`: the game (32-bit, Direct3D 8). Lightloader reports it as the "variant" VB exe.
- `F1 Challenge VB.exe`: season picker / launcher.
- `Lightloader.exe`: mod manager. `dinput8.dll` is its proxy loader.
- Graphics wrappers present: d3d8/d3d9 (`d3d8d.dll`, `d3d9.dll`), dgVoodoo, ReShade.
- Extra tools: `tools\driver_ai_toolkit` (has a MANUAL.md), `tools\web_telemetry`,
  `GridSigns.exe`, `CarColorsTextGenerator.jar`, F1CUILive plugin.

## How a season is activated (`F1VB.BAT`, `var=<year>`)
The launcher copies the year's sources into the live slots, then starts the game:

| Source (per year) | Copied to |
|---|---|
| `SeasonIcon\<year>\*.gdb, *.bmp` | `SeasonData\` (season file + icon) |
| `SeasonIcon\<year>\terrain.ini` | `SeasonData\Circuits\terrain.ini` |
| `Drivers Ability\<year>\*.rcd` | `SeasonData\Drivers\` (old .rcd deleted first) |
| `SeasonData\Vehicles\<year>\cmaps.mas, cdb.mas` | `SeasonData\Vehicles\` and `SeasonData\Circuits\` |
| `Pit Animation\<year>\Pits` | `SeasonData\Circuits\Pits` |
| `Ftingame\<year>`, `Movies\<year>\Gametitle.bmp` | UI branding |
| `F1CLiveUIPlugin\Magic\<year>\magic.ini` | F1CUILive plugin |

`Config\<year>\config.ini` sets `VEHICLESDIR`, `SAVEDIR`, `REPLAYDIR` to
`...\<year>\` and `GRIDSIZE` (e.g. 2020 = 24, 1969 = 28).

**Rule: change the per-year source folders, not `SeasonData`.** The next season
launch overwrites the copies.

## Shared and per-year content
- **Tracks are shared:** `SeasonData\Circuits\0000F1VB\<CODE>\` (247 tracks,
  codes like `MONMON`, `BELSPA`, `GBRSIL`), each with year layouts
  `2000_<CODE>_<year>\`.
- **Cars per year:** `SeasonData\Vehicles\<year>\<team or chassis>\`
  (.veh, .hdv, .gen, engine.ini, ratios.ini, .tbc, textures, team .wav).
- **Driver profiles per year:** `Save\<year>\<profile>\` (`<name>.PLR`,
  `tempGarage.svm` = last setup, `F1_<year>.bch` = championship).
  **Controls and driving aids are stored per season**, so a binding change
  must be repeated in each season's profile.
- Folders with one subfolder per year (1949–2026): SeasonIcon, Drivers Ability,
  Config, Ftingame, Movies, Pit Animation, Save.
