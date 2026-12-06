// The three tiles of the first party member's sprite sheet that a battle writes into.
//
// While a battle runs, the bytes it reads and writes past the party's records
// (battle/past_the_records.h) are part of the first party slot's sprite sheet as the battle's graphics
// hold it loaded. Forty of the sheet's bytes, in three of its tiles — the last tile of the member's
// frame 21 and the first two of frame 22 — are the bytes the battle takes for a record. So whatever loads
// or redraws the first member's sheet changes what the battle reads there, and what the battle writes
// there shows in the member's sprite. Four more bytes of the third tile go with them
// (PastTheRecords::upperPlanesOfTheEquipmentRows): the battle carries them for the Clear look's redraw,
// which reads them.
//
// FirstSlotSheetTiles holds the three tiles as they stand. A load of the sheet lays them from the
// cartridge, the Clear look redraws them, and the battle's bytes are read out of them and written into
// them through one placement:
//
//     FirstSlotSheetTiles tiles = sheetTilesTheBattleWrites(content.characterSheets, CharacterGfxId::TERRA);
//     writePastTheRecordsInto(tiles, battle.pastTheRecords);  // what the battle has written since the load
//     clearLookRewrite(tiles);                                // the member turns Clear
//     const PastTheRecords left = pastTheRecordsIn(tiles);    // what the battle reads from now on
//
// The party's looks keep the tiles and decide when each of these happens (battle/party_looks.h).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "battle/past_the_records.h"
#include "data/character_battle_sheet.h"
#include "ostinato/character_gfx_id.h"

namespace ostinato::battle {

// One tile's bytes, as the cartridge stores a tile.
using TileBytes = std::array<std::uint8_t, kTileBytes>;

// The three tiles, zeros until a sheet is loaded or the battle's bytes are written into them.
struct FirstSlotSheetTiles {
    // The last tile of frame 21. Its bytes 7 and 11 are the high bytes of the maximum HP and maximum MP of
    // the record below the first, its byte 26 that record's weapon, and its byte 31 the actor of the record
    // for no record (PastTheRecords). The battle reads and writes no other byte of it.
    TileBytes frame21Tile7{};
    // The first tile of frame 22: the record for no record's bytes 1 to 32, its graphics to its shield.
    TileBytes frame22Tile0{};
    // The second tile of frame 22. Its first four bytes are the record for no record's bytes 33 to 36: its
    // helmet, its armor and its two relics, the lower two bit planes of the tile's first two pixel rows. Its
    // bytes 16 to 19 are those rows' upper two planes, PastTheRecords::upperPlanesOfTheEquipmentRows, which
    // the battle carries and never reads. No other byte of it is the battle's.
    TileBytes frame22Tile1{};

    bool operator==(const FirstSlotSheetTiles&) const = default;
};

// Where the party's records begin in the first party slot's sheet, in bytes from the sheet's first: the
// place of the records in the memory the battle reaches them in. The record for no record begins one byte
// before it and the record below the first one record before it, which gives each of the battle's forty
// bytes a tile of the sheet and a byte of that tile. The four upper-plane bytes lie in the tile that holds
// the record for no record's helmet, half a tile on from it.
inline constexpr std::size_t kRecordsOffsetInTheFirstSlotsSheet = 0x1600;

// The three tiles as a load of `graphics`' sheet lays them: each is the sheet tile its frame names, read
// from the cartridge, or zeros where the frame names none — which both of frame 22's are. With no sheets
// (`sheets` not valid) a load lays three tiles of zeros.
FirstSlotSheetTiles sheetTilesTheBattleWrites(const CharacterBattleSheets& sheets, CharacterGfxId graphics);

// A tile redrawn for the Clear look: a pixel of color 1 stays, and every other pixel becomes color 0. In
// the tile's bytes, each row keeps in its first bit plane the bits whose other three planes are clear, and
// the other three planes are zeroed.
void clearLookRewrite(std::span<std::uint8_t, kTileBytes> tile);

// The three tiles redrawn for the Clear look, each from its own bytes as they stand: what the battle wrote
// into them is redrawn with the rest.
void clearLookRewrite(FirstSlotSheetTiles& tiles);

// The battle's bytes as the three tiles hold them, the four upper-plane bytes with them.
PastTheRecords pastTheRecordsIn(const FirstSlotSheetTiles& tiles);

// The battle's bytes, the four upper-plane bytes with them, written into the three tiles at their places.
// Every other byte of the tiles is left.
void writePastTheRecordsInto(FirstSlotSheetTiles& tiles, const PastTheRecords& past);

}  // namespace ostinato::battle
