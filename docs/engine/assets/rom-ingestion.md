# ROM ingestion

How a player's cartridge reaches the running game, and how to read a part of it.

## The route

Two steps, and no third way in:

1. **Install** — the player points at their cartridge. It is identified, and the image
   is copied into their own files as `rom/cartridge.sfc`. Once, ever.
2. **Ingest** — every launch reads the families the game needs straight out of that
   copy, at the addresses the cartridge itself uses.

The install happens either through a native file dialog on a first launch, or headlessly
via `ostinato-vi --install-rom <path>`. Both call the same function.

```
$ ostinato-vi --install-rom ~/roms/ff3.sfc
Installed Final Fantasy III 1.1 (U).
```

Add `--out <dir>` to install somewhere other than the default location — what CI does,
and what you want when testing an install without touching your own files.

## Where the cartridge lives

Under the engine's asset root, at the literal path `rom/cartridge.sfc`.

The asset root is the per-user data directory — the same place saves go — so a player's
cartridge sits beside the rest of their files, wherever the program itself happens to be
installed. A binary still sitting inside its own source checkout uses the checkout
instead, so a developer's install lands in the tree they are working in.
`assets::configureAssetRoot` (`src/assets/asset_root.h`) picks between the two, and every
program that reads the cartridge — the game and each developer preview under
`tools/previews/` — calls it once at startup, after `EngineConfig::setActive`, so they all
read the same cartridge. Each passes the project root its build baked in, or nothing.
`assets::developmentAssetRoot` is the decision itself, and it compares path components
rather than strings so a sibling directory whose name merely begins with the project's is
not mistaken for being inside it.

**Asset paths are always spelled in place.** Every site that names the cartridge writes
the string `"rom/cartridge.sfc"` literally. The engine's build scan reads these paths out
of the source text, so a path held in a variable or returned from a helper is invisible
to it.

## Recognizing a cartridge

Three revisions are accepted: Final Fantasy VI 1.0 (J), Final Fantasy III 1.0 (U), and
Final Fantasy III 1.1 (U). Recognition is by size and CRC32 over the whole image, so a
modified or mis-dumped file is refused outright rather than half-read.

```cpp
#include "assets/cartridge.h"

// Some dumps carry a 512-byte copier header. It is recognized by length and dropped
// before anything reads or identifies the bytes.
const std::span<const std::uint8_t> image = assets::stripCopierHeader(bytes);

if (const std::optional<GameVersion> version = assets::identifyRom(image)) {
    // language(*version) says which of the two address sets applies.
}
```

`include/ostinato/rom_identity.h` carries the facts: `kRomSizeBytes`,
`kCopierHeaderBytes`, and `kRomIdentities`, the three `{version, crc32}` rows.

## Installing

```cpp
const assets::InstallResult result = assets::installCartridge(romPath, retropp::assetRoot());
if (!result.succeeded) {
    std::cerr << result.message << "\n";   // names the cartridges that would work
}
```

`installCartridge` takes either a path or an image already in memory. The copy is
written atomically, so an interrupted install leaves the previous cartridge intact
rather than a truncated one, and a refused image writes nothing at all.
`assets::cartridgeInstalled(root)` answers whether one is already there.

The dialog half lives in `src/assets/first_start.h`. `ensureCartridgeInstalled` runs the
whole decision: check, ask, install, check again. A dismissed dialog is re-offered once
with the consequence stated; a second dismissal is taken as an answer; a dialog that
*failed* is not re-offered, because it will fail again. The four-argument overload takes
the presence check, the dialog, and the install as callables, which is how the tests
drive every path without a window or a filesystem.

## Reading families out of it

