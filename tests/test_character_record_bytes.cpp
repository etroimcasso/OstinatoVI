// A character record as the bytes the game keeps it in: every field at its place among the 37, the boosts in
// the top two bits of the maxima, and the way there and back. The places are the game's own layout of a
// record, $1600-$1624 for the first (the upstream notes' field-ram.txt:885-927).

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>

#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/item_id.h"
#include "ostinato/max_boost.h"

namespace ostinato::test {
namespace {

game::CharacterRecord aRecordWithEveryFieldSet() {
    game::CharacterRecord record;
    record.actor = CharacterPropId::LOCKE;
    record.graphics = CharacterGfxId::CELES;
    record.name = {0x8B, 0x8E, 0x82, 0x8A, 0x84, 0xFF};
    record.level = 37;
    record.hp = 0x1234;
    record.maxHp = 0x2345;
    record.mp = 0x0156;
    record.maxMp = 0x0387;
    record.maxHpBoost = MaxBoost::Plus50Percent;
    record.maxMpBoost = MaxBoost::Plus12Point5Percent;
    record.experience = 0xABCDEF;
    record.status.bytes = {0x81, 0x00, 0x00, 0x42};
    record.commands = {BattleCommandId::FIGHT, BattleCommandId::STEAL, BattleCommandId::X_MAGIC,
                       BattleCommandId::NONE};
    record.vigor = 31;
    record.speed = 32;
    record.stamina = 33;
    record.magicPower = 34;
    record.esper = EquippedEsper::fromByte(5);
    record.weapon = static_cast<ItemId>(0x11);
    record.shield = static_cast<ItemId>(0x5A);
    record.helmet = static_cast<ItemId>(0x62);
    record.armor = static_cast<ItemId>(0x84);
    record.relic1 = static_cast<ItemId>(0xB0);
    record.relic2 = static_cast<ItemId>(0xD1);
    return record;
}

TEST(CharacterRecordBytes, EveryFieldLiesAtItsPlace) {
    const std::array<std::uint8_t, game::kRecordBytes> bytes = game::recordBytes(aRecordWithEveryFieldSet());
    EXPECT_EQ(bytes[0], 0x01);  // $1600, the actor
    EXPECT_EQ(bytes[1], 0x06);  // $1601, the graphics
    const std::array<std::uint8_t, 6> name{0x8B, 0x8E, 0x82, 0x8A, 0x84, 0xFF};
    for (std::size_t letter = 0; letter < name.size(); ++letter) {
        EXPECT_EQ(bytes[2 + letter], name[letter]) << letter;  // $1602-$1607
    }
    EXPECT_EQ(bytes[8], 37);  // $1608, the level
    EXPECT_EQ(bytes[9], 0x34);  // $1609, HP, low byte first
    EXPECT_EQ(bytes[10], 0x12);
    EXPECT_EQ(bytes[13], 0x56);  // $160D, MP
    EXPECT_EQ(bytes[14], 0x01);
    EXPECT_EQ(bytes[17], 0xEF);  // $1611, the experience, three bytes
    EXPECT_EQ(bytes[18], 0xCD);
    EXPECT_EQ(bytes[19], 0xAB);
    EXPECT_EQ(bytes[20], 0x81);  // $1614, the first status byte
    EXPECT_EQ(bytes[21], 0x42);  // $1615, the fourth
    EXPECT_EQ(bytes[22], 0x00);  // $1616-$1619, the commands
    EXPECT_EQ(bytes[23], 0x05);
    EXPECT_EQ(bytes[24], 0x17);
    EXPECT_EQ(bytes[25], 0xFF);
    EXPECT_EQ(bytes[26], 31);  // $161A-$161D, vigor, speed, stamina, magic power
    EXPECT_EQ(bytes[27], 32);
    EXPECT_EQ(bytes[28], 33);
    EXPECT_EQ(bytes[29], 34);
    EXPECT_EQ(bytes[30], 5);  // $161E, the esper
    EXPECT_EQ(bytes[31], 0x11);  // $161F-$1624, weapon, shield, helmet, armor and the two relics
    EXPECT_EQ(bytes[32], 0x5A);
    EXPECT_EQ(bytes[33], 0x62);
    EXPECT_EQ(bytes[34], 0x84);
    EXPECT_EQ(bytes[35], 0xB0);
    EXPECT_EQ(bytes[36], 0xD1);
}

TEST(CharacterRecordBytes, TheMaximaKeepTheirBoostInTheirTopTwoBits) {
    // $160B and $160F, `bbhhhhhh hhhhhhhh`: fourteen bits of maximum under two of boost, which the battle
    // reads as 0 none, 1 a quarter more, 2 half more, 3 an eighth more (CalcMaxHPMP battle_main.asm:6669-6712).
    const std::array<std::uint8_t, game::kRecordBytes> bytes = game::recordBytes(aRecordWithEveryFieldSet());
    EXPECT_EQ(bytes[11], 0x45);
    EXPECT_EQ(bytes[12], 0x23 | 0x80);  // half more
    EXPECT_EQ(bytes[15], 0x87);
    EXPECT_EQ(bytes[16], 0x03 | 0xC0);  // an eighth more

    game::CharacterRecord record = aRecordWithEveryFieldSet();
    record.maxHpBoost = MaxBoost::Plus25Percent;
    record.maxMpBoost = MaxBoost::None;
    const std::array<std::uint8_t, game::kRecordBytes> other = game::recordBytes(record);
    EXPECT_EQ(other[12], 0x23 | 0x40);
    EXPECT_EQ(other[16], 0x03);
}

TEST(CharacterRecordBytes, ARecordComesBackFromItsBytes) {
    const game::CharacterRecord record = aRecordWithEveryFieldSet();
    EXPECT_EQ(game::recordFromBytes(game::recordBytes(record)), record);
}

TEST(CharacterRecordBytes, EveryByteHasAFieldSoBytesComeBackFromTheirRecord) {
    // Thirty-seven different bytes, each bit set somewhere among them.
    std::array<std::uint8_t, game::kRecordBytes> bytes{};
    for (std::size_t place = 0; place < bytes.size(); ++place) {
        bytes[place] = static_cast<std::uint8_t>(0x13 + place * 7);
    }
    EXPECT_EQ(game::recordBytes(game::recordFromBytes(bytes)), bytes);
    bytes.fill(0xFF);
    EXPECT_EQ(game::recordBytes(game::recordFromBytes(bytes)), bytes);
    bytes.fill(0x00);
    EXPECT_EQ(game::recordBytes(game::recordFromBytes(bytes)), bytes);
}

}  // namespace
}  // namespace ostinato::test
