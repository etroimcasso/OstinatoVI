// The record index a battle keeps for each party slot, and the places of the party's memory it reaches.
// Every expectation names the line of battle/battle_main.asm it is read from.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "battle/party_setup.h"
#include "battle/record_index.h"
#include "data/char_ai.h"
#include "game/character_record.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/item_id.h"
#include "party_test_support.h"

namespace ostinato::test {
namespace {

using battle::BattlerSlot;
using battle::BattleState;
using battle::CharacterRecordAt;
using battle::InventoryItemIdAt;
using battle::InventoryItemIdsFrom;
using battle::MembershipOfRecord;
using battle::MembershipPlace;
using battle::RecordIndex;
using battle::RefreshRecordPlace;
using battle::SavedPlayTimeSeconds;
using battle::StepCountLowByte;
using battle::TheRecordBelowTheFirst;

const BattlerSlot kFirst = BattlerSlot::character(0);
const BattlerSlot kSecond = BattlerSlot::character(1);

// --- the places an index reaches ----------------------------------------------------------------------

TEST(RecordIndex, ARecordsIndexReachesThatRecordAndItsPartyByte) {
    // UpdateEquip :2305-2310 reads record n at $1600 + 37n; RemoveChar :11880-11883 clears $1850 + n.
    for (std::size_t record = 0; record < game::kCharacterRecords; ++record) {
        EXPECT_EQ(RecordIndex::ofRecord(record).refreshRecordPlace(),
                  RefreshRecordPlace{CharacterRecordAt{.record = record}});
        EXPECT_EQ(RecordIndex::ofRecord(record).membershipPlace(),
                  MembershipPlace{MembershipOfRecord{.record = record}});
    }
}

TEST(RecordIndex, ASetupGraphicsByteUnder16ReachesTheRecordOfThatIndexWhoeverItHolds) {
    // Cyan's setups give the graphics byte $02: record 2, Cyan's place.
    const RecordIndex cyan = RecordIndex::ofSetupGraphics(CharacterGfxId::CYAN);
    EXPECT_EQ(cyan.refreshRecordPlace(), RefreshRecordPlace{CharacterRecordAt{.record = 2}});
    EXPECT_EQ(cyan.membershipPlace(), MembershipPlace{MembershipOfRecord{.record = 2}});
    EXPECT_EQ(cyan, RecordIndex::ofRecord(2));
}

TEST(RecordIndex, KefkasGraphicsByteReachesTheItemIdsFromSlot160AndTheSavedSeconds) {
    // $1600 + 37 × $15 = $1909, the item id of inventory slot 160 ($1869 + 160); $1850 + $15 = $1865, the
    // play time's seconds (menu/save.asm:48-51).
    const RecordIndex kefka = RecordIndex::ofSetupGraphics(CharacterGfxId::KEFKA);
    EXPECT_EQ(kefka.refreshRecordPlace(), RefreshRecordPlace{InventoryItemIdsFrom{.slot = 160}});
    EXPECT_EQ(kefka.membershipPlace(), MembershipPlace{SavedPlayTimeSeconds{}});
}

TEST(RecordIndex, GestahlsGraphicsByteReachesTheItemIdsFromSlot197AndTheStepsLowByte) {
    // $1600 + 37 × $16 = $192E, inventory slot 197; $1850 + $16 = $1866, the steps' low byte
    // (field/player.asm:699-712).
    const RecordIndex gestahl = RecordIndex::ofSetupGraphics(CharacterGfxId::GESTAHL);
    EXPECT_EQ(gestahl.refreshRecordPlace(), RefreshRecordPlace{InventoryItemIdsFrom{.slot = 197}});
    EXPECT_EQ(gestahl.membershipPlace(), MembershipPlace{StepCountLowByte{}});
}

TEST(RecordIndex, NoneReachesTheRecordBelowTheFirstAndInventorySlot230) {
    // UpdateEquip :2305 increments $FF to 0: the record one below the first; $1850 + $FF = $194F, the item id
    // of inventory slot 230.
    EXPECT_EQ(RecordIndex::none().refreshRecordPlace(), RefreshRecordPlace{TheRecordBelowTheFirst{}});
    EXPECT_EQ(RecordIndex::none().membershipPlace(), MembershipPlace{InventoryItemIdAt{.slot = 230}});
    EXPECT_EQ(RecordIndex{}, RecordIndex::none());
}

TEST(RecordIndex, EveryScriptedSetupsCastHasAGraphicsByteASlotCanHold) {
    // InitParty :7827-7833 keeps a cast member's graphics byte as the record index when no record holds them:
    // every byte the setups give is under 16, Kefka's, Gestahl's or the character's own ($FF, none).
    for (std::size_t id = 0; id < kCharAiSetupCount; ++id) {
        for (const CharAiSlot& cast : charAiSetup(static_cast<CharAiId>(id)).slots) {
            if (cast.isEmpty()) {
                continue;
            }
            const std::uint8_t bits = cast.graphics.bits;
            EXPECT_TRUE(cast.graphics.usesCharacterDefault() || bits < game::kCharacterRecords ||
                        bits == static_cast<std::uint8_t>(CharacterGfxId::KEFKA) ||
                        bits == static_cast<std::uint8_t>(CharacterGfxId::GESTAHL))
                << "setup " << id << ", graphics byte " << int{bits};
        }
    }
}

// --- the index each slot keeps --------------------------------------------------------------------------

TEST(RecordIndex, APartyMemberKeepsTheLowestRecordThatHoldsThem) {
    // InitParty :7868-7878: the records are walked from the first, and the first that holds the actor names it.
    BattleState state = battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE});
    state.party.characters[9] = startingRecord(CharacterPropId::LOCKE);
    battle::placeParty(state, {});
    EXPECT_EQ(state.at(kFirst).recordIndex, RecordIndex::ofRecord(0));
    EXPECT_EQ(state.at(kSecond).recordIndex, RecordIndex::ofRecord(1));
    EXPECT_EQ(state.at(BattlerSlot::character(2)).recordIndex, RecordIndex::none());
}