```cpp
const assets::IngestedContent content = assets::ingestCartridge();

content.version;                       // which revision this is
content.text.itemName(ItemId::POTION); // the corpus, read out of the cartridge
content.worldTiles;                    // the world-map tile pool
content.dialogFont;                    // the dialog font: artwork, widths, choice arrow
content.windowArt;                     // the dialog box's wallpapers and their palettes
content.monsterSprites;                // every monster's stencil, for its size in battle
content.battleBackgrounds;             // every battle background's art, decoded on demand
content.monsterImages;                 // every monster's picture and colors
content.characterSheets;               // every party member's battle frames and colors
content.smallFont, content.smallFontColors;  // the small font's glyphs and palettes
content.statusArt;                     // the status art, compressed: the damage numerals among it
content.titleProgram;                  // the title and cutscene program, compressed
content.monsterDeathColors;            // the colors a dying monster fades out in
content.noDanceBackground;             // the battlefield a dance of none changes to
content.routines;                      // the cartridge's decompressor, on a machine of its own
content.image;                         // the whole image, for a battle that runs the cartridge's battle program
content.aiScriptPointers;              // the monster scripts' pointer table, which places each script step
```

`image` and `aiScriptPointers` are what a battle that can jump past one of its tables takes as `BattleStart::cartridgeImage` and `BattleStart::aiScriptPointers`: it hosts the image on a machine of its own and runs the cartridge's battle program beside its own ([../battle/handed-to-the-cartridge.md](../battle/handed-to-the-cartridge.md)). The battle reads neither itself. `aiScriptPointers` is empty on the Japanese cartridge, whose table has no known place.

