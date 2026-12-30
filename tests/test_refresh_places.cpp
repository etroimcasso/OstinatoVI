// A battle's start and its loop's steps refresh each party slot through the place its record index reaches, and a
// battle loads a member no record holds through the record past the party's records. Every expectation names the
// line of battle/battle_main.asm it is read from, and the values the cartridge was measured to hold.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <vector>

#include "battle/action_executor.h"
#include "battle/battle_inventory.h"
#include "battle/party_setup.h"
#include "battle/past_the_records.h"
#include "battle/record_index.h"
#include "data/battle_commands.h"
#include "data/character.h"
#include "data/item_properties.h"
#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/esper_id.h"
#include "ostinato/game_version.h"
#include "ostinato/item_id.h"
#include "ostinato/max_boost.h"
#include "ostinato/rom_asset.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"
#include "party_test_support.h"
#include "vanilla_rom.h"

namespace ostinato::test {
namespace {

using battle::BattlerSlot;
using battle::BattleState;
using battle::RecordBelowTheFirst;
using battle::RecordIndex;
using battle::WrapUpCaller;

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

TEST(RecordBelowTheFirst, AtALoopStepItIsTheFieldsFrameAndTheLoopsCalls) {
    // Measured at the first loop step of the final battle's second, third and fourth stages (z-level 2): $15DB
    // 00, the high byte of the direct page the frame interrupt saves while the loop waits for the frame
    // (BattleNMI btlgfx_main.asm:1636); $15EF CE, the low byte of UpdateCharProp's `jsl UpdateEquip` return
    // (:5623); $15F5 00, the high byte of the loop's `jsr UpdateCharProp` return (:74); $15F6-$15F8 25 61 C1 and
    // $15FB-$15FF 00 00 25 15 01, as at the start.
    struct Level {
        std::uint8_t zLevel;
        std::uint8_t status;
    };
    for (const Level level : {Level{.zLevel = 0, .status = 0x27}, Level{.zLevel = 2, .status = 0x25},
                              Level{.zLevel = 128, .status = 0xA5}}) {
        const RecordBelowTheFirst below =
            battle::recordBelowTheFirstAtALoopStep(std::nullopt, level.zLevel, GameVersion::US_1_1);
        EXPECT_EQ(below.actor, 0x00);
        EXPECT_EQ(below.vigor, 0x00);
        EXPECT_EQ(below.speed, level.status) << int{level.zLevel};
        EXPECT_EQ(below.stamina, 0x61);
        EXPECT_EQ(below.magicPower, 0xC1);
        EXPECT_EQ(below.status1, 0xCE);
        EXPECT_EQ(static_cast<std::uint8_t>(below.shield), 0x00);
        EXPECT_EQ(static_cast<std::uint8_t>(below.helmet), 0x00);
        EXPECT_EQ(static_cast<std::uint8_t>(below.armor), level.status) << int{level.zLevel};
        EXPECT_EQ(static_cast<std::uint8_t>(below.relic1), 0x15);
        EXPECT_EQ(static_cast<std::uint8_t>(below.relic2), 0x01);
    }
}

TEST(RecordBelowTheFirst, TheJapaneseCartridgesLoopStepThrows) {
    EXPECT_THROW(static_cast<void>(battle::recordBelowTheFirstAtALoopStep(std::nullopt, 0, GameVersion::JP_1_0)),
                 std::runtime_error);
}

TEST(RecordBelowTheFirst, AtALoopStepTheActorIsWhatTheFrameLeft) {
    // $15DB holds whatever was last left there: the frame interrupt's 0 at the loop's wait (BattleNMI
    // btlgfx_main.asm:1636), or what the wait's own work wrote after it — measured once in 595 loop waits, the
    // command the clock took in, $1D (GetPlayerAction :12626-12641).
    constexpr std::uint8_t kCommandTheClockTookIn = 0x1D;
    EXPECT_EQ(battle::recordBelowTheFirstAtALoopStep(std::nullopt, 2, GameVersion::US_1_1).actor, 0x00);
    RecordBelowTheFirst handed = battle::recordBelowTheFirstAtALoopStep(kCommandTheClockTookIn, 2, GameVersion::US_1_1);
    EXPECT_EQ(handed.actor, kCommandTheClockTookIn);
    handed.actor = 0x00;
    EXPECT_EQ(handed, battle::recordBelowTheFirstAtALoopStep(std::nullopt, 2, GameVersion::US_1_1));
}

TEST(RecordBelowTheFirst, AtTheWrapUpItIsTheEndChecksCallAndItsCallersOwn) {
    // Measured at the wrap-up's refresh of an empty slot (z-level 2) on four routes: $15F5 00, the high byte of
    // the loop's `jsr CheckBattleEnd` return (:113); $15EF 73 after a win and D2 after a loss, the low byte of
    // WinBattle's and LoseBattle's `jsr _c24903` return (:15296, :15592), and C2 at either special ending, the
    // bank of UpdateCharProp's `jsl UpdateEquip` return (:5623); $15F6-$15F8 25 61 C1 and $15FB-$15FF
    // 00 00 25 15 01, as at a loop step. With nothing handed the actor is the frame interrupt's at the wrap-up's
    // waits (BattleNMI btlgfx_main.asm:1632-1633): the accumulator's high byte, 0, after a win or a loss, and
    // X's low byte, 2, at a special ending. Handed a byte, the actor is that byte.
    struct Route {
        WrapUpCaller caller;
        std::uint8_t status1;
        std::uint8_t actor;
    };
    struct Level {
        std::uint8_t zLevel;
        std::uint8_t status;
    };
    constexpr std::uint8_t kGaugeStepsReturnByte = 0x68;
    for (const Route route : {Route{.caller = WrapUpCaller::TheWin, .status1 = 0x73, .actor = 0x00},
                              Route{.caller = WrapUpCaller::TheLoss, .status1 = 0xD2, .actor = 0x00},
                              Route{.caller = WrapUpCaller::ASpecialEnding, .status1 = 0xC2, .actor = 0x02}}) {
        for (const Level level : {Level{.zLevel = 0, .status = 0x27}, Level{.zLevel = 2, .status = 0x25},
                                  Level{.zLevel = 128, .status = 0xA5}}) {
            const RecordBelowTheFirst below =
                battle::recordBelowTheFirstAtTheWrapUp(route.caller, std::nullopt, level.zLevel, GameVersion::US_1_1);
            const int caller = static_cast<int>(route.caller);
            EXPECT_EQ(below.actor, route.actor) << caller;
            EXPECT_EQ(below.vigor, 0x00) << caller;
            EXPECT_EQ(below.speed, level.status) << caller << " " << int{level.zLevel};
            EXPECT_EQ(below.stamina, 0x61) << caller;
            EXPECT_EQ(below.magicPower, 0xC1) << caller;
            EXPECT_EQ(below.status1, route.status1) << caller;
            EXPECT_EQ(static_cast<std::uint8_t>(below.shield), 0x00) << caller;
            EXPECT_EQ(static_cast<std::uint8_t>(below.helmet), 0x00) << caller;
            EXPECT_EQ(static_cast<std::uint8_t>(below.armor), level.status) << caller << " " << int{level.zLevel};
            EXPECT_EQ(static_cast<std::uint8_t>(below.relic1), 0x15) << caller;
            EXPECT_EQ(static_cast<std::uint8_t>(below.relic2), 0x01) << caller;

            RecordBelowTheFirst handed = battle::recordBelowTheFirstAtTheWrapUp(route.caller, kGaugeStepsReturnByte,
                                                                                level.zLevel, GameVersion::US_1_1);
            EXPECT_EQ(handed.actor, kGaugeStepsReturnByte) << caller;
            handed.actor = route.actor;
            EXPECT_EQ(handed, below) << caller;
        }
    }
}

TEST(RecordBelowTheFirst, TheJapaneseCartridgesWrapUpThrows) {
    for (const WrapUpCaller caller : {WrapUpCaller::TheWin, WrapUpCaller::TheLoss, WrapUpCaller::ASpecialEnding}) {
        EXPECT_THROW(static_cast<void>(battle::recordBelowTheFirstAtTheWrapUp(caller, std::nullopt, 0, GameVersion::JP_1_0)),
                     std::runtime_error)
            << static_cast<int>(caller);
    }
}

TEST(RecordBelowTheFirst, EachCallSiteOnTheCartridgeIsACallOfItsNamedRoutine) {
    // Each region is the call instruction whose return the record below the first is composed from: `jsr` ($20)
    // with the routine's address in its bank, or `jsl` ($22) with the bank after it. The addresses are the
    // listing's local labels in bank $C2 (battle/battle_main.asm), and ExecBattle's entry in bank $C0
    // (field/battle.asm:66), which the listing gives no address for, as the call-site placement finds it.
    constexpr std::uint8_t kJsr = 0x20;
    constexpr std::uint8_t kJsl = 0x22;
    struct Call {
        RomAsset site;
        std::uint8_t opcode;
        std::uint32_t target;
    };
    const std::vector<std::uint8_t> image = test::vanillaRom();
    for (const Call call : {Call{.site = RomAsset::FIELD_MAIN_EXEC_BATTLE_CALL, .opcode = kJsr, .target = 0xC0C13E},
                            Call{.site = RomAsset::EXEC_BATTLE_BATTLE_CALL, .opcode = kJsl, .target = 0xC20000},
                            Call{.site = RomAsset::BATTLE_MAIN_INIT_BATTLE_CALL, .opcode = kJsr, .target = 0xC223ED},
                            Call{.site = RomAsset::INIT_CHARS_UPDATE_EQUIP_CALL, .opcode = kJsl, .target = 0xC20E77},
                            Call{.site = RomAsset::BATTLE_LOOP_UPDATE_CHAR_PROP_CALL, .opcode = kJsr, .target = 0xC22095},
                            Call{.site = RomAsset::UPDATE_CHAR_PROP_UPDATE_EQUIP_CALL, .opcode = kJsl, .target = 0xC20E77},
                            Call{.site = RomAsset::BATTLE_LOOP_CHECK_BATTLE_END_CALL, .opcode = kJsr, .target = 0xC247ED},
                            Call{.site = RomAsset::WIN_BATTLE_WRAP_UP_CALL, .opcode = kJsr, .target = 0xC24903},
                            Call{.site = RomAsset::LOSE_BATTLE_WRAP_UP_CALL, .opcode = kJsr, .target = 0xC24903}}) {
        const std::vector<std::uint8_t> bytes = test::romSlice(image, call.site);
        const int site = static_cast<int>(call.site);
        ASSERT_EQ(bytes.size(), call.opcode == kJsl ? 4U : 3U) << site;
        EXPECT_EQ(bytes[0], call.opcode) << site;
        EXPECT_EQ(bytes[1], call.target & 0xFF) << site;
        EXPECT_EQ(bytes[2], call.target >> 8 & 0xFF) << site;
        if (call.opcode == kJsl) {
            EXPECT_EQ(bytes[3], call.target >> 16 & 0xFF) << site;
        }
    }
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

// --- a refresh at a loop step -------------------------------------------------------------------------------

// A battle of Terra alone in the first slot at the party's z-level 2, the three other slots empty, loaded as a
// start loads it.
BattleState terraWithThreeEmptySlots() {
    BattleState state = battleWithParty({CharacterPropId::TERRA});
    state.partyZLevel = 2;
    battle::placeParty(state, {});
    battle::loadParty(state, {}, {});
    battle::loadBattleInventory(state);
    return state;
}

TEST(LoopStep, AnEmptySlotsRefreshStoresItsHandsAndStatusPastTheRecordsAndWritesTheBoostsBelowTheFirst) {
    // UpdateCharProp :5597-5631 refreshes an empty slot whose flag is set, as at a final-battle stage after the
    // first: it stores the slot's hands and first status byte through the fill's record offset $FFFF
    // (:5610-5620), into $7F:161E, $7F:161F and $7F:1613, and UpdateEquip refreshes through the index $FF, the
    // record below the first (:2295-2362). Measured at the final battle's later stages: the stores 00 00 00, the
    // maximum HP's high byte at $7F:15E7 C0 written 00 and the maximum MP's at $7F:15EB 00 written 00.
    BattleState state = terraWithThreeEmptySlots();
    const BattlerSlot empty = BattlerSlot::character(3);
    ASSERT_FALSE(state.at(empty).actor.has_value());
    game::CharacterRecord& past = state.pastTheRecords.recordForNoRecord;
    past.weapon = ItemId::THIEFKNIFE;
    past.shield = ItemId::BUCKLER;
    past.status = StatusSet::of(StatusId::BLIND);
    state.pastTheRecords.maxHpHighByteBelowTheFirst = 0xC0;
    state.pastTheRecords.maxMpHighByteBelowTheFirst = 0x00;
    state.equipmentChangeFlags[3] = battle::kEquipmentChangeFlagFilled;
    battle::NullExecutor executor;
    battle::applyEquipmentChanges(state, executor);
    EXPECT_EQ(state.equipmentChangeFlags[3], 0);
    EXPECT_EQ(static_cast<std::uint8_t>(past.weapon), 0x00);
    EXPECT_EQ(static_cast<std::uint8_t>(past.shield), 0x00);
    EXPECT_EQ(past.status, StatusSet{});
    EXPECT_EQ(state.pastTheRecords.maxHpHighByteBelowTheFirst, 0x00);
    EXPECT_EQ(state.pastTheRecords.maxMpHighByteBelowTheFirst, 0x00);
}

// The first weapon whose hit rate is neither 0 nor `rate`.
ItemId aWeaponWhoseHitRateIsNot(std::uint8_t rate) {
    for (int id = 0; id < static_cast<int>(ItemId::EMPTY); ++id) {
        const ItemProperties& properties = getItemProperties(static_cast<ItemId>(id));
        if (properties.typeAndUsage.type() == ItemType::WEAPON && properties.hitRateOrDefense != 0 &&
            properties.hitRateOrDefense != rate) {
            return static_cast<ItemId>(id);
        }
    }
    return ItemId::EMPTY;
}

TEST(LoopStep, AnEmptySlotRefreshedLastLeavesTheHandsOfTheRecordBelowTheFirstAsTheLastAttack) {
    // The empty slot's shield is the field's direct page's high byte, item 0, and its weapon the byte at
    // $7F:15FA, item 0 as measured: CalcEquipEffect leaves both hit rates, 180, at $11AE-$11AF (:2611-2641).
    // Measured at the final battle's second stage: $11AE-$11AF B4 B4 and the party's relic byte $3A6D 00 after
    // the empty slot's refresh. With a weapon of its own hit rate at $7F:15FA the stat is that weapon's.
    BattleState state = terraWithThreeEmptySlots();
    state.pastTheRecords.weaponBelowTheFirst = ItemId::DIRK;
    state.lastAttackLevel = 0;
    state.lastAttackStat = 0;
    state.equipmentChangeFlags[3] = battle::kEquipmentChangeFlagFilled;
    battle::NullExecutor executor;
    battle::applyEquipmentChanges(state, executor);
    EXPECT_EQ(state.lastAttackLevel, 0xB4);
    EXPECT_EQ(state.lastAttackStat, 0xB4);
    EXPECT_EQ(state.partyRelicEffects2.bits, 0);

    const ItemId weapon = aWeaponWhoseHitRateIsNot(0xB4);
    BattleState other = terraWithThreeEmptySlots();
    other.pastTheRecords.weaponBelowTheFirst = weapon;
    other.equipmentChangeFlags[3] = battle::kEquipmentChangeFlagFilled;
    battle::applyEquipmentChanges(other, executor);
    EXPECT_EQ(other.lastAttackStat, getItemProperties(weapon).hitRateOrDefense);
    EXPECT_EQ(other.lastAttackLevel, 0xB4);
}

TEST(LoopStep, AnEmptySlotsBattleStatsAreTheRecordBelowTheFirstsSums) {
    // UpdateEquip :2311-2339 sums the stack's bytes as the four stats and UpdateEquipBattle writes them for the
    // slot (:2752-2766): the vigor the loop's return's high byte, 00, doubled; the speed the battle's status, $25
    // at z-level 2; the stamina and magic power the field's call's return, $61 and $C1 — each with what the six
    // items below the first add (items 1, 21 and 37, and item 0 three times), as for any record.
    BattleState state = terraWithThreeEmptySlots();
    state.equipmentChangeFlags[3] = battle::kEquipmentChangeFlagFilled;
    battle::NullExecutor executor;
    battle::applyEquipmentChanges(state, executor);
    game::CharacterRecord below;
    below.actor = static_cast<CharacterPropId>(0x00);
    below.vigor = 0x00;
    below.speed = 0x25;
    below.stamina = 0x61;
    below.magicPower = 0xC1;
    below.status.bytes[0] = 0xCE;
    below.weapon = ItemId::DIRK;
    below.shield = static_cast<ItemId>(0x00);
    below.helmet = static_cast<ItemId>(0x00);
    below.armor = static_cast<ItemId>(0x25);
    below.relic1 = static_cast<ItemId>(0x15);
    below.relic2 = static_cast<ItemId>(0x01);
    const battle::DerivedStats sums = battle::deriveEquipment(below, getCharacterBaseStats(CharacterPropId::TERRA));
    const battle::Battler& slot = state.at(BattlerSlot::character(3));
    EXPECT_EQ(slot.speed, sums.speed);
    EXPECT_EQ(slot.stamina, sums.stamina);
    EXPECT_EQ(slot.magicPower, sums.magicPower);
    EXPECT_EQ(slot.vigor, std::min(255, 2 * sums.vigor));
    EXPECT_EQ(slot.defense, sums.defense);
}

TEST(LoopStep, ASeatNoRecordHoldsIsRefreshedThroughItsPlace) {
    // A seat no record holds stores its hands and status into the record past the records (:5610-5620, the
    // record offset $FFFF) and is refreshed through its record index's place (:5622-5623): Kefka's graphics byte
    // reaches inventory slots 160-196, whose maxima's high bytes, slots 172 and 176, the refresh rewrites with
    // the low six bits kept (:2349-2362), FF → 3F as at the start.
    BattleState state = battleWithParty({CharacterPropId::SABIN});
    state.party.inventory.fill({.item = ItemId::EMPTY, .quantity = 0});
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    battle::loadParty(state, fromSetup, {});
    battle::loadBattleInventory(state);
    ASSERT_EQ(state.at(kSecond).record, std::nullopt);
    state.party.inventory[172].item = ItemId::EMPTY;
    state.party.inventory[176].item = ItemId::EMPTY;
    state.inventory.weaponHands[1] = battle::battleItem(state, ItemId::THIEFKNIFE, 1);
    state.equipmentChangeFlags[1] = 1;
    battle::NullExecutor executor;
    battle::applyEquipmentChanges(state, executor);
    EXPECT_EQ(state.party.inventory[172].item, ItemId::MAGICAL_BRSH);
    EXPECT_EQ(state.party.inventory[176].item, ItemId::MAGICAL_BRSH);
    EXPECT_EQ(state.pastTheRecords.recordForNoRecord.weapon, ItemId::THIEFKNIFE);
    EXPECT_EQ(state.equipmentChangeFlags[1], 0);
}

TEST(LoopStep, ASeatWhoseIndexIsNoneIsRefreshedThroughTheRecordBelowTheFirstAtALoopStep) {
    // The Vargas setup seats Sabin with no record and an index of none: a loop step refreshes him through the
    // record below the first, and its boosts are written past the records, 90 → 10 as at the start.
    BattleState state = battleWithParty({CharacterPropId::EDGAR});
    state.partyZLevel = 2;
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::VARGAS});
    battle::loadParty(state, fromSetup, {}, battle::recordBelowTheFirstAtTheStart(0xAC, 2, GameVersion::US_1_1));
    battle::loadBattleInventory(state);
    ASSERT_EQ(state.at(kSecond).recordIndex, RecordIndex::none());
    state.pastTheRecords.maxHpHighByteBelowTheFirst = 0x90;
    state.pastTheRecords.maxMpHighByteBelowTheFirst = 0x90;
    state.equipmentChangeFlags[1] = 1;
    battle::NullExecutor executor;
    battle::applyEquipmentChanges(state, executor);
    EXPECT_EQ(state.pastTheRecords.maxHpHighByteBelowTheFirst, 0x10);
    EXPECT_EQ(state.pastTheRecords.maxMpHighByteBelowTheFirst, 0x10);
    EXPECT_EQ(state.at(kSecond).speed, 0x25);
}

// --- the command rows and the Genji Glove byte ------------------------------------------------------------

TEST(CommandRows, ASeatedMembersRowsAreAllBuiltAndARemovedOneHasNoTargeting) {
    // InitCmdList builds each of a seated member's four rows over the start's fill: the command byte twice and
    // the command's targeting, or 0 for a byte with bit 7 (:13786-13793). Morph is removed where no Morph is
    // available.
    BattleState state = battleWithParty({CharacterPropId::TERRA});
    state.party.characters[0].commands = {BattleCommandId::FIGHT, BattleCommandId::MORPH, BattleCommandId::ROW,
                                          BattleCommandId::ITEM};
    battle::placeParty(state, {});
    battle::loadParty(state, {}, {});
    ASSERT_FALSE(state.morphAvailable);
    const battle::Battler& terra = state.at(BattlerSlot::character(0));
    EXPECT_EQ(terra.commands[1].command, BattleCommandId::NONE);
    EXPECT_FALSE(terra.commands[1].usable);
    EXPECT_EQ(terra.commands[1].targeting.bits, battle::kMenuRowRemoved.targeting.bits);
    EXPECT_EQ(terra.commands[1].targeting.bits, 0x00);
    for (const std::size_t row : {std::size_t{0}, std::size_t{2}, std::size_t{3}}) {
        EXPECT_TRUE(terra.commands[row].usable) << row;
        EXPECT_EQ(terra.commands[row].targeting.bits,
                  battleCommandProperties(terra.commands[row].command).targeting.bits)
            << row;
    }
}

TEST(CommandRows, ARemovedRowKeepsItsOwnCommandByte) {
    // :13786-13787 write the row's command byte as it stands, whatever it is: a record's byte of $80 is a removed
    // row that keeps $80, with no targeting.
    constexpr auto kRemovedByte = static_cast<BattleCommandId>(0x80);
    BattleState state = battleWithParty({CharacterPropId::TERRA});
    state.party.characters[0].commands = {BattleCommandId::FIGHT, kRemovedByte, BattleCommandId::ROW,
                                          BattleCommandId::ITEM};
    battle::placeParty(state, {});
    battle::loadParty(state, {}, {});
    const battle::MenuCommand& row = state.at(BattlerSlot::character(0)).commands[1];
    EXPECT_EQ(row.command, kRemovedByte);
    EXPECT_FALSE(row.usable);
    EXPECT_EQ(row.targeting.bits, 0x00);
}

TEST(CommandRows, AnEmptySlotRefreshedAtALaterStageKeepsTheFillsRowsAndHoldsNoGenjiGlove) {
    // An empty slot's rows are the start's fill, $FF $FF $FF (InitBattle :6061-6067), and its Genji Glove byte the
    // fill's $FF. Its refresh at a later final stage leaves each row as it is (UpdateCmdList :13583-13584, :13611:
    // a byte with bit 7 keeps the gray bit) and writes the byte from the relics below the first, items $15 and
    // $01, neither a Genji Glove (UpdateEquipBattle :6749-6751).
    BattleState state = terraWithThreeEmptySlots();
    const battle::Battler& empty = state.at(BattlerSlot::character(3));
    for (const battle::MenuCommand& row : empty.commands) {
        EXPECT_EQ(row.command, BattleCommandId::NONE);
        EXPECT_FALSE(row.usable);
        EXPECT_EQ(row.targeting.bits, 0xFF);
    }
    EXPECT_TRUE(empty.mayHoldTwoWeapons);
    state.equipmentChangeFlags[3] = battle::kEquipmentChangeFlagFilled;
    battle::NullExecutor executor;
    battle::applyEquipmentChanges(state, executor);
    for (const battle::MenuCommand& row : empty.commands) {
        EXPECT_EQ(row.command, BattleCommandId::NONE);
        EXPECT_FALSE(row.usable);
        EXPECT_EQ(row.targeting.bits, 0xFF);
    }
    EXPECT_FALSE(empty.mayHoldTwoWeapons);
}

}  // namespace
}  // namespace ostinato::test
