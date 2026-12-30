# The dialog window

The dialog window is the box a field message types into. It opens over five frames, growing out from its middle row, stays open while the message runs, and closes over five more, taking its outer rows away first. It sits at the top or the bottom of the screen, it can show no box at all for a text-only message, and the same state carries the map title's smaller box. It also decides where the text area is and how far apart the text's lines are.

Like the dialog engine ([dialog.md](dialog.md)), the window is logic only: a plain struct advanced by one function once per frame. It holds no picture and includes no rendering type. The box's art and colors come from the cartridge, and its components draw it from the window's state.

The behavior it reproduces is specified in [`docs/contracts/dialog_window.md`](../../contracts/dialog_window.md); this page is about using and changing the code.

## Public surface

```cpp
#include "text/dialog.h"
#include "text/dialog_window.h"

using namespace ostinato::text;

DialogState text;
DialogWindowState window;
initDialog(text);                                         // at map load
initDialogWindow(window);

startDialog(text, 1203, context);                         // an event shows message 1203...
openDialogWindow(window, WindowPlacement::Bottom, false); // ...in a box at the bottom

while (running) {
    tickDialog(text, input, context);                     // the text first
    if (windowCloseRequested(text)) {
        closeDialogWindow(window);                        // the message's end reaches the window
    }
    tickDialogWindow(window);                             // then the window
    if (isClosed(window)) { /* the event moves on */ }
}
```

| Function | What it does |
|---|---|
| `initDialogWindow(state)` | Resets the window, as entering a map does: closed, no steps taken, no title box. |
| `openDialogWindow(state, placement, textOnly)` | Opens the window for a message, at the top or the bottom, with no box behind the text when `textOnly`. The steps already taken carry on (see *Gotchas*). |
| `closeDialogWindow(state)` | Starts the close. The text engine asks for it once a message's last page is gone. |
| `tickDialogWindow(state)` | One field frame. Nothing about the window changes anywhere else. |
| `isClosed(state)` | The window is closed. An event that shows a message and waits for it waits on this. |
| `openMapTitleWindow(state)` / `closeMapTitleWindow(state)` | Puts the map-title box up or takes it down, both at once. Taking it down does nothing unless it is up. |
| `rowsShown(state)` | How many of the box's rows are showing, always the middle ones. |
| `firstRowShown(state)` | The first of the box's rows that shows, counting from the top border; the rows shown are always the middle ones. 0 for the title box. |
| `boxTopRow(state)` | The cell row the box's top is on: `kDialogWindowTopRow` or `kDialogWindowBottomRow`. |
| `textAreaTop(state)` | The screen y of the top of the text area in this window's box. |
| `titleTextAreaTop()` | The screen y of the top of the map title's text area. |
| `linePitch(state)` | How far apart the text's lines are right now: `kOpeningLinePitch` (16) while the window opens, `kLinePitch` (15) otherwise. |

### The state

| Field | Meaning |
|---|---|
| `phase` | `Closed`, `Opening`, `Open` or `Closing`. |
| `step` | The opening steps taken, 0 to `kWindowOpenFrames`. Each opening frame takes one and each closing frame undoes one. |
| `placement` | `WindowPlacement::Top` or `Bottom`, from the last `openDialogWindow`. |
| `textOnly` | The message shows no box: the text sits where it would, over whatever is behind it. |
| `titleShowing` | The map-title box is up. |

## A message's window, frame by frame

The frame a message starts is the frame its window takes its first step, and the frame its first glyph is typed.

| Frame | Rows shown | Phase | Line pitch |
|---|---|---|---|
| start | 1 | `Opening` | 16 |
| +1 | 3 | `Opening` | 16 |
| +2 | 5 | `Opening` | 16 |
| +3 | 7 | `Opening` | 16 |
| +4 | 9 | `Open` | 15 |
| close asked for | 7 | `Closing` | 15 |
| +1 | 5 | `Closing` | 15 |
| +2 | 3 | `Closing` | 15 |
| +3 | 1 | `Closing` | 15 |
| +4 | 0 | `Closing` | 15 |
| +5 | 0 | `Closed` | 15 |

