// A battle's start refreshes each seated member through the place its record index reaches, and loads a member
// no record holds through the record past the party's records. Every expectation names the line of
// battle/battle_main.asm it is read from, and the values the cartridge was measured to hold.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>

#include "battle/battle_inventory.h"
#include "battle/party_setup.h"
#include "battle/past_the_records.h"
#include "battle/record_index.h"
#include "data/character.h"
#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/esper_id.h"
#include "ostinato/game_version.h"
#include "ostinato/item_id.h"
#include "ostinato/max_boost.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"
#include "party_test_support.h"

namespace ostinato::test {
namespace {

using battle::BattlerSlot;
using battle::BattleState;
using battle::RecordBelowTheFirst;
using battle::RecordIndex;

const BattlerSlot kSecond = BattlerSlot::character(1);

// The item id inventory slot `slot` holds, as a byte.
std::uint8_t itemIdByte(const BattleState& state, std::size_t slot) {
    return static_cast<std::uint8_t>(state.party.inventory[slot].item);
}

// --- the record below the first -----------------------------------------------------------------------

TEST(RecordBelowTheFirst, AtTheStartItIsTheFieldsFrameAndTheStartsCalls) {
    // Measured at the first fight's entry (z-level 2): $15DB AC; $15EF 25; $15F5-$15F8 00 25 61 C1;
    // $15FB-$15FF 00 00 25 15 01. The status is $27 at z-level 0 and $A5 from 128 (field/battle.asm:75).
    struct Level {
        std::uint8_t zLevel;
        std::uint8_t status;
    };
    for (const Level level : {Level{.zLevel = 0, .status = 0x27}, Level{.zLevel = 2, .status = 0x25},
                              Level{.zLevel = 128, .status = 0xA5}}) {
        const RecordBelowTheFirst below = battle::recordBelowTheFirstAtTheStart(0xAC, level.zLevel, GameVersion::US_1_1);
        EXPECT_EQ(below.actor, 0xAC);
        EXPECT_EQ(below.vigor, 0x00);
        EXPECT_EQ(below.speed, level.status) << int{level.zLevel};
        EXPECT_EQ(below.stamina, 0x61);
        EXPECT_EQ(below.magicPower, 0xC1);
        EXPECT_EQ(below.status1, 0x25);
        EXPECT_EQ(static_cast<std::uint8_t>(below.shield), 0x00);
        EXPECT_EQ(static_cast<std::uint8_t>(below.helmet), 0x00);
        EXPECT_EQ(static_cast<std::uint8_t>(below.armor), level.status) << int{level.zLevel};
        EXPECT_EQ(static_cast<std::uint8_t>(below.relic1), 0x15);
        EXPECT_EQ(static_cast<std::uint8_t>(below.relic2), 0x01);
    }
}

TEST(RecordBelowTheFirst, TheJapaneseCartridgesCallSitesHaveNoKnownPlaceSoItsStartThrows) {
    // The call sites are placed on the English cartridges only (data/rom_regions.h).
    EXPECT_THROW(static_cast<void>(battle::recordBelowTheFirstAtTheStart(0, 0, GameVersion::JP_1_0)),
                 std::runtime_error);
}

TEST(RecordBelowTheFirst, ASeatWhoseIndexIsNoneIsRefreshedThroughItAndItsBoostsWrittenPastTheRecords) {
    // The Vargas setup seats Sabin with his own sprite; with no record for him the index is none, and InitChars
    // refreshes him through the record below the first (UpdateEquip :2305-2362). Measured at the first fight's
    // entry: the weapon $7F:15FA A0 and both maxima's high bytes 90, written 10.
    BattleState state = battleWithParty({CharacterPropId::EDGAR});
    state.pastTheRecords.weaponBelowTheFirst = ItemId::NUTKIN_SUIT;
    state.pastTheRecords.maxHpHighByteBelowTheFirst = 0x90;
    state.pastTheRecords.maxMpHighByteBelowTheFirst = 0x90;
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::VARGAS});
    ASSERT_EQ(state.at(kSecond).recordIndex, RecordIndex::none());
    battle::loadParty(state, fromSetup, {}, battle::recordBelowTheFirstAtTheStart(0xAC, 2, GameVersion::US_1_1));
    EXPECT_EQ(state.pastTheRecords.maxHpHighByteBelowTheFirst, 0x10);
    EXPECT_EQ(state.pastTheRecords.maxMpHighByteBelowTheFirst, 0x10);
}