TEST(RecordIndex, ASetupsCharacterNoRecordHoldsKeepsTheSetupsGraphicsByte) {
    // InitParty :7827-7833: Kefka at the Imperial camp, whom no record holds, keeps the setup's $15.
    BattleState state = battleWithParty({CharacterPropId::SABIN});
    battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    EXPECT_EQ(state.at(kSecond).actor, CharacterPropId::KEFKA_1);
    EXPECT_EQ(state.at(kSecond).record, std::nullopt);
    EXPECT_EQ(state.at(kSecond).recordIndex, RecordIndex::ofSetupGraphics(CharacterGfxId::KEFKA));
}

TEST(RecordIndex, ASetupsCharacterDrawnWithTheirOwnSpriteAndNoRecordKeepsNone) {
    // The Vargas setup gives Sabin the character's own graphics ($FF): with no record for Sabin, none.
    BattleState state = battleWithParty({CharacterPropId::EDGAR});
    battle::placeParty(state, {.scriptedSetup = CharAiId::VARGAS});
    EXPECT_EQ(state.at(kSecond).actor, CharacterPropId::SABIN);
    EXPECT_EQ(state.at(kSecond).recordIndex, RecordIndex::none());
}

TEST(RecordIndex, ARecordThatHoldsASetupsCharacterReplacesTheGraphicsByte) {
    // InitParty :7875-7878: a match writes the record's index over the setup's graphics byte.
    BattleState state = battleWithParty({CharacterPropId::SABIN});
    state.party.characters[6] = startingRecord(CharacterPropId::KEFKA_1);
    battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    EXPECT_EQ(state.at(kSecond).actor, CharacterPropId::KEFKA_1);
    EXPECT_EQ(state.at(kSecond).recordIndex, RecordIndex::ofRecord(6));
}