The window reports closed one frame after its last row has gone. The text engine never asks for a close sooner than ten frames into a message, so through it the box is always fully open when it starts to close.

A text-only message runs the same frames and the same rows. Only the picture differs: there is no box, and what is behind the text stays in view.

## Where the text sits

```cpp
const int x = kTextAreaLeft;            // 16: the pen's first ink is at x 20
const int y = textAreaTop(window);      // 12 for a top box, 148 for a bottom one
const int pitch = linePitch(window);    // line n's top is y + n * pitch
```

The box's top is cell row 1 or 18, at screen y 8 or 144, and the box is nine 8-pixel rows tall. The text area starts `kTextAreaTopInBox` rows into the box, so line 0's ink is on the first row under the top border. Once the box is open the lines are 15 pixels apart and the fourth line's shadow lands on the bottom border's first row. While it opens they are 16 apart, so on the frame the box finishes opening lines 1, 2 and 3 move up by 1, 2 and 3 pixels; the rendering components key each glyph by its line and place, so they move rather than being replaced.

The map title has its own text area, `titleTextAreaTop()`, which sits lower in the title box than a message's does in its box. The title box is four rows tall and always at the top.

These positions are what the rendering components take as their `(x, y)` and `linePitch` ([../rendering/components.md](../rendering/components.md)).

## The box's art and colors

```cpp
#include "text/window_art.h"
#include "text/window_layout.h"

const text::WindowArt& art = content.windowArt;             // read from the cartridge at launch
const game::Configuration& config = party.config;           // the player's wallpaper and colors
const WallpaperId wallpaper = config.battleWallpaper();
const text::IndexedImage sheet = text::buildWindowSheet(art, wallpaper);
const text::WindowColors colors =
    text::windowColors(config.windowPalettes[static_cast<std::size_t>(wallpaper)]);
```

The cartridge holds eight wallpapers (`WallpaperId`), each 28 tiles (`WindowTile`) and a palette. `buildWindowSheet` lays a wallpaper's tiles out in one row, tile `t` in cell `t`, as indexed pixels 1 to 7 — no pixel is 0, so the box has no see-through pixel. Pixel value *v* takes the window's *v*-th color. Upload the sheet with 8 × 8 cells and a palette whose entries 1 to 7 are the seven colors.

The wallpaper and the seven colors are the player's choice, kept in the saved game's configuration ([game/configuration.md](../game/configuration.md)): the dialog window draws the wallpaper `battleWallpaper()` names, through that wallpaper's window palette, seven color words. `windowColors(palette)` gives the colors a palette draws in, each five-bit channel spread over 0 to 255; a word's top bit draws nothing. A new game writes the cartridge's palettes: `defaultWindowPalette(art, wallpaper)` is colors 1 to 7 of the wallpaper's palette on the cartridge, each word whole, `defaultWindowPalettes(art)` all eight, and `defaultWindowColors(art, wallpaper)` the colors a new game's palette draws in.

```cpp
game::Configuration config;                                    // a new game's settings
config.windowPalettes = text::defaultWindowPalettes(art);      // and its window palettes
text::windowColors(config.windowPalettes[0]) == text::defaultWindowColors(art, WallpaperId::WALLPAPER_0);
```

The dialog's text draws in the configuration's font color (`config.fontColor`), its shadow in black.

A battle draws its windows from the same art in brighter colors: each channel of each color raised by `kBattleWindowBrightening` (8) 31sts of full strength, and stopped at full strength. `battleWindowColors(colors)` gives a battle's seven colors from the field's.

```cpp
const text::WindowColors battle = text::battleWindowColors(colors);
```

