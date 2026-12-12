// The field's equipment effects as a battle carries them: the byte the field hands the battle, OR'd with the
// field effects of every item each equipment refresh sums and never cleared, and handed back. Every expectation
// names the line of battle/battle_main.asm it is read from.

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "battle/action_executor.h"
#include "battle/battle_start.h"
#include "battle/field_battle_flags.h"
#include "battle/party_setup.h"
#include "data/formations.h"
#include "data/item_properties.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/item_effects.h"
#include "ostinato/item_id.h"
#include "ostinato/item_type.h"
#include "ostinato/text_class.h"
#include "party_test_support.h"

namespace ostinato::test {
namespace {

using battle::BattlerSlot;
using battle::BattleState;

// A bit of the byte no item names: the battle ORs over whatever the field hands it.
constexpr std::uint8_t kABitNoItemNames = 0x04;

// A corpus holding only a monster-name table of $FF bytes: the start compares the monsters' names.
const TextCorpus& noText() {
    static const TextCorpus corpus = [] {
        constexpr std::size_t kMonsterNameBytes = 3840;
        std::array<std::vector<std::uint8_t>, kTextClassCount> buffers{};
        buffers[static_cast<std::size_t>(TextClass::MONSTER_NAME)].assign(kMonsterNameBytes, 0xFF);
        return TextCorpus{std::move(buffers)};
    }();
    return corpus;
}

const MonsterSprites& noSprites() {
    static const MonsterSprites sprites;
    return sprites;
}

// The first formation of plain monsters with no scripted setup that leaves the last monster slot empty, so Gau
// can come back from the Veldt to it (InitParty :7775-7792).
FormationId formationLeavingTheLastSlot() {
    for (const FormationEntry& entry : formations()) {
        const FormationAux& aux = getFormationAux(entry.id);
        if (aux.characterAiEnabled() || entry.id >= FormationId::UNUSED_574) {
            continue;
        }
        bool anyMonster = false;
        bool plainMonsters = true;
        for (std::size_t slot = 0; slot < battle::kMonsterSlots; ++slot) {
            if (entry.record.slotEmpty(slot)) continue;
            anyMonster = true;
            plainMonsters = plainMonsters && static_cast<int>(entry.record.monsterId(slot)) < 256;
        }
        if (anyMonster && plainMonsters && entry.record.slotEmpty(battle::kMonsterSlots - 1)) {
            return entry.id;
        }
    }
    ADD_FAILURE() << "no formation leaves the last monster slot";
    return FormationId{};
}

battle::BattleStart startHanding(std::uint8_t fieldEquipmentEffects) {
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::LOBO);
    start.fieldEquipmentEffects = FieldEffectSet{.bits = fieldEquipmentEffects};
    return start;
}

// The refresh sums every item's field effects byte (CalcEquipEffect :2487-2488, once for each of the six pieces
// :2343-2348).
TEST(FieldEquipmentEffects, AnEquipmentRefreshSumsTheFieldEffectsOfEveryPieceWorn) {
    game::CharacterRecord record = unequippedRecord(CharacterPropId::LOCKE);
    record.relic1 = ItemId::SPRINT_SHOES;
    record.relic2 = ItemId::MOOGLE_CHARM;
    const battle::DerivedStats stats = battle::deriveEquipment(record);
    EXPECT_EQ(stats.fieldEffects.bits, FieldEffectSet::of(FieldEffect::SPRINT_SHOES, FieldEffect::MOOGLE_CHARM).bits);
    EXPECT_EQ(battle::deriveEquipment(unequippedRecord(CharacterPropId::LOCKE)).fieldEffects.bits, 0);
}

// The start ORs each member's items over the byte the field hands in (`tsb $11df`, :2488) and clears nothing: the
// refresh clears $11A0-$11DE alone (UpdateEquip :2301-2304), and InitBattle clears nothing of $1100-$11FF
// (:6053-6075).
TEST(FieldEquipmentEffects, AStartOrsEveryMembersItemsOverTheHandedByteAndClearsNothing) {
    game::Party party = battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE}).party;
    party.characters[0].relic1 = ItemId::SPRINT_SHOES;
    party.characters[1].relic2 = ItemId::CHARM_BANGLE;
    battle::NullExecutor executor;
    const BattleState state =
        battle::startBattle(startHanding(kABitNoItemNames), party, {}, noText(), noSprites(), executor);
    EXPECT_EQ(state.fieldEquipmentEffects.bits,
              kABitNoItemNames | FieldEffectSet::of(FieldEffect::SPRINT_SHOES, FieldEffect::CHARM_BANGLE).bits);
}

// Every later refresh ORs again (UpdateCharProp :5622-5623 runs UpdateEquip), and an item taken off leaves its bit:
// nothing in the battle clears the byte.
TEST(FieldEquipmentEffects, ALaterRefreshOrsAgainAndAnItemTakenOffLeavesItsBit) {
    game::Party party = battleWithParty({CharacterPropId::TERRA}).party;
    party.characters[0].relic1 = ItemId::SPRINT_SHOES;
    battle::NullExecutor executor;
    BattleState state = battle::startBattle(startHanding(0), party, {}, noText(), noSprites(), executor);
    ASSERT_EQ(state.fieldEquipmentEffects.bits, FieldEffectSet::of(FieldEffect::SPRINT_SHOES).bits);

    state.party.characters[0].relic1 = ItemId::MOOGLE_CHARM;
    state.equipmentChangeFlags[0] = 1;
    battle::applyEquipmentChanges(state, executor);
    EXPECT_EQ(state.fieldEquipmentEffects.bits,
              FieldEffectSet::of(FieldEffect::SPRINT_SHOES, FieldEffect::MOOGLE_CHARM).bits);
}