`dialogFont` is described in [../text/font.md](../text/font.md), `windowArt` in
[../text/window.md](../text/window.md), `monsterSprites` in
[../data-layer/monster-sprites.md](../data-layer/monster-sprites.md), and the battle's art and
the routine that unpacks it in [battle-art.md](battle-art.md). `titleProgram`, decoded, holds what a
console just switched on leaves in the battle's list of items obtained
([../battle/rewards.md](../battle/rewards.md#items-obtained)). `noDanceBackground` is one byte of
the dance table's region, the one a dance of none reads, which a battle takes as
`BattleStart::noDanceBackground` ([../battle/commands.md](../battle/commands.md#dance)).
`monsterDeathColors`, `noDanceBackground` and `routines` are empty on a cartridge where their family
has no known place, the Japanese one. `IngestedContent` is move-only: the routine machine stays where
it is.

Reading a cartridge needs no emulator. Final Fantasy VI is a HiROM cartridge, which maps
its banks straight onto the image, so an address becomes an offset by arithmetic —
`assets::HiRomImage` (`src/assets/rom_reader.h`) is the one place that knows how, and it
is the only place in the port that does arithmetic on a cartridge address. `read` takes a
region; `readToEnd` takes an address and gives everything from it to the end of the image,
for the one read that begins inside a family and runs on past it (a battle background's map
graphics block). `readWithIndexHighByte(table, n)` gives as many bytes as `table` holds from
256 × `n` past its start: what a table read by a byte position reaches when the position is read
sixteen bits wide with `n` as its high byte. The battle's Chain Saw reads the RNG table that way
([../battle/core.md](../battle/core.md#random-numbers)):

```cpp
const auto table = romRegion(RomAsset::RNG_TBL, Language::EN);
const std::uint8_t dialogX = 4;   // where the field's dialog left its text
std::span<const std::uint8_t> entries = cartridge.readWithIndexHighByte(*table, dialogX);
```

The one thing a plain read cannot reach is a compressed family: the battle backgrounds'
tilemaps and graphics are unpacked by the cartridge's own routine, placed on a machine the
engine runs for the purpose ([battle-art.md](battle-art.md)).

The spans inside `IngestedContent` outlive the call: the tile pool is cataloged with the
engine's data library, which resolves an entry once and keeps it for the life of the
program.

There is an overload taking an image directly, for reading a cartridge that has not been
installed — the tests use it.

Failures throw. A cartridge that cannot be read, or one that is not an accepted revision,
is a real problem, and an empty corpus would look like a game with nothing to say.

## Where each family lives

`src/data/rom_regions.h` maps a family to a place in the cartridge.

```cpp
#include "data/rom_regions.h"

// Where the dialog lives in a US cartridge.
const std::optional<retropp::MemoryRegion> place = romRegion(RomAsset::DLG1, Language::EN);

// The family a text class's records live in.
const RomAsset asset = textClassAsset(TextClass::ITEM_NAME);
```

- `RomAsset` (`include/ostinato/rom_asset.h`) names all 165 families — the script, the
  graphics, the sound samples, the numeric tables, and one routine.
- `romRegion` returns `nullopt` when a language does not ship a family. The US cartridges
  name item types and the Japanese one gives characters titles; neither has the other's
  table.
- `romRegions()` is the whole 322-row table, for iteration.

Most families come from the rip lists upstream's extraction tooling walks. Nine it leaves in
the assembly — the world animation frames, the dialog font's width table, the choice arrow, the
monster graphics properties, the battle backgrounds' two pointer tables, the dying monster's
palette, the decompressor and the dance table — are placed by `tools/asm_parser/parse_rom_regions.py`
from the assembly. Each is proved against the cartridge, pinned exactly between two ripped neighbors,
or — the monster graphics properties — ends exactly where the ripped monster palettes begin with every
record's stencil number and flags compared with the cartridge; the decompressor is assembled from
its source and found exactly once; the dance table's ten bytes are found exactly once in their bank,
and the one long load in the battle program that names their address is found exactly once. The dance
table's region is the 256 bytes the battle's load reaches from the table with an eight-bit index,
not the table's ten. The world animation frames, the arrow, the palette and the decompressor have no
Japanese row: the Japanese build moves them by an amount only assembling it would settle. The dance
table has none either: its place is found in the English cartridge, and in the Japanese build a ripped
family borders it on one side only.

Addresses are the cartridge's own. A family wider than the bank it starts in reads
straight through — the dialog bank does exactly this — because a read is one extent
rather than a per-bank walk.

## World tile patches

The world map's story-gated modifications point into a pool of tiles that lives in the
cartridge, so the decoded view is built over ingested bytes rather than compiled-in ones.

```cpp
for (const auto& chunk : worldModifications(WorldMapId::WORLD_OF_BALANCE)) {
    const WorldTilePatch patch = content.worldTiles.patchAt(chunk.patch);
    patch.destination();  // where it stamps, in columns and rows
    patch.width();        // the high nybble of the packed size byte
    patch.height();       // the low nybble
    patch.tiles();        // width x height, row-major
}
```

A chunk's reference counts from the start of the modification block, which opens with the
per-world chunk lists; `WorldTilePool` knows how far into that block the tiles begin and
does the subtraction. A reference outside the pool, or a record the pool is too short to
hold, gives a patch whose `valid()` is false rather than a read past the end.

## Gotchas

- **The identity comes first.** `EngineConfig::setActive` must run before anything
  resolves the asset root, because the per-user directory is derived from the app
  identity. `main` does this ahead of the flag and the dialog alike.
- **Nothing here skips.** A test that wants a cartridge either reads one or fails. There
  is no emulator in this path to be missing.
- **A family with no consumer still has a region.** The table carries every family the
  cartridge holds, including ones nothing reads yet. Only the families with a consumer are
  read at launch.

## Where to change things

| To do this | Edit |
|---|---|
| Read a family nothing reads yet | The read section of `ingestCartridge` in `src/assets/cartridge.cpp` — ask `romRegion` for its place and read it |
| Change where the cartridge is kept | The literal `"rom/cartridge.sfc"` at every site that names it (registration, presence, install) |
| Change what the dialog says, or how many times it asks | `src/assets/first_start.cpp` |
| Accept a different set of cartridges | The CRC branches upstream, then regenerate — the identity table is emitted, not hand-written |

`include/ostinato/rom_asset.h`, `include/ostinato/rom_identity.h`, and
`src/data/generated/rom_regions_data.inc` carry an `AUTO-GENERATED` banner naming the
command that produces them. Edit them by regenerating, not by hand; each has a fixture
under `tests/fixtures/` that a test compares every row against.