TEST(RecordBelowTheFirst, ItsStatsAndItsActorsPropertiesGiveTheSeatsBattleStats) {
    // UpdateEquip :2311-2339 takes battle power, defense, evade and the run factor from the actor's properties
    // and the four stats from the record; the battle's vigor is twice the record's (UpdateEquipBattle
    // :2752-2757).
    BattleState state = battleWithParty({CharacterPropId::EDGAR});
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::VARGAS});
    RecordBelowTheFirst below = battle::recordBelowTheFirstAtTheStart(0x05, 2, GameVersion::US_1_1);
    below.relic1 = ItemId::EMPTY;
    below.relic2 = ItemId::EMPTY;
    below.armor = ItemId::EMPTY;
    below.helmet = ItemId::EMPTY;
    below.shield = ItemId::EMPTY;
    state.pastTheRecords.weaponBelowTheFirst = ItemId::EMPTY;
    battle::loadParty(state, fromSetup, {}, below);
    const battle::Battler& sabin = state.at(kSecond);
    EXPECT_EQ(sabin.vigor, 0);                // the high byte of the start's call's return, 00, doubled
    EXPECT_EQ(sabin.speed, 0x25);             // the battle's status
    EXPECT_EQ(sabin.stamina, 0x61);
    EXPECT_EQ(sabin.magicPower, 0xC1);
    EXPECT_EQ(sabin.defense, getCharacterBaseStats(static_cast<CharacterPropId>(0x05)).defense);
}

// --- a run of the inventory's item ids ------------------------------------------------------------------

TEST(InventoryItemIdsFrom, KefkasRefreshTurnsTwoEmptySlotsIntoMagicalBrushes) {
    // Kefka at the Imperial camp, whom no record holds, is refreshed through inventory slots 160-196
    // (UpdateEquip :2305-2310 with the index $15); it rewrites slots 172 and 176, the maxima's high bytes, with
    // the low six bits kept (:2349-2362). Measured with the first fight's inventory: FF → 3F at both.
    BattleState state = battleWithParty({CharacterPropId::SABIN});
    state.party.inventory.fill({.item = ItemId::EMPTY, .quantity = 0});
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    ASSERT_EQ(state.at(kSecond).recordIndex, RecordIndex::ofSetupGraphics(CharacterGfxId::KEFKA));
    battle::loadParty(state, fromSetup, {});
    EXPECT_EQ(state.party.inventory[172].item, ItemId::MAGICAL_BRSH);
    EXPECT_EQ(state.party.inventory[176].item, ItemId::MAGICAL_BRSH);
    EXPECT_EQ(state.party.inventory[172].quantity, 0);
    EXPECT_EQ(state.party.inventory[176].quantity, 0);

    // InitInventory (:13935-13941) runs after the refresh: the battle's list carries the brushes.
    battle::loadBattleInventory(state);
    EXPECT_EQ(state.inventory.items[172].item, ItemId::MAGICAL_BRSH);
    EXPECT_EQ(state.inventory.items[176].item, ItemId::MAGICAL_BRSH);
}

TEST(InventoryItemIdsFrom, TheRelicsInTheRunGiveTheBoostItsTwoItemIdsKeep) {
    // Measured with a Muscle Belt and a Crystal Orb in record 21's relic places (slots 195 and 196): C5 → 85
    // and 45 → 85, a 50% boost in both.
    BattleState state = battleWithParty({CharacterPropId::SABIN});
    state.party.inventory.fill({.item = ItemId::EMPTY, .quantity = 0});
    state.party.inventory[172] = {.item = ItemId::BLIZZARD_ORB, .quantity = 3};
    state.party.inventory[176] = {.item = ItemId::FULL_MOON, .quantity = 7};
    state.party.inventory[195].item = ItemId::MUSCLE_BELT;
    state.party.inventory[196].item = ItemId::CRYSTAL_ORB;
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    battle::loadParty(state, fromSetup, {});
    EXPECT_EQ(itemIdByte(state, 172), 0x85);
    EXPECT_EQ(itemIdByte(state, 176), 0x85);
    EXPECT_EQ(state.party.inventory[172].quantity, 3);
    EXPECT_EQ(state.party.inventory[176].quantity, 7);
}

TEST(InventoryItemIdsFrom, GestahlsGraphicsReachSlots197OnAndRewrite209And213) {
    // The Kefka and Gestahl setup seats Locke with Gestahl's graphics; with no record for Locke he is
    // refreshed through slots 197-233 (index $16). Measured: slots 209 and 213 FF → 3F.
    BattleState state = battleWithParty({CharacterPropId::EDGAR});
    state.party.inventory.fill({.item = ItemId::EMPTY, .quantity = 0});
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_GESTAHL});
    ASSERT_EQ(state.at(kSecond).actor, CharacterPropId::LOCKE);
    ASSERT_EQ(state.at(kSecond).recordIndex, RecordIndex::ofSetupGraphics(CharacterGfxId::GESTAHL));
    battle::loadParty(state, fromSetup, {});
    EXPECT_EQ(state.party.inventory[209].item, ItemId::MAGICAL_BRSH);
    EXPECT_EQ(state.party.inventory[213].item, ItemId::MAGICAL_BRSH);
    EXPECT_EQ(state.party.inventory[172].item, ItemId::EMPTY);
}

