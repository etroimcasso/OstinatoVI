// The three tiles of the first party member's sheet that a battle writes into: where each of the bytes the
// battle keeps past the party's records lies in them, what a load of the sheet lays, the Clear look's
// redraw, the way from the battle's bytes to the tiles and back, and the member's sheet drawn with them. Each expectation is the rule in btlgfx/btlgfx_main.asm, cited by
// line. The hand-written tests need no cartridge; the last reads every party member's sheet from one.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "assets/cartridge.h"
#include "assets/tile_planes.h"
#include "battle/first_slot_sheet_tiles.h"
#include "battle/past_the_records.h"
#include "data/battle_gfx_tables.h"
#include "data/character_battle_sheet.h"
#include "game/character_record.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/item_id.h"
#include "ostinato/rom_asset.h"
#include "vanilla_rom.h"

namespace ostinato::battle {
namespace {

// The sheet tile the last tile of frame 21 shows (_c2c745's row 21, :42574, its eighth word $0860).
constexpr std::size_t kSheetTileOfFrame21Tile7 = 67;

// The record for no record with a different byte at every place: byte n is $40 + n.
constexpr std::uint8_t kFirstRecordByte = 0x40;
PastTheRecords aPastWithEveryByteDifferent() {
    std::array<std::uint8_t, game::kRecordBytes> record{};
    for (std::size_t place = 0; place < record.size(); ++place) {
        record[place] = static_cast<std::uint8_t>(kFirstRecordByte + place);
    }
    return PastTheRecords{.recordForNoRecord = game::recordFromBytes(record),
                          .weaponBelowTheFirst = static_cast<ItemId>(0xA7),
                          .maxHpHighByteBelowTheFirst = 0xB1,
                          .maxMpHighByteBelowTheFirst = 0xC2,
                          .upperPlanesOfTheEquipmentRows = {0xD1, 0xD2, 0xD3, 0xD4}};
}

// Sprite sheets holding one sheet, `graphics`', whose tile 67 is bytes counting up from `firstTileByte` and
// whose every other byte is $99.
std::vector<std::uint8_t> spriteSheetsWithTile67(CharacterGfxId graphics, std::uint8_t firstTileByte) {
    const SheetPlace place = characterSheet(graphics);
    std::vector<std::uint8_t> spriteSheets(place.offset + (kSheetTileOfFrame21Tile7 + 1) * kTileBytes, 0x99);
    for (std::size_t byte = 0; byte < kTileBytes; ++byte) {
        spriteSheets[place.offset + kSheetTileOfFrame21Tile7 * kTileBytes + byte] =
            static_cast<std::uint8_t>(firstTileByte + byte);
    }
    return spriteSheets;
}

FirstSlotSheetTiles tilesFilledWith(std::uint8_t byte) {
    FirstSlotSheetTiles tiles;
    tiles.frame21Tile7.fill(byte);
    tiles.frame22Tile0.fill(byte);
    tiles.frame22Tile1.fill(byte);
    return tiles;
}

// --- the placement ----------------------------------------------------------------------------------

TEST(FirstSlotSheetTiles, EachOfTheBattlesBytesLiesAtItsPlace) {
    // The first slot's sheet is the bank's first 8192 bytes (_c2e422 :45253-45255) and the party's records
    // begin $1600 into the bank, so the sheet's tile 175 is $15E0-$15FF, tile 176 $1600-$161F and tile 177
    // $1620-$163F: frame 21's last tile and frame 22's first two (LoadCharGfx lays a frame's eight tiles in a
    // row, :8540-8562).
    constexpr std::uint8_t kUntouched = 0xEE;
    FirstSlotSheetTiles tiles = tilesFilledWith(kUntouched);
    writePastTheRecordsInto(tiles, aPastWithEveryByteDifferent());

    // The record below the first begins a record before $1600, at $15DB: its maximum HP's high byte is
    // $15E7, its maximum MP's $15EB and its weapon $15FA.
    EXPECT_EQ(tiles.frame21Tile7[7], 0xB1);
    EXPECT_EQ(tiles.frame21Tile7[11], 0xC2);
    EXPECT_EQ(tiles.frame21Tile7[26], 0xA7);
    // The record for no record begins at $15FF: its actor is the tile's last byte.
    EXPECT_EQ(tiles.frame21Tile7[31], kFirstRecordByte);
    for (std::size_t place = 1; place <= 32; ++place) {
        EXPECT_EQ(tiles.frame22Tile0[place - 1], kFirstRecordByte + place) << place;
    }
    for (std::size_t place = 33; place <= 36; ++place) {
        EXPECT_EQ(tiles.frame22Tile1[place - 33], kFirstRecordByte + place) << place;
    }

    // Forty-four bytes, and no other, are written: the forty the battle reads and writes, and the four
    // upper-plane bytes of the second tile's first two rows.
    const auto written = [&](const TileBytes& tile) {
        return static_cast<int>(tile.size() - std::count(tile.begin(), tile.end(), kUntouched));
    };
    EXPECT_EQ(written(tiles.frame21Tile7), 4);
    EXPECT_EQ(written(tiles.frame22Tile0), 32);
    EXPECT_EQ(written(tiles.frame22Tile1), 8);
}

TEST(FirstSlotSheetTiles, TheUpperPlanesOfTheEquipmentRowsAreTheSecondTilesBytesSixteenToNineteen) {
    // Tile 177 is $7F:1620-$7F:163F. Its rows 0 and 1 are the record for no record's helmet, armor and two
    // relics in their lower planes ($1620-$1623) and $7F:1630-$7F:1633 in their upper planes: a row's lower
    // planes are the tile's bytes 2r and 2r + 1 and its upper planes bytes 16 + 2r and 17 + 2r (_c13106
    // :6920-6930).
    FirstSlotSheetTiles tiles;
    PastTheRecords past;
    past.upperPlanesOfTheEquipmentRows = {0xD1, 0xD2, 0xD3, 0xD4};
    writePastTheRecordsInto(tiles, past);
    EXPECT_EQ(tiles.frame22Tile1[16], 0xD1);
    EXPECT_EQ(tiles.frame22Tile1[17], 0xD2);
    EXPECT_EQ(tiles.frame22Tile1[18], 0xD3);
    EXPECT_EQ(tiles.frame22Tile1[19], 0xD4);

    tiles.frame22Tile1[16] = 0x0A;
    tiles.frame22Tile1[19] = 0x0B;
    EXPECT_EQ(pastTheRecordsIn(tiles).upperPlanesOfTheEquipmentRows,
              (std::array<std::uint8_t, kUpperPlaneBytesOfTheEquipmentRows>{0x0A, 0xD2, 0xD3, 0x0B}));
}

TEST(FirstSlotSheetTiles, TheBattlesBytesComeBackOutOfTheTiles) {
    const PastTheRecords past = aPastWithEveryByteDifferent();
    FirstSlotSheetTiles tiles = tilesFilledWith(0xEE);
    writePastTheRecordsInto(tiles, past);
    EXPECT_EQ(pastTheRecordsIn(tiles), past);

    // Tiles of zeros hold what a console just switched on holds past the records.
    EXPECT_EQ(pastTheRecordsIn(FirstSlotSheetTiles{}), PastTheRecords{});
}

// --- a load -----------------------------------------------------------------------------------------

TEST(FirstSlotSheetTiles, ALoadLaysTheSheetsTileAndTwoTilesOfZeros) {
    // LoadCharGfx :8540-8562 through _c2c745's rows 21 and 22 (:42574-42575): frame 21's last tile is the
    // sheet's tile 67, and frame 22's first two name no tile and are zeroed (:8547-8555).
    constexpr std::uint8_t kFirstTileByte = 0xA0;
    const std::vector<std::uint8_t> spriteSheets = spriteSheetsWithTile67(CharacterGfxId::LOCKE, kFirstTileByte);
    const std::vector<std::uint8_t> palettes(32, 0);
    const CharacterBattleSheets sheets{spriteSheets, palettes};

    const FirstSlotSheetTiles tiles = sheetTilesTheBattleWrites(sheets, CharacterGfxId::LOCKE);
    for (std::size_t byte = 0; byte < kTileBytes; ++byte) {
        EXPECT_EQ(tiles.frame21Tile7[byte], kFirstTileByte + byte) << byte;
    }
    EXPECT_EQ(tiles.frame22Tile0, TileBytes{});
    EXPECT_EQ(tiles.frame22Tile1, TileBytes{});

    // What the battle reads past the records after the load: tile 67's bytes 7, 11, 26 and 31, and
    // thirty-six zeros.
    const PastTheRecords left = pastTheRecordsIn(tiles);
    EXPECT_EQ(left.maxHpHighByteBelowTheFirst, kFirstTileByte + 7);
    EXPECT_EQ(left.maxMpHighByteBelowTheFirst, kFirstTileByte + 11);
    EXPECT_EQ(static_cast<std::uint8_t>(left.weaponBelowTheFirst), kFirstTileByte + 26);
    std::array<std::uint8_t, game::kRecordBytes> record{};
    record[0] = kFirstTileByte + 31;
    EXPECT_EQ(game::recordBytes(left.recordForNoRecord), record);
}

TEST(FirstSlotSheetTiles, ALoadZeroesTheUpperPlanesOfTheEquipmentRows) {
    // Frame 22's second tile names no sheet tile and is zeroed whole (LoadCharGfx :8547-8555, _c2c745's row
    // 22, :42575): what stood in its bytes 16 to 19 is gone.
    const std::vector<std::uint8_t> spriteSheets = spriteSheetsWithTile67(CharacterGfxId::LOCKE, 0xA0);
    const std::vector<std::uint8_t> palettes(32, 0);
    const CharacterBattleSheets sheets{spriteSheets, palettes};
    PastTheRecords past;
    past.upperPlanesOfTheEquipmentRows = {0x11, 0x22, 0x33, 0x44};
    FirstSlotSheetTiles tiles;
    writePastTheRecordsInto(tiles, past);
    ASSERT_EQ(pastTheRecordsIn(tiles).upperPlanesOfTheEquipmentRows, past.upperPlanesOfTheEquipmentRows);

    tiles = sheetTilesTheBattleWrites(sheets, CharacterGfxId::LOCKE);
    EXPECT_EQ(pastTheRecordsIn(tiles).upperPlanesOfTheEquipmentRows,
              (std::array<std::uint8_t, kUpperPlaneBytesOfTheEquipmentRows>{}));
}

TEST(FirstSlotSheetTiles, WithNoSheetsALoadLaysTilesOfZeros) {
    EXPECT_EQ(sheetTilesTheBattleWrites(CharacterBattleSheets{}, CharacterGfxId::TERRA), FirstSlotSheetTiles{});
}

// --- the Clear look ---------------------------------------------------------------------------------

TEST(FirstSlotSheetTiles, TheClearLookKeepsColorOneAndBlanksEveryOtherPixel) {
    // _c13106 :6920-6933: each row's first byte keeps the bits clear in the row's other three planes, and
    // those three are zeroed. A tile's planes 0 and 1 are its first sixteen bytes, row by row, and planes 2
    // and 3 its last sixteen.
    TileBytes tile{};
    // Row 0, left to right, pixels of colors 1, 3, 0, 5, 9, 1, 15, 2.
    tile[0] = 0xDE;   // plane 0: 1101 1110
    tile[1] = 0x43;   // plane 1: 0100 0011
    tile[16] = 0x12;  // plane 2: 0001 0010
    tile[17] = 0x0A;  // plane 3: 0000 1010
    // Row 5, eight pixels of color 1; row 7, eight of color 14.
    tile[10] = 0xFF;
    tile[15] = 0xFF;
    tile[30] = 0xFF;
    tile[31] = 0xFF;

    clearLookRewrite(tile);

    TileBytes expected{};
    expected[0] = 0x84;  // the first and sixth pixels, the two of color 1
    expected[10] = 0xFF;
    EXPECT_EQ(tile, expected);
}

TEST(FirstSlotSheetTiles, TheClearLookRedrawsWhatTheBattleWroteWithTheTiles) {
    // The rewrite runs over the whole sheet as it stands (:6919, :6940-6941), the battle's bytes with it.
    FirstSlotSheetTiles tiles;
    tiles.frame21Tile7.fill(0xFF);
    tiles.frame22Tile0[0] = 0xFF;   // the record for no record's byte 1
    tiles.frame22Tile0[1] = 0x0F;   // byte 2
    tiles.frame22Tile0[16] = 0x30;  // byte 17
    tiles.frame22Tile0[17] = 0x40;  // byte 18
    tiles.frame22Tile1[0] = 0xFF;   // the helmet
    tiles.frame22Tile1[1] = 0x01;   // the armor
    tiles.frame22Tile1[2] = 0xF0;   // the first relic
    tiles.frame22Tile1[3] = 0x10;   // the second

    clearLookRewrite(tiles);

    // Bytes 7 and 11 of a tile are second-plane bytes, 26 a third-plane byte and 31 a fourth-plane byte.
    EXPECT_EQ(tiles.frame21Tile7[7], 0);
    EXPECT_EQ(tiles.frame21Tile7[11], 0);
    EXPECT_EQ(tiles.frame21Tile7[26], 0);
    EXPECT_EQ(tiles.frame21Tile7[31], 0);
    TileBytes first{};
    first[0] = 0x80;  // $FF less the bits of $0F, $30 and $40
    EXPECT_EQ(tiles.frame22Tile0, first);
    // The second tile's rows 0 and 1 read its bytes 16 to 19, zeros once a load has laid the tile.
    TileBytes second{};
    second[0] = 0xFE;
    second[2] = 0xE0;
    EXPECT_EQ(tiles.frame22Tile1, second);

    const PastTheRecords left = pastTheRecordsIn(tiles);
    EXPECT_EQ(left.maxHpHighByteBelowTheFirst, 0);
    EXPECT_EQ(left.maxMpHighByteBelowTheFirst, 0);
    EXPECT_EQ(static_cast<std::uint8_t>(left.weaponBelowTheFirst), 0);
    EXPECT_EQ(static_cast<std::uint8_t>(left.recordForNoRecord.helmet), 0xFE);
    EXPECT_EQ(static_cast<std::uint8_t>(left.recordForNoRecord.armor), 0);
    EXPECT_EQ(static_cast<std::uint8_t>(left.recordForNoRecord.relic1), 0xE0);
    EXPECT_EQ(static_cast<std::uint8_t>(left.recordForNoRecord.relic2), 0);
}

TEST(FirstSlotSheetTiles, TheSecondTilesRedrawReadsItsOwnThirdAndFourthPlanes) {
    // :6920-6922: row 0 reads the tile's bytes 1, 16 and 17, row 1 its bytes 3, 18 and 19.
    FirstSlotSheetTiles tiles;
    tiles.frame22Tile1[0] = 0xFF;
    tiles.frame22Tile1[2] = 0xFF;
    tiles.frame22Tile1[16] = 0x80;
    tiles.frame22Tile1[19] = 0x01;
    clearLookRewrite(tiles);
    EXPECT_EQ(tiles.frame22Tile1[0], 0x7F);
    EXPECT_EQ(tiles.frame22Tile1[2], 0xFE);
    EXPECT_EQ(tiles.frame22Tile1[16], 0);
    EXPECT_EQ(tiles.frame22Tile1[19], 0);
}

TEST(FirstSlotSheetTiles, TheClearLookTakesTheUpperPlanesOutOfTheHelmetAndTheFirstRelic) {
    // _c13106 :6920-6933 over tile 177's rows 0 and 1: the helmet keeps the bits clear in the armor and in
    // $7F:1630-$7F:1631, the first relic those clear in the second relic and in $7F:1632-$7F:1633, and the
    // armor, the second relic and the four are zeroed.
    PastTheRecords past;
    past.recordForNoRecord.helmet = static_cast<ItemId>(0xFF);
    past.recordForNoRecord.armor = static_cast<ItemId>(0x01);
    past.recordForNoRecord.relic1 = static_cast<ItemId>(0xF0);
    past.recordForNoRecord.relic2 = static_cast<ItemId>(0x10);
    past.upperPlanesOfTheEquipmentRows = {0x80, 0x04, 0x20, 0x40};
    FirstSlotSheetTiles tiles;
    writePastTheRecordsInto(tiles, past);

    clearLookRewrite(tiles);

    const PastTheRecords left = pastTheRecordsIn(tiles);
    EXPECT_EQ(static_cast<std::uint8_t>(left.recordForNoRecord.helmet), 0xFF & ~(0x01 | 0x80 | 0x04));
    EXPECT_EQ(static_cast<std::uint8_t>(left.recordForNoRecord.armor), 0);
    EXPECT_EQ(static_cast<std::uint8_t>(left.recordForNoRecord.relic1), 0xF0 & ~(0x10 | 0x20 | 0x40));
    EXPECT_EQ(static_cast<std::uint8_t>(left.recordForNoRecord.relic2), 0);
    EXPECT_EQ(left.upperPlanesOfTheEquipmentRows, (std::array<std::uint8_t, kUpperPlaneBytesOfTheEquipmentRows>{}));
}

// --- the picture ------------------------------------------------------------------------------------

// The pixels `bytes` decode to, as an 8 x 8 image.
text::IndexedImage tilePixels(const TileBytes& bytes) {
    text::IndexedImage image = assets::blankImage(assets::kTilePx, assets::kTilePx);
    assets::drawTile(image, bytes, assets::TileDepth::FourPlanes, 0, 0);
    return image;
}

// Whether the 8 x 8 square at (x, y) of `image` is `tile`.
bool showsTile(const text::IndexedImage& image, int x, int y, const text::IndexedImage& tile) {
    for (int row = 0; row < assets::kTilePx; ++row) {
        for (int column = 0; column < assets::kTilePx; ++column) {
            if (image.at(x + column, y + row) != tile.at(column, row)) {
                return false;
            }
        }
    }
    return true;
}

// _c13106's rule over the decoded picture: color 1 stays and every other color is 0, on both of the
// member's sheets.
TEST(FirstSlotSheetTiles, UnderTheClearLookOnlyColorOneStays) {
    CharacterBattleSheet sheet;
    sheet.standing = assets::blankImage(4, 1);
    sheet.standing.pixels = {0, 1, 3, 15};
    sheet.fallen = assets::blankImage(2, 1);
    sheet.fallen.pixels = {1, 7};
    const CharacterBattleSheet clear = underTheClearLook(sheet);
    EXPECT_EQ(clear.standing.pixels, (std::vector<std::uint8_t>{0, 1, 0, 0}));
    EXPECT_EQ(clear.fallen.pixels, (std::vector<std::uint8_t>{1, 0}));
}

// The first member's sheet carries the three tiles where the frames show them: the last tile of frame 21
// at x 8, y 32 × 21 + 24, and the first two of frame 22 at x 0 and 8, y 32 × 22, the row a standing frame
// otherwise leaves blank. Every other pixel is the sheet's own.
TEST(FirstSlotSheetTiles, TheFirstMembersSheetShowsTheThreeTilesInTheirFrames) {
    const SheetPlace place = characterSheet(CharacterGfxId::LOCKE);
    std::vector<std::uint8_t> spriteSheets(place.offset + 0x10000);
    for (std::size_t at = 0; at < spriteSheets.size(); ++at) {
        spriteSheets[at] = static_cast<std::uint8_t>(at * 7);
    }
    const std::vector<std::uint8_t> palettes(32, 0);
    const CharacterBattleSheets sheets{spriteSheets, palettes};
    FirstSlotSheetTiles tiles;
    for (std::size_t byte = 0; byte < kTileBytes; ++byte) {
        tiles.frame21Tile7[byte] = static_cast<std::uint8_t>(0x11 * byte);
        tiles.frame22Tile0[byte] = static_cast<std::uint8_t>(0xFF - byte);
        tiles.frame22Tile1[byte] = static_cast<std::uint8_t>(0x35 + 3 * byte);
    }
    const CharacterBattleSheet plain = sheets.sheet(CharacterGfxId::LOCKE);
    const CharacterBattleSheet written = sheets.sheet(CharacterGfxId::LOCKE, tiles);
    constexpr int kFrame21Top = 21 * kCharacterFrameHeightPx;
    constexpr int kFrame22Top = 22 * kCharacterFrameHeightPx;
    EXPECT_TRUE(showsTile(written.standing, 8, kFrame21Top + 24, tilePixels(tiles.frame21Tile7)));
    EXPECT_TRUE(showsTile(written.standing, 0, kFrame22Top, tilePixels(tiles.frame22Tile0)));
    EXPECT_TRUE(showsTile(written.standing, 8, kFrame22Top, tilePixels(tiles.frame22Tile1)));
    EXPECT_FALSE(showsTile(plain.standing, 0, kFrame22Top, tilePixels(tiles.frame22Tile0)));
    const auto inATile = [&](int x, int y) {
        return (x >= 8 && y >= kFrame21Top + 24 && y < kFrame21Top + 32) || (y >= kFrame22Top && y < kFrame22Top + 8);
    };
    int differing = 0;
    for (int y = 0; y < written.standing.height; ++y) {
        for (int x = 0; x < written.standing.width; ++x) {
            if (!inATile(x, y) && written.standing.at(x, y) != plain.standing.at(x, y)) {
                ++differing;
            }
        }
    }
    EXPECT_EQ(differing, 0);
    EXPECT_EQ(written.fallen.pixels, plain.fallen.pixels);
}

// --- every sheet on the cartridge -------------------------------------------------------------------

class FirstSlotSheetTilesOnTheCartridge : public ::testing::Test {
protected:
    static void SetUpTestSuite() { cartridge_ = new test::IngestedCartridge{test::ingestVanilla()}; }
    static void TearDownTestSuite() {
        delete cartridge_;
        cartridge_ = nullptr;
    }

