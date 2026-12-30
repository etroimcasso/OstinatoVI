# Engine — Game

Guide for the game's saved state: the party as the game keeps it between battles and the player's configuration. Read this if you want to build a party for a battle, read or change a setting, or find where a byte a battle writes into the saved game lands.

## What this area is

Plain data the battle, the field and the menus share, with a few lookups and the conversions to and from the bytes the game keeps it in. Nothing here draws, ticks or reads the cartridge. Everything lives in `src/game/`, namespace `ostinato::game`.

## Index

| File | Covers |
|---|---|
| [party.md](party.md) | `game::Party`: the sixteen character records, who is in which party, the spells learned, the party's other learned abilities, the gil, steps and Morph supply, the inventory and the configuration; a record as its 37 bytes; where a win's spell learning lands. |
| [configuration.md](configuration.md) | `game::Configuration`: the battle and message settings, the menu's settings and the wallpaper, the second controller, the button mapping, the spell order, the font color and the eight window palettes; each settings byte as the game keeps it; a new game's settings. |

The battle switches, which events, monster scripts and battles share, are in [battle/start.md](../battle/start.md#the-battle-switches).