The box's layout comes from the cartridge's code and is compiled in (`src/text/window_layout.h`):

| Name | What it is |
|---|---|
| `kDialogWindowFormation` | The box's nine rows of 32 tiles, top border first. Columns 0 and 31 repeat 1 and 30 and are never seen; the box shows `kWindowVisibleColumns` from `kWindowFirstVisibleColumn`. |
| `kMapTitleFormationRows` | The four formation rows the title box shows: the top border, two wallpaper rows, the bottom border. |
| `kWindowShading72` … `kWindowShading8` | How strongly each row is shaded, one table per height the box shows: 72 rows open, 56, 40, 24 and 8 while it opens. |
| `windowShading(heightPx)` | The table for a height, or an empty span. |
| `shadingLightens(row, heightPx)` | Whether a row of that table lightens the box (above its middle) or darkens it. |

The rows of both tables are generated by `tools/asm_parser/parse_window_data.py`, which checks them against the cartridge; edit the generator and re-run it rather than the generated files.

## Drawing it

The box is its own tile layer beneath the text, built from four components in `src/render/window/` ([../rendering/components.md](../rendering/components.md#the-dialog-window-components)):

| Component | Draws |
|---|---|
| `DialogWindow` | The box's tiles, the 30 visible columns, through the window's palette. |
| `WindowShading` | The light and dark bands, as `ColorGradient` regions on the box's layer. |
| `WindowSquash` | The vertical squash of the opening frames, as the box layer's transform. |
| `WindowClip` | What hides everything outside the rows shown while the box opens and closes, on both the box's layer and the text's. |

The developer preview (`ostinato-preview-dialog`, [dialog.md](dialog.md#preview)) draws the whole thing — backdrop, box and text — and its `--capture` mode writes the opening frames, each page, the first closing frame and the map title.

## Gotchas

- **Order matters within a frame.** Tick the text, pass its close request on, then tick the window. Ticking the window first makes every close one frame late.
- **Opening does not restart.** `openDialogWindow` keeps the steps already taken. An open window asked to open again stays open; a closing window asked to open grows again from the rows it is showing. Call `initDialogWindow` for a fresh closed window.
- **A close takes a frame even when closed.** `closeDialogWindow` on a closed window leaves it closing for one frame, so `isClosed` is false until the next tick.
- **The colors are the saved game's.** A default `game::Configuration` holds zero window palettes; write `defaultWindowPalettes()` into it before drawing through it, or the box draws black.
- **The title box does not arbitrate.** While it is up, `rowsShown` reports its four rows and `boxTopRow` the top, whatever the message window's own state is. The game never asks for both at once.

## Where to change things

| To change | Edit |
|---|---|
| The box's size and position, how long it takes to open, where the text area sits in it, the line spacing | `src/text/layout.h` — every constant is named there and used nowhere by value. |
| What a frame does to the window | `tickDialogWindow()` in `src/text/dialog_window.cpp`. |
| How the rows shown follow from the steps | `rowsShown()` in `src/text/dialog_window.cpp`. |
| When the lines are 16 or 15 apart | `linePitch()` in `src/text/dialog_window.cpp`. |
| How the art and a new game's palettes are read, and how a palette's words become colors | `src/text/window_art.cpp`. |
| Which wallpaper, palette and font color are drawn | the configuration the host draws from ([game/configuration.md](../game/configuration.md)); the previews build a new game's (`newGameConfiguration()` in `tools/previews/dialog/main.cpp`, `configurationOf()` in `tools/previews/battle/main.cpp`). |
| How the box is drawn | The components under `src/render/window/`. |
| The expected behavior | `docs/contracts/dialog_window.md`, then `tests/test_dialog_window.cpp`, which is written from it. |

`tests/test_dialog_window.cpp` drives the window frame by frame, runs a short message through the text engine beside it in the field's order, and runs the opening frames of every English message in the cartridge to pin how many type below their first line while the box is still opening.
