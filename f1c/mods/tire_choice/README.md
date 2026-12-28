# Tire Choice

In the race pit menu the game offers only the dry compound you started on, plus the
wet ones. With this mod the menu offers every compound in your car's tire file.

- Player's car only. AI cars keep the game's rule and their tire strategy.
- Race sessions only, offline only. Nothing else changes, and no tire files are touched.
- The menu still starts on your current compound, with "No change" as before.
- "Every compound" includes qualifying tires if the car's tire file has them.
- Settings: `tire_choice.ini` (`Enabled=0` = the game's own rule).
- `tire_choice_log.txt`: the compounds on offer, one line per race.

Status 0.1.0: works in the game, and passes the tests on the real game code outside it.

## How it works
`0x4A5820(menu, n)` returns the n-th compound on offer. Everything in the pit menu goes
through it: the number of entries, up and down, the text, and the tires fitted at the
stop. It skips a dry compound unless it is the one locked at `menu+0x15C`, which
`0x4A5330` sets to the starting compound when the car enters a session of type 5 to 7.

The mod hooks `0x4A5820`. If the menu belongs to the player's car (`menu+0` equals
`0x7C54E8`), the session is a race (`0x7C56A4` = 7) and the game is offline, it sets the
lock to -1 (no limit) for that one call and then puts it back. The game picks the player's
car before it builds the menus, so the list is the same for the whole race. That matters,
because the menu stores a position in the list, not a compound.

Marking all tires `WetWeather=1` in the tire file also gets around the lock, but it applies
to every car using that file.

Exceptions to `MOD_STANDARD.md`: no broker (one hook, called by the game on its own
thread), no usage report, and the few log lines are written on the game thread. Replays
are not treated specially.

## Build and test
`build.bat` writes `%TEMP%\f1c-tire-choice\tire_choice.dll`.
`tests/run.sh PATH_TO_F1.exe` runs the hook on the game's real pit menu code outside the
game. Do not run it while the game is running.