TEST(RecordIndex, AColosseumFighterNoRecordHoldsKeepsNone) {
    // InitRAM fills the indices with $FF (:6327-6330) and the fighter is seated by its actor alone (:7752).
    BattleState state = battleWithParty({CharacterPropId::TERRA});
    battle::placeParty(state, {.fighters = battle::ColosseumFighter{.fighter = CharacterPropId::UMARO}});
    EXPECT_EQ(state.at(kFirst).actor, CharacterPropId::UMARO);
    EXPECT_EQ(state.at(kFirst).recordIndex, RecordIndex::none());
}

// --- a removal and Gau's join through the place -----------------------------------------------------------

TEST(RecordIndex, ARemovalClearsTheByteItsPlaceHolds) {
    // RemoveChar :11879-11885: `stz $1850,x` with the record index in X.
    game::Party party;
    party.membership[4] = {.party = 2, .slot = 3, .backRow = true, .enabled = true, .visible = true};
    party.playTimeAtLastSave = {.hours = 9, .minutes = 8, .seconds = 7};
    party.steps = 0x123456;
    party.inventory[230] = {.item = ItemId::POTION, .quantity = 5};

    battle::removeFromTheParty(party, RecordIndex::ofRecord(4));
    EXPECT_EQ(party.membership[4], game::PartyMembership{});
    battle::removeFromTheParty(party, RecordIndex::ofSetupGraphics(CharacterGfxId::KEFKA));
    EXPECT_EQ(party.playTimeAtLastSave.seconds, 0);
    EXPECT_EQ(party.playTimeAtLastSave.minutes, 8);
    battle::removeFromTheParty(party, RecordIndex::ofSetupGraphics(CharacterGfxId::GESTAHL));
    EXPECT_EQ(party.steps, 0x123400u);
    battle::removeFromTheParty(party, RecordIndex::none());
    EXPECT_EQ(static_cast<std::uint8_t>(party.inventory[230].item), 0);
    EXPECT_EQ(party.inventory[230].quantity, 5);
}

TEST(RecordIndex, GauJoiningThroughAnIndexKeepsTheRowAndVisibilityAndTakesThePartyAndSlot) {
    // MiscAIEffect_03 :5213-5226: ((byte | $40) & $E0) | the party played | slot << 3. A Gau no record holds
    // keeps his setup's graphics byte $0B and joins through record 11's party byte.
    game::Party party;
    party.currentParty = 2;
    party.membership[11] = {.party = 3, .slot = 1, .backRow = true, .enabled = false, .visible = true};
    battle::joinTheParty(party, RecordIndex::ofSetupGraphics(CharacterGfxId::GAU), 2);
    EXPECT_EQ(party.membership[11],
              (game::PartyMembership{.party = 2, .slot = 2, .backRow = true, .enabled = true, .visible = true}));

    // Past the party bytes the same byte is written: the saved seconds for Kefka's index.
    party.playTimeAtLastSave.seconds = 0x3B;
    battle::joinTheParty(party, RecordIndex::ofSetupGraphics(CharacterGfxId::KEFKA), 1);
    EXPECT_EQ(party.playTimeAtLastSave.seconds, 0x6A);  // ($3B | $40) & $E0 = $60, then party 2 and slot 1
}

TEST(PartyMembership, ItsByteHoldsThePartySlotRowEnabledAndVisibleBits) {
    // The party byte at $1850 + n: bits 0-2 the party, 3-4 the slot, 5 the back row, 6 enabled, 7 visible
    // (InitParty :7758-7771, :7865-7866).
    const game::PartyMembership membership{.party = 3, .slot = 2, .backRow = true, .enabled = false, .visible = true};
    EXPECT_EQ(membership.byte(), 0xB3);
    EXPECT_EQ(game::PartyMembership::fromByte(0xB3), membership);
    for (int byte = 0; byte < 256; ++byte) {
        EXPECT_EQ(game::PartyMembership::fromByte(static_cast<std::uint8_t>(byte)).byte(), byte);
    }
}

}  // namespace
}  // namespace ostinato::test