// --- a party record no one holds ------------------------------------------------------------------------

TEST(CharacterRecordAt, CyanWithNoRecordIsRefreshedThroughRecordTwoWhateverItHolds) {
    // Cyan's setup gives the graphics byte $02: with no record for Cyan, InitChars refreshes him through record
    // 2, Cyan's place, which the first fight's state holds empty (actor FF, the rest 0); the refresh writes
    // that record's boosts (:2349-2362).
    BattleState state = battleWithParty({CharacterPropId::SABIN});
    game::CharacterRecord& place = state.party.characters[2];
    place = game::CharacterRecord{};
    place.actor = static_cast<CharacterPropId>(0xFF);
    place.maxHpBoost = MaxBoost::Plus50Percent;
    place.weapon = ItemId::EMPTY;
    place.relic1 = ItemId::CRYSTAL_ORB;
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::CYAN_IMP_CAMP_1});
    const BattlerSlot cyan = BattlerSlot::character(1);
    ASSERT_EQ(state.at(cyan).actor, CharacterPropId::CYAN);
    ASSERT_EQ(state.at(cyan).recordIndex, RecordIndex::ofRecord(2));
    ASSERT_EQ(state.at(cyan).record, std::nullopt);
    battle::loadParty(state, fromSetup, {});
    EXPECT_EQ(state.party.characters[2].maxHpBoost, MaxBoost::None);
    EXPECT_EQ(state.party.characters[2].maxMpBoost, MaxBoost::Plus50Percent);
}

// --- the loads of a seat no record holds ----------------------------------------------------------------

TEST(RecordForNoRecord, ASeatNoRecordHoldsLoadsItsHpMpLevelCommandsAndEsperFromIt) {
    // LoadCharProp :6605-6621, InitCmdList :13701-13711 and ValidateSpellList :14217-14218 read through the
    // record offset, which for a seat no record holds is the fill's $FFFF: the record past the records.
    // CalcMaxHPMP (:6669-6712) raises the maxima by that record's own boosts.
    BattleState state = battleWithParty({CharacterPropId::EDGAR});
    game::CharacterRecord& past = state.pastTheRecords.recordForNoRecord;
    past.hp = 321;
    past.maxHp = 400;
    past.maxHpBoost = MaxBoost::Plus25Percent;
    past.mp = 12;
    past.maxMp = 40;
    past.maxMpBoost = MaxBoost::None;
    past.level = 17;
    past.commands = {BattleCommandId::FIGHT, BattleCommandId::ITEM, BattleCommandId::NONE, BattleCommandId::NONE};
    past.esper = EquippedEsper::of(EsperId::SHIVA);
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::VARGAS});
    battle::loadParty(state, fromSetup, {});
    const battle::Battler& sabin = state.at(kSecond);
    EXPECT_EQ(sabin.maxHp, 500);
    EXPECT_EQ(sabin.level, 17);
    EXPECT_EQ(sabin.hp, sabin.maxHp);  // the setup joins him at full strength (:6622-6631)
    EXPECT_EQ(sabin.commands[0].command, BattleCommandId::FIGHT);
    EXPECT_EQ(sabin.commands[1].command, BattleCommandId::ITEM);
    EXPECT_EQ(sabin.spells.esper, EsperId::SHIVA);
}

TEST(RecordForNoRecord, ASeatASetupJoinsWritesItsKeptStatusesBackIntoIt) {
    // :6629-6631 keeps Blind, Poison, Magitek and Imp of the record's first status byte, through the record
    // offset: the record past the records for a seat no record holds.
    BattleState state = battleWithParty({CharacterPropId::EDGAR});
    state.pastTheRecords.recordForNoRecord.status =
        StatusSet::of(StatusId::BLIND, StatusId::ZOMBIE, StatusId::POISON, StatusId::PETRIFY);
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::VARGAS});
    battle::loadParty(state, fromSetup, {});
    EXPECT_EQ(state.pastTheRecords.recordForNoRecord.status, StatusSet::of(StatusId::BLIND, StatusId::POISON));
}

}  // namespace
}  // namespace ostinato::test