    static test::IngestedCartridge* cartridge_;
};

test::IngestedCartridge* FirstSlotSheetTilesOnTheCartridge::cartridge_ = nullptr;

TEST_F(FirstSlotSheetTilesOnTheCartridge, EveryGraphicsLoadLaysItsSheetsTile67) {
    OSTINATO_REQUIRE_CARTRIDGE(*cartridge_);
    const assets::IngestedContent& content = *cartridge_->content;
    ASSERT_TRUE(content.characterSheets.valid());
    // The same bytes by a second route: the sprite sheets read straight from the cartridge's file.
    const std::vector<std::uint8_t> spriteSheets = test::romSlice(cartridge_->image, RomAsset::MAP_SPRITE_GFX);
    ASSERT_FALSE(spriteSheets.empty());
    for (const CharacterSheetEntry& entry : characterSheets()) {
        SCOPED_TRACE(static_cast<int>(entry.graphics));
        const FirstSlotSheetTiles tiles = sheetTilesTheBattleWrites(content.characterSheets, entry.graphics);
        const std::size_t at = entry.sheet.offset + kSheetTileOfFrame21Tile7 * kTileBytes;
        ASSERT_LE(at + kTileBytes, spriteSheets.size());
        EXPECT_TRUE(std::equal(tiles.frame21Tile7.begin(), tiles.frame21Tile7.end(),
                               spriteSheets.begin() + static_cast<std::ptrdiff_t>(at)));
        EXPECT_EQ(tiles.frame22Tile0, TileBytes{});
        EXPECT_EQ(tiles.frame22Tile1, TileBytes{});
    }
}

}  // namespace
}  // namespace ostinato::battle