// Gau coming back from the Veldt is seated out of the party and refreshed with everyone else (InitParty
// :7786-7844, InitChars :6107): his relics' bits reach the byte though the field never summed them.
TEST(FieldEquipmentEffects, GauComingBackFromTheVeldtOrsHisRelicsInThoughHeIsOutOfTheParty) {
    game::Party party = battleWithParty({CharacterPropId::SABIN, CharacterPropId::CYAN}).party;
    party.characters[7] = startingRecord(CharacterPropId::GAU);
    party.characters[7].relic1 = ItemId::MOOGLE_CHARM;
    battle::BattleStart start = startHanding(0);
    start.formation = FormationRef::of(formationLeavingTheLastSlot());
    start.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/true, false, false);
    battle::NullExecutor executor;
    const BattleState state = battle::startBattle(start, party, {}, noText(), noSprites(), executor);
    const battle::Battler& gau = state.at(BattlerSlot::character(2));
    ASSERT_EQ(gau.actor, CharacterPropId::GAU);
    ASSERT_FALSE(gau.present);
    EXPECT_TRUE(state.fieldEquipmentEffects.has(FieldEffect::MOOGLE_CHARM));
}

// A seat no record holds is refreshed through the place its record index reaches (InitChars :6214-6215), and the
// items it reads there are summed as any member's: Kefka at the Imperial camp reads inventory slots 160-196, his
// first relic slot 195.
TEST(FieldEquipmentEffects, ASeatNoRecordHoldsOrsTheItemsItsRecordPlaceNames) {
    BattleState state = battleWithParty({CharacterPropId::SABIN});
    state.party.inventory.fill({.item = ItemId::EMPTY, .quantity = 0});
    state.party.inventory[195].item = ItemId::SPRINT_SHOES;
    const battle::BattlerSet fromSetup = battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    ASSERT_FALSE(state.at(BattlerSlot::character(1)).record.has_value());
    battle::loadParty(state, fromSetup, {});
    EXPECT_TRUE(state.fieldEquipmentEffects.has(FieldEffect::SPRINT_SHOES));
}

// The battle hands the byte back as it leaves it; the field rewrites it at the map's reload before any reader runs
// (field/reset.asm:56-77, init.asm:462), and the world program reads it without writing it (world/move.asm:883).
TEST(FieldEquipmentEffects, TheBattleHandsTheByteBackAsItLeavesIt) {
    game::Party party = battleWithParty({CharacterPropId::TERRA}).party;
    party.characters[0].relic1 = ItemId::TINTINABAR;
    battle::NullExecutor executor;
    const BattleState state =
        battle::startBattle(startHanding(kABitNoItemNames), party, {}, noText(), noSprites(), executor);
    EXPECT_EQ(battle::writeBack(state).fieldEquipmentEffects.bits,
              kABitNoItemNames | FieldEffectSet::of(FieldEffect::TINTINABAR).bits);
}

// A final-battle stage after the first starts from the byte the stage before handed back: RestartBattle runs
// InitBattle again (:63-64), which clears nothing of it, and every member's refresh ORs over it.
TEST(FieldEquipmentEffects, AFinalBattleStageStartsFromTheByteTheStageBeforeHandedBack) {
    const game::Party party = battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR,
                                               CharacterPropId::SABIN})
                                  .party;
    battle::BattleStart start = startHanding(0);
    start.formation = FormationRef::of(kFinalBattleFormations[0]);
    start.finalBattleOrder = {0, 1, 2, 3};
    battle::NullExecutor executor;
    BattleState finished = battle::startBattle(start, party, {}, noText(), noSprites(), executor);
    ASSERT_EQ(finished.fieldEquipmentEffects.bits, 0);
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    battle::BattleResult handedBack = battle::writeBack(finished);
    handedBack.fieldEquipmentEffects = FieldEffectSet{.bits = kABitNoItemNames};
    handedBack.party.characters[0].relic1 = ItemId::SPRINT_SHOES;
    const BattleState next =
        battle::startNextFinalBattleStage(finished, handedBack, start, noText(), noSprites(), executor);
    EXPECT_EQ(next.fieldEquipmentEffects.bits, kABitNoItemNames | FieldEffectSet::of(FieldEffect::SPRINT_SHOES).bits);
}

// Every item with a field effect is a relic: the battle's sum and the field's own agree for a member the field
// summed, since a battle changes a member's relics through no menu of its own (the item table, all 256 records).
TEST(FieldEquipmentEffects, EveryItemWithAFieldEffectIsARelic) {
    int withAFieldEffect = 0;
    for (const ItemPropertiesEntry& entry : itemPropertiesEn()) {
        if (entry.record.fieldEffects.bits == 0) {
            continue;
        }
        ++withAFieldEffect;
        EXPECT_EQ(entry.record.typeAndUsage.type(), ItemType::RELIC) << static_cast<int>(entry.id);
    }
    EXPECT_EQ(withAFieldEffect, 4);
}

}  // namespace
}  // namespace ostinato::test
