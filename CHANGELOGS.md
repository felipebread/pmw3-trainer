# Changelog

[Skip to the standalone trainer (1.0)](#release-1-0)

## PMW3_CT_beta0001

- First public Cheat Engine table (Beta 1.0).
- Combined the power-up ID tracker and the Give Power-Up controls in one table.
- Players could choose Ghost Pellet, Chrome, Slowdown (beta), Loop, Super (Stomp) or Shock.
- Kept the current power-up ID, feature names and table layout.
- Removed the activation count, last requested ID, player object address and status diagnostics.
- Tested Give Power-Up across level changes and game restarts, with and without an active power-up.

## PMW3_CT_beta1_1

- Added Super Jump and Super Speed.
- Removed debugging code, reducing the table size by 30%.
- Switched from four-digit beta numbers to major and minor versions, starting with Beta 1.1.

## PMW3_CT_beta1_2

- Added Infinite Bouncing, Super Bounce and Always Strongest Bounce.
- Simplified the table interface and removed the remaining debugging controls.

## PMW3_CT_beta1_3

- Added Infinite Rev Roll Time, Instant Rev Roll Charging and the level loader.
- Moved the feature list and instructions from the README into a separate guide.
- Last Cheat Engine table before the standalone trainer.

<a id="release-1-0"></a>

## 1.0

- First standalone Windows trainer. You can now use the in-game menu or the command line without Cheat Engine.
- Moved the table’s controls into five panels — Pac-Man, Power-ups, Physics, Abilities and Game.
- Super Speed, Super Jump and Super Bounce each have a switch and a value field. Each multiplier ranges from 0.1× to 10× and defaults to 1.5×.
- The Game panel lists 36 destinations. Select one and press Load level.
- Added Appearance settings for the theme, accent, menu size and shortcut. Press Insert to open the menu for the first time.
- The trainer now remembers appearance settings and multiplier values between sessions. Each session starts with effects and locks off.
- Added Reset to turn off effects and locks and restore the three multipliers to 1.5×.
- The launcher checks the game executable before connecting. Run it again to reconnect to the same session.
- Added `--status` to check the connection and `--diagnostics` to save a report with recent log entries.

See [Usage](README.md#usage) and [Controls](README.md#controls) to get started.
