#include "battle/first_slot_sheet_tiles.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <span>

#include "assets/tile_planes.h"
#include "data/battle_gfx_tables.h"
#include "game/character_record.h"
#include "ostinato/item_id.h"

namespace ostinato::battle {

namespace {

// --- the placement -------------------------------------------------------------------------------

// A sheet's tiles are its frames' tiles in order, eight to a frame (LoadCharGfx btlgfx_main.asm:8540-8562).
constexpr std::size_t sheetTile(std::size_t frame, std::size_t tileOfFrame) {
    return frame * kCharacterFrameTileCount + tileOfFrame;
}

// The three tiles the battle writes into, by their place in the frames.
constexpr std::size_t kFrameOfTheFirstTile = 21;
constexpr std::size_t kFrameOfTheOtherTwo = 22;
constexpr std::size_t kLastTileOfAFrame = kCharacterFrameTileCount - 1;
constexpr std::size_t kFrame21Tile7 = sheetTile(kFrameOfTheFirstTile, kLastTileOfAFrame);
constexpr std::size_t kFrame22Tile0 = sheetTile(kFrameOfTheOtherTwo, 0);
constexpr std::size_t kFrame22Tile1 = sheetTile(kFrameOfTheOtherTwo, 1);

// A byte of the sheet: which of its tiles, and which byte of that tile.
struct SheetByte {
    std::size_t tile;
    std::size_t byte;
};

constexpr SheetByte sheetByteAt(std::size_t offset) {
    return SheetByte{.tile = offset / kTileBytes, .byte = offset % kTileBytes};
}

// The record for no record begins one byte before the party's records, and the record below the first one
// record before them (battle/past_the_records.h).
constexpr std::size_t kRecordForNoRecordInTheSheet = kRecordsOffsetInTheFirstSlotsSheet - 1;
constexpr std::size_t kRecordBelowTheFirstInTheSheet = kRecordsOffsetInTheFirstSlotsSheet - game::kRecordBytes;

constexpr SheetByte byteOfTheRecordForNoRecord(std::size_t place) {
    return sheetByteAt(kRecordForNoRecordInTheSheet + place);
}

constexpr SheetByte byteBelowTheFirst(game::RecordByte field) {
    return sheetByteAt(kRecordBelowTheFirstInTheSheet + static_cast<std::size_t>(field));
}

// The three fields of the record below the first that the battle reaches in the sheet.
constexpr std::array<game::RecordByte, 3> kFieldsBelowTheFirst{game::RecordByte::MaxHpHighByte,
                                                               game::RecordByte::MaxMpHighByte,
                                                               game::RecordByte::Weapon};

constexpr bool inTheThreeTiles(SheetByte place) {
    return place.tile == kFrame21Tile7 || place.tile == kFrame22Tile0 || place.tile == kFrame22Tile1;
}

constexpr bool everyOneOfTheFortyLiesInTheThreeTiles() {
    for (std::size_t place = 0; place < game::kRecordBytes; ++place) {
        if (!inTheThreeTiles(byteOfTheRecordForNoRecord(place))) {
            return false;
        }
    }
    for (const game::RecordByte field : kFieldsBelowTheFirst) {
        if (!inTheThreeTiles(byteBelowTheFirst(field))) {
            return false;
        }
    }
    return true;
}

static_assert(everyOneOfTheFortyLiesInTheThreeTiles(),
              "the battle's bytes past the records must lie in frame 21's last tile and frame 22's first two");
static_assert(byteOfTheRecordForNoRecord(0).tile == kFrame21Tile7 &&
                  byteOfTheRecordForNoRecord(1).tile == kFrame22Tile0 &&
                  byteOfTheRecordForNoRecord(game::kRecordBytes - 1).tile == kFrame22Tile1,
              "the record for no record must begin in frame 21's last tile and end in frame 22's second");

// The byte of the three tiles at `place`, to read or to write as `Tiles` is const or not.
template <typename Tiles>
auto& byteAt(Tiles& tiles, SheetByte place) {
    assert(inTheThreeTiles(place) && "not a byte of the three tiles");
    if (place.tile == kFrame21Tile7) {
        return tiles.frame21Tile7[place.byte];
    }
    return place.tile == kFrame22Tile0 ? tiles.frame22Tile0[place.byte] : tiles.frame22Tile1[place.byte];
}

// --- the Clear look --------------------------------------------------------------------------------

// A tile's second pair of bit planes begins halfway through it, and each pair holds its two planes'
// bytes side by side, a row after a row (assets/tile_planes.h).
constexpr std::size_t kSecondPlanePair = kTileBytes / 2;
constexpr std::size_t kBytesToARowOfAPair = 2;

}  // namespace

FirstSlotSheetTiles sheetTilesTheBattleWrites(const CharacterBattleSheets& sheets, CharacterGfxId graphics) {
    FirstSlotSheetTiles tiles;
    if (!sheets.valid()) {
        return tiles;
    }
    const auto lay = [&](TileBytes& tile, std::size_t frame, std::size_t tileOfFrame) {
        const SheetTile shown = characterFrameTiles(static_cast<int>(frame))[tileOfFrame];
        // A frame's tile that names no sheet tile is laid as zeros (LoadCharGfx :8547-8555).
        if (shown.isBlank()) {
            return;
        }
        const std::span<const std::uint8_t, kTileBytes> stored = sheets.tileBytes(graphics, shown);
        std::copy(stored.begin(), stored.end(), tile.begin());
    };
    lay(tiles.frame21Tile7, kFrameOfTheFirstTile, kLastTileOfAFrame);
    lay(tiles.frame22Tile0, kFrameOfTheOtherTwo, 0);
    lay(tiles.frame22Tile1, kFrameOfTheOtherTwo, 1);
    return tiles;
}

// btlgfx _c13106 :6920-6933.
void clearLookRewrite(std::span<std::uint8_t, kTileBytes> tile) {
    for (std::size_t row = 0; row < static_cast<std::size_t>(assets::kTilePx); ++row) {
        std::uint8_t& first = tile[kBytesToARowOfAPair * row];
        std::uint8_t& second = tile[kBytesToARowOfAPair * row + 1];
        std::uint8_t& third = tile[kSecondPlanePair + kBytesToARowOfAPair * row];
        std::uint8_t& fourth = tile[kSecondPlanePair + kBytesToARowOfAPair * row + 1];
        first = static_cast<std::uint8_t>(first & ~(second | third | fourth));
        second = 0;
        third = 0;
        fourth = 0;
    }
}

void clearLookRewrite(FirstSlotSheetTiles& tiles) {
    clearLookRewrite(std::span<std::uint8_t, kTileBytes>{tiles.frame21Tile7});
    clearLookRewrite(std::span<std::uint8_t, kTileBytes>{tiles.frame22Tile0});
    clearLookRewrite(std::span<std::uint8_t, kTileBytes>{tiles.frame22Tile1});
}

PastTheRecords pastTheRecordsIn(const FirstSlotSheetTiles& tiles) {
    std::array<std::uint8_t, game::kRecordBytes> record{};
    for (std::size_t place = 0; place < record.size(); ++place) {
        record[place] = byteAt(tiles, byteOfTheRecordForNoRecord(place));
    }
    return PastTheRecords{
        .recordForNoRecord = game::recordFromBytes(record),
        .weaponBelowTheFirst = static_cast<ItemId>(byteAt(tiles, byteBelowTheFirst(game::RecordByte::Weapon))),
        .maxHpHighByteBelowTheFirst = byteAt(tiles, byteBelowTheFirst(game::RecordByte::MaxHpHighByte)),
        .maxMpHighByteBelowTheFirst = byteAt(tiles, byteBelowTheFirst(game::RecordByte::MaxMpHighByte)),
    };
}

void writePastTheRecordsInto(FirstSlotSheetTiles& tiles, const PastTheRecords& past) {
    const std::array<std::uint8_t, game::kRecordBytes> record = game::recordBytes(past.recordForNoRecord);
    for (std::size_t place = 0; place < record.size(); ++place) {
        byteAt(tiles, byteOfTheRecordForNoRecord(place)) = record[place];
    }
    byteAt(tiles, byteBelowTheFirst(game::RecordByte::Weapon)) = static_cast<std::uint8_t>(past.weaponBelowTheFirst);
    byteAt(tiles, byteBelowTheFirst(game::RecordByte::MaxHpHighByte)) = past.maxHpHighByteBelowTheFirst;
    byteAt(tiles, byteBelowTheFirst(game::RecordByte::MaxMpHighByte)) = past.maxMpHighByteBelowTheFirst;
}

}  // namespace ostinato::battle
