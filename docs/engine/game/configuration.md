# The player's configuration

`game::Configuration` is the player's configuration as the saved game keeps it: the battle and message settings, the menu's settings and the wallpaper, which party slots the second controller drives, the button mapping, the two controllers and the spell order, the font color and the eight window palettes. It is part of `game::Party` (`Party::config`, [party.md](party.md)), saved and loaded with it.

The game keeps the settings in ten bytes, each holding several settings in its bits, then the font color and the palettes as color words. Every field of `Configuration` is one setting, typed; `byteOf()` and `setByte()` give and take a settings byte whole, every bit of it kept, so a byte written by anything — the config menu, an edited save, a battle whose spell learning lands on it ([party.md](party.md#where-a-wins-spell-learning-lands)) — reads back unchanged.

## Files

| File | Holds |
|---|---|
| `src/game/configuration.h` | `Configuration` and its setting types (`CommandSet`, `BattleMode`, `CursorMemory`, `SoundOutput`, `Reequip`, `PadButton`, `SecondControllerSlots`, `ButtonMapping`), `WindowPalette`, `kNewGameFontColor`, `ConfigurationByte`, `byteOf()`, `setByte()` |
| `src/text/window_art.h` | `defaultWindowPalette()` and `defaultWindowPalettes()`, the window palettes a new game writes, read from the cartridge; `windowColors()`, the colors a window palette draws in ([text/window.md](../text/window.md)) |

## The settings

| Field | Is |
|---|---|
| `commandSet` | `Window`: every battle command opens its window; `Short`: the short set |
| `messageSpeed` | 0 (fastest) to 7; the config menu offers 0 to 5 and shows them 1 to 6. A battle reads it at every message ([battle/presentation.md](../battle/presentation.md)) |
| `battleMode` | `Active` or `Wait`: whether battle time runs on while a command's window is open |
| `battleSpeed` | 0 (fastest) to 7; the menu offers 0 to 5. It slows the monsters' gauges |
| `gaugeShown` | whether the battle shows the ATB gauges |
| `cursor` | `Reset` or `Memory`: whether a menu's cursor starts where it was left |
| `sound` | `Stereo` or `Mono` |
| `reequip` | `Optimum` or `Empty`: what the equipment menu's Remove All leaves |
| `wallpaper` | 0 to 15, as the menu reads it; the menu offers 0 to 7. `battleWallpaper()` is its low three bits, the wallpaper a battle's windows and the field's dialog window draw |
| `secondControllerSlots` | the party slots the second controller drives when two controllers are on, one bit a slot (`controls(slot)`); the top four bits are kept |
| `buttonMapping` | the button each of the eight buttons acts as (`PadButton`), when `customButtons` is on |
| `twoControllers`, `customButtons` | the two switches |
| `colorSelected` | the color the config menu edits: 0 the font, *c* the window's color *c* |
| `spellOrder` | 0 to 7, the order a battle's spell list is laid out in; the menu offers 0 to 5 ([battle/start.md](../battle/start.md#spell-lists)) |
| `fontColor` | the color a battle's text and the field's dialog text draw in (`CartridgeColor`) |
| `windowPalettes` | the palette each wallpaper's windows draw through, wallpaper *w*'s at index *w*: seven color words (`WindowPalette`) |

A battle copies the settings it runs with into `BattleState::config` at its start and at each stage of the final battle (`BattleConfig`: the battle mode, the battle speed, the gauge, the spell order and `battleWallpaper()`), so a battle that writes a settings byte changes the next stage's settings, as it changes the next battle's. The message speed and the colors are read from `state.party.config` where they are used.

## A new game's settings

A default `Configuration` holds the settings a new game writes — the Window command set, message speed 2, Wait, battle speed 2, the gauge shown, wallpaper 0, the buttons as they are, spell order 0, a white font (`kNewGameFontColor`) — but for the window palettes: a new game copies those from the cartridge, so a default `Configuration`'s are zero until they are written.

```cpp
#include "game/configuration.h"
#include "text/window_art.h"

using namespace ostinato;

game::Configuration config;                                            // a new game's settings
config.windowPalettes = text::defaultWindowPalettes(content.windowArt);  // and its window palettes
```

`text::defaultWindowPalette(art, wallpaper)` is one wallpaper's: colors 1 to 7 of the wallpaper's palette on the cartridge, each word whole.

## The bytes

`ConfigurationByte` names the ten bytes in the order the game keeps them:

| Byte | Holds |
|---|---|
| `BattleAndMessage` | the short command set in bit 7, the message speed in bits 4-6, Wait in bit 3, the battle speed in bits 0-2 |
| `MenuAndWallpaper` | the gauge hidden in bit 7, cursor memory in bit 6, mono in bit 5, reequip empty in bit 4, the wallpaper in bits 0-3 |
| `SecondControllerSlots` | the second controller's slots, slot 0 in bit 0 |
| `ButtonsAB`, `ButtonsXY`, `ButtonsLR`, `ButtonsStartSelect` | two buttons each, the first in the high four bits |
| `ControllersColorAndOrder` | two controllers in bit 7, custom buttons in bit 6, the color selected in bits 3-5, the spell order in bits 0-2 |
| `FontColorLow`, `FontColorHigh` | the font color's word, low byte first |

```cpp
game::Configuration config;
config.battleMode = game::BattleMode::Active;
config.messageSpeed = 4;
game::byteOf(config, game::ConfigurationByte::BattleAndMessage);  // 0x42

game::setByte(config, game::ConfigurationByte::MenuAndWallpaper, 0x83);
config.gaugeShown;         // false: bit 7 hides the gauge
config.battleWallpaper();  // WallpaperId::WALLPAPER_3
```

A window palette's colors are kept as words (`CartridgeColor::word`); a word's top bit is kept and draws nothing.

## Gotchas

- **The palettes are not a new game's by default.** Write `defaultWindowPalettes()` into a configuration before drawing through it, or every window draws black.
- **Settings past what the menu offers are kept.** A message speed, battle speed or spell order of 6 or 7, a wallpaper of 8 to 15 and a button past `Select` never come from the menu, but a battle's learning or an edited save can leave them; every reader takes them as they are.
- **The battle reads the low three bits of the wallpaper**, so wallpapers 8 to 15 draw as 0 to 7 in a battle and on the field.

## Where to change

| To change | Edit |
|---|---|
| A new game's settings | the defaults in `configuration.h`; the palettes in `defaultWindowPalette()` in `src/text/window_art.cpp` |
| Where a setting lies in its byte | `byteOf()` and `setByte()` in `src/game/configuration.cpp` |
| What a battle copies from the configuration | `battleSettings()` in `src/battle/battle_start.cpp` |
