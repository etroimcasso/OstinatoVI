// How the presentation shows the party: the scripted setup's cast walked over the party slots, and the scene the start
// keeps from it — the slots shown in the party and as an enemy, the places the cast stands on, whether the HUD's party
// lines are hidden and the background shown — which a formation change leaves as it is. Every expectation names the
// line of btlgfx/btlgfx_main.asm (or battle/battle_main.asm) it is read from.

#include <gtest/gtest.h>

#include <cstddef>
#include <optional>
#include <vector>

#include "battle/battle_layout.h"
#include "battle/battle_state.h"
#include "battle/party_setup.h"
#include "battle/presentation.h"
#include "data/battle_gfx_tables.h"
#include "data/char_ai.h"
#include "data/formations.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/char_ai_slot_character.h"
#include "ostinato/char_ai_slot_graphics.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "party_test_support.h"

namespace ostinato::test {
namespace {

using battle::BattlerSet;
using battle::BattlerSlot;
using battle::BattleState;
using battle::MatchedCast;

const BattlerSlot kFirst = BattlerSlot::character(0);
const BattlerSlot kSecond = BattlerSlot::character(1);
const BattlerSlot kThird = BattlerSlot::character(2);
const BattlerSlot kFourth = BattlerSlot::character(3);

// A cast entry's character byte: the actor in the low six bits, bit 6 an enemy, bit 7 out of the party.
constexpr std::uint8_t kEnemyBit = 0x40;
constexpr std::uint8_t kNotInPartyBit = 0x80;
constexpr std::uint8_t kNoPlace = 0xFF;

CharAiSlot castEntry(CharacterPropId actor, std::uint8_t flags, std::uint8_t x, std::uint8_t y = 0) {
    return CharAiSlot{.character = CharAiSlotCharacter{static_cast<std::uint8_t>(static_cast<std::uint8_t>(actor) | flags)},
                      .graphics = CharAiSlotGraphics{0xFF},
                      .aiScript = 0xFF,
                      .x = x,
                      .y = y};
}

CharAiSetup setupOf(CharAiFlags flags, std::array<CharAiSlot, kCharAiSlotCount> slots) {
    return CharAiSetup{.flags = flags,
                       .background = BattleBackgroundId::DEFAULT,
                       .validMonsterTargets = BattleSlotMask{0xFF},
                       .song = SongId::NONE,
                       .slots = slots};
}

// A battle with `actors` seated in slots 0 on and the setup placed over them, as the start seats them.
BattleState seatedUnder(std::initializer_list<CharacterPropId> actors, std::optional<CharAiId> setup) {
    BattleState state = battleWithParty(actors);
    battle::placeParty(state, {.scriptedSetup = setup});
    state.scriptedSetup = setup;
    return state;
}

// --- the setup's flag and background ------------------------------------------------------------------

// InitCharMenuOrder hides every party line when the setup it reads hides names (:2115-2126): six setups do.
TEST(ShownParty, SixSetupsHideThePartysLines) {
    std::vector<CharAiId> hiding;
    for (const CharAiSetupEntry& entry : charAiSetups()) {
        BattleState state;
        state.scriptedSetup = entry.id;
        battle::showTheParty(state);
        if (state.partyLinesHidden) {
            hiding.push_back(entry.id);
        }
    }
    EXPECT_EQ(hiding, (std::vector<CharAiId>{CharAiId::TERRA_FLASHBACK, CharAiId::UNUSED_0B, CharAiId::ESPERS,
                                             CharAiId::BLITZ_TUTORIAL, CharAiId::KEFKA_ESPER, CharAiId::KEFKA_GESTAHL}));
}

// With no setup in force the routine still reads the formation's setup byte, with no test of the bit that turns it
// on (:2115-2126); every formation that turns none on holds 0 there, the setup that hides nothing.
TEST(ShownParty, WithNoSetupInForceTheFormationsOwnByteIsRead) {
    int formationsWithNone = 0;
    for (const FormationEntry& entry : formations()) {
        const FormationAux& aux = getFormationAux(entry.id);
        if (aux.characterAiEnabled()) {
            continue;
        }
        ++formationsWithNone;
        EXPECT_EQ(aux.characterAiIndex(), 0) << static_cast<int>(entry.id);
        BattleState state;
        state.formation = entry.id;
        battle::showTheParty(state);
        EXPECT_FALSE(state.partyLinesHidden) << static_cast<int>(entry.id);
    }
    EXPECT_EQ(formationsWithNone, 576 - 24);
}

// scene_init shows the setup's background over the background shown when the setup names one, and leaves the one the
// caller laid otherwise (:41261-41265); the battle's own background is not read.
TEST(ShownParty, TheSetupsBackgroundIsShownOverTheBackgroundShown) {
    BattleState state;
    state.background = BattleBackgroundId::CAVES;
    state.backgroundShown = BattleBackgroundId::MAGITEK_TRAIN;
    battle::showTheParty(state);
    EXPECT_EQ(state.backgroundShown, BattleBackgroundId::MAGITEK_TRAIN);
    state.scriptedSetup = CharAiId::TERRA_FLASHBACK;
    battle::showTheParty(state);
    EXPECT_EQ(state.backgroundShown, BattleBackgroundId::BURNING_BUILDING);
    state.backgroundShown = BattleBackgroundId::MAGITEK_TRAIN;
    state.scriptedSetup = CharAiId::VARGAS;  // names none
    battle::showTheParty(state);
    EXPECT_EQ(state.backgroundShown, BattleBackgroundId::MAGITEK_TRAIN);
}

// --- the cast walked over the slots ----------------------------------------------------------------------

// No setup: every slot is shown in the party and none as an enemy (:41241-41244, :41328-41330).
TEST(MatchTheCast, APlainPartyIsShownWholeAndNoSlotAsAnEnemy) {
    BattleState state = seatedUnder({CharacterPropId::TERRA, CharacterPropId::LOCKE}, std::nullopt);
    battle::showTheParty(state);
    EXPECT_EQ(state.slotsShownInTheParty, BattlerSet::allCharacters());
    EXPECT_EQ(state.slotShownAsAnEnemy, std::nullopt);
}

// The Imperial camp's setup seats Kefka as an enemy with his own sprite at (32, 48). With no record for him his block
// holds no actor (InitParty :7868-7890), so no entry is matched: he is shown in the party and not as an enemy, though
// the battle seats him as one (:7851-7858).
TEST(MatchTheCast, ASeatNoRecordHoldsMatchesNothing) {
    BattleState state = seatedUnder({CharacterPropId::SABIN, CharacterPropId::CYAN, CharacterPropId::TERRA},
                                    CharAiId::KEFKA_IMP_CAMP_1);
    ASSERT_EQ(state.at(kFourth).actor, CharacterPropId::KEFKA_1);
    ASSERT_FALSE(state.at(kFourth).record);
    ASSERT_TRUE(state.at(kFourth).actsAsEnemy);
    const MatchedCast cast = battle::matchTheCast(state, charAiSetup(CharAiId::KEFKA_IMP_CAMP_1));
    EXPECT_EQ(cast.shownAsAnEnemy, std::nullopt);
    EXPECT_TRUE(cast.shownOutOfTheParty.empty());
    for (const auto& entry : cast.entryOfSlot) {
        EXPECT_EQ(entry, std::nullopt);
    }
}

// With a record for Kefka his block holds his actor, and the entry is matched to his slot: shown as the enemy, on the
// entry's place (_c2be6e :41384-41411).
TEST(MatchTheCast, ARecordForTheCastMemberMatchesHisSlot) {
    BattleState state = battleWithParty({CharacterPropId::SABIN, CharacterPropId::CYAN, CharacterPropId::TERRA});
    state.party.characters[9] = startingRecord(CharacterPropId::KEFKA_1);
    battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    ASSERT_EQ(state.at(kFourth).record, 9u);
    const MatchedCast cast = battle::matchTheCast(state, charAiSetup(CharAiId::KEFKA_IMP_CAMP_1));
    EXPECT_EQ(cast.shownAsAnEnemy, kFourth);
    EXPECT_TRUE(cast.shownOutOfTheParty.empty());
    EXPECT_EQ(cast.entryOfSlot[3], 0u);
}

// Gau coming back from the Veldt with his record: matched to his slot as an enemy and out of the party.
TEST(MatchTheCast, GauComingBackIsShownAsTheEnemyAndOutOfTheParty) {
    BattleState state = battleWithParty({CharacterPropId::SABIN, CharacterPropId::CYAN, CharacterPropId::TERRA});
    state.party.characters[7] = startingRecord(CharacterPropId::GAU);
    battle::placeParty(state, {.scriptedSetup = CharAiId::GAU_VELDT});
    state.scriptedSetup = CharAiId::GAU_VELDT;
    ASSERT_EQ(state.at(kFourth).actor, CharacterPropId::GAU);
    battle::showTheParty(state);
    EXPECT_EQ(state.slotShownAsAnEnemy, kFourth);
    EXPECT_EQ(state.slotsShownInTheParty, BattlerSet::allCharacters().without(BattlerSet::of(kFourth)));
}

// Terra's flashback hides the party: entry n goes to slot n with no match (:41427-41459) — Kefka out of the party in
// slot 0, Terra in slot 1, neither with a place.
TEST(MatchTheCast, AHiddenPartysEntriesGoToTheirOwnSlots) {
    const BattleState state;
    const MatchedCast cast = battle::matchTheCast(state, charAiSetup(CharAiId::TERRA_FLASHBACK));
    EXPECT_EQ(cast.shownOutOfTheParty, BattlerSet::of(kFirst));
    EXPECT_EQ(cast.shownAsAnEnemy, std::nullopt);
    EXPECT_EQ(cast.entryOfSlot[0], 0u);
    EXPECT_EQ(cast.entryOfSlot[1], 1u);
    EXPECT_FALSE(charAiSetup(CharAiId::TERRA_FLASHBACK).slots[1].hasPlace());
    EXPECT_EQ(cast.entryOfSlot[2], std::nullopt);
}

// A record holding Kefka's last form is shown out of the party, setup or none (scene_init :41314-41327).
TEST(MatchTheCast, KefkasLastFormIsShownOutOfTheParty) {
    BattleState state = seatedUnder({CharacterPropId::TERRA, CharacterPropId::KEFKA_7}, std::nullopt);
    battle::showTheParty(state);
    EXPECT_EQ(state.slotsShownInTheParty, BattlerSet::allCharacters().without(BattlerSet::of(kSecond)));
}

// Two enemy entries matched to two slots: `sta $2f47` leaves the last one's slot alone (:41389-41391).
TEST(MatchTheCast, TheLastEnemyEntryMatchedIsTheEnemyShown) {
    const BattleState state = seatedUnder({CharacterPropId::TERRA, CharacterPropId::LOCKE}, std::nullopt);
    const CharAiSetup setup = setupOf(CharAiFlags::none(), {castEntry(CharacterPropId::TERRA, kEnemyBit, kNoPlace),
                                                            castEntry(CharacterPropId::LOCKE, kEnemyBit, kNoPlace),
                                                            CharAiSlot::unused(), CharAiSlot::unused()});
    EXPECT_EQ(battle::matchTheCast(state, setup).shownAsAnEnemy, kSecond);
}

// A hidden party's unused entry 1 sets nothing and its used entry 2 goes to slot 2, where the battle seats that cast
// member in slot 1, the first empty one (InitParty :7820-7826).
TEST(MatchTheCast, AHiddenPartysEntryGoesToItsOwnSlotWhereverTheBattleSeatsIt) {
    const BattleState state;
    const CharAiSetup setup =
        setupOf(CharAiFlags::hideParty(), {castEntry(CharacterPropId::TERRA, 0, kNoPlace), CharAiSlot::unused(),
                                           castEntry(CharacterPropId::LOCKE, kNotInPartyBit, 10, 20),
                                           CharAiSlot::unused()});
    const MatchedCast cast = battle::matchTheCast(state, setup);
    EXPECT_EQ(cast.entryOfSlot[1], std::nullopt);
    EXPECT_EQ(cast.entryOfSlot[2], 2u);
    EXPECT_EQ(cast.shownOutOfTheParty, BattlerSet::of(kThird));
}

// Two entries naming one actor go to the same slot; the second's place stands (:41397-41409).
TEST(MatchTheCast, TwoEntriesNamingOneActorTakeTheSecondsPlace) {
    const BattleState state = seatedUnder({CharacterPropId::TERRA}, std::nullopt);
    const CharAiSetup setup = setupOf(CharAiFlags::none(), {castEntry(CharacterPropId::TERRA, 0, 10, 20),
                                                            castEntry(CharacterPropId::TERRA, 0, 30, 40),
                                                            CharAiSlot::unused(), CharAiSlot::unused()});
    EXPECT_EQ(battle::matchTheCast(state, setup).entryOfSlot[0], 1u);
}

// A later entry with no place leaves the place an earlier one laid (:41400-41402).
TEST(MatchTheCast, ALaterEntryWithNoPlaceLeavesTheEarliersPlace) {
    const BattleState state = seatedUnder({CharacterPropId::TERRA}, std::nullopt);
    const CharAiSetup setup = setupOf(CharAiFlags::none(), {castEntry(CharacterPropId::TERRA, 0, 10, 20),
                                                            castEntry(CharacterPropId::TERRA, kEnemyBit, kNoPlace),
                                                            CharAiSlot::unused(), CharAiSlot::unused()});
    const MatchedCast cast = battle::matchTheCast(state, setup);
    EXPECT_EQ(cast.entryOfSlot[0], 0u);
    EXPECT_EQ(cast.shownAsAnEnemy, kFirst);
}

// The shown party's walk ends at the first unused entry (:41375-41377): an entry after it is matched to nothing.
TEST(MatchTheCast, AShownPartysWalkEndsAtTheFirstUnusedEntry) {
    const BattleState state = seatedUnder({CharacterPropId::TERRA, CharacterPropId::LOCKE}, std::nullopt);
    const CharAiSetup setup = setupOf(CharAiFlags::none(), {castEntry(CharacterPropId::TERRA, 0, kNoPlace),
                                                            CharAiSlot::unused(),
                                                            castEntry(CharacterPropId::LOCKE, kEnemyBit, 10, 20),
                                                            CharAiSlot::unused()});
    const MatchedCast cast = battle::matchTheCast(state, setup);
    EXPECT_EQ(cast.entryOfSlot[0], 0u);
    EXPECT_EQ(cast.entryOfSlot[1], std::nullopt);
    EXPECT_EQ(cast.shownAsAnEnemy, std::nullopt);
}

// --- the HUD's lines ----------------------------------------------------------------------------------------

// InitCharMenuOrder :2075-2127: the slots with a graphics index, shown in the party and not as the enemy, in slot
// order from line 0.
TEST(HudLineOrder, TheShownSlotsTakeTheLinesInSlotOrder) {
    BattleState state = seatedUnder({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR},
                                    std::nullopt);
    battle::showTheParty(state);
    EXPECT_EQ(battle::hudLineOrder(state), (std::vector<int>{0, 1, 2}));
    state.at(kSecond).graphics.reset();
    EXPECT_EQ(battle::hudLineOrder(state), (std::vector<int>{0, 2}));
}

// A seat no record holds has no graphics index (:2090-2092) and no line.
TEST(HudLineOrder, ASeatNoRecordHoldsHasNoLine) {
    BattleState state = seatedUnder({CharacterPropId::SABIN, CharacterPropId::CYAN, CharacterPropId::TERRA},
                                    CharAiId::KEFKA_IMP_CAMP_1);
    battle::showTheParty(state);
    EXPECT_EQ(battle::hudLineOrder(state), (std::vector<int>{0, 1, 2}));
}

// The enemy shown and a slot shown out of the party have no line (:2084-2089).
TEST(HudLineOrder, TheEnemyShownAndASlotOutOfThePartyHaveNoLine) {
    BattleState state = seatedUnder({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR},
                                    std::nullopt);
    battle::showTheParty(state);
    state.slotShownAsAnEnemy = kFirst;
    EXPECT_EQ(battle::hudLineOrder(state), (std::vector<int>{1, 2}));
    state.slotsShownInTheParty.remove(kThird);
    EXPECT_EQ(battle::hudLineOrder(state), (std::vector<int>{1}));
}

// A setup that hides names leaves no line at all (:2122-2126).
TEST(HudLineOrder, ASetupHidingNamesLeavesNoLine) {
    BattleState state = seatedUnder({CharacterPropId::TERRA, CharacterPropId::LOCKE}, std::nullopt);
    state.scriptedSetup = CharAiId::TERRA_FLASHBACK;
    battle::showTheParty(state);
    EXPECT_TRUE(battle::hudLineOrder(state).empty());
}

// --- the places a setup's cast stands on ----------------------------------------------------------------------------

// A seat no record holds is matched to no entry, so it stands on its own slot's place, not the setup's (scene_init
// leaves w7e6246 $FFFF for it, :41241-41251).
TEST(CastPlaces, ASeatNoRecordHoldsStandsOnItsOwnSlotsPlace) {
    BattleState state = seatedUnder({CharacterPropId::SABIN, CharacterPropId::CYAN, CharacterPropId::TERRA},
                                    CharAiId::KEFKA_IMP_CAMP_1);
    battle::showTheParty(state);
    battle::layOutParty(state);
    EXPECT_EQ(state.castPlaces[3], std::nullopt);
    const battle::PartyPlace own = battle::partyPlace(state.battleType, 3, state.at(kFourth).backRow, false, false);
    EXPECT_EQ(state.at(kFourth).partyPlace.angle, own.angle);
    EXPECT_EQ(state.at(kFourth).partyPlace.y, own.y);
}

// A cast member a record holds stands on the entry's place: twice its x past the angle's base, twice its y.
TEST(CastPlaces, ACastMemberWithARecordStandsOnTheEntrysPlace) {
    BattleState state = battleWithParty({CharacterPropId::SABIN, CharacterPropId::CYAN, CharacterPropId::TERRA});
    state.party.characters[9] = startingRecord(CharacterPropId::KEFKA_1);
    battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    state.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1;
    battle::showTheParty(state);
    battle::layOutParty(state);
    const CharAiSlot& entry = charAiSetup(CharAiId::KEFKA_IMP_CAMP_1).slots[0];
    ASSERT_TRUE(entry.hasPlace());
    EXPECT_EQ(state.at(kFourth).partyPlace.angle, 2 * entry.x + battle::kCastAngleBase);
    EXPECT_EQ(state.at(kFourth).partyPlace.y, 2 * entry.y);
}

// The party stands on the train's places by the background shown, not the battle's (InitCharGfxMain :8205-8208): a
// setup naming its own background over a train background takes the party off the train.
TEST(CastPlaces, TheTrainsPlacesFollowTheBackgroundShown) {
    BattleState state = seatedUnder({CharacterPropId::TERRA, CharacterPropId::LOCKE}, std::nullopt);
    state.backgroundShown = BattleBackgroundId::MAGITEK_TRAIN;
    battle::showTheParty(state);
    battle::layOutParty(state);
    const int onTheTrain = state.at(kFirst).partyPlace.y;
    state.scriptedSetup = CharAiId::TERRA_FLASHBACK;
    battle::showTheParty(state);
    battle::layOutParty(state);
    const battle::PartyPlace offTheTrain = battle::partyPlace(state.battleType, 0, false, false, false);
    ASSERT_NE(onTheTrain, offTheTrain.y);
    EXPECT_EQ(state.at(kFirst).partyPlace.y, offTheTrain.y);
}

// --- the scene across a formation change ------------------------------------------------------------------------

// A plain formation change runs no scene setup (GfxCmd_12 :22118-22167 runs neither _c10fe0, scene_init nor
// InitCharMenuOrder), where the battle program copies the new formation's setup bytes (Cmd_20 battle_main.asm:13217,
// LoadBattleProp :7973-7977): with the setup in force gone, the scene the start kept — the slots shown, the enemy
// shown, the cast's places, the hidden lines and the background shown — stands, and the party stands where it did.
TEST(ShownParty, AFormationChangeLeavesTheScene) {
    BattleState state = battleWithParty({CharacterPropId::SABIN, CharacterPropId::CYAN, CharacterPropId::TERRA});
    state.party.characters[9] = startingRecord(CharacterPropId::KEFKA_1);
    battle::placeParty(state, {.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1});
    state.scriptedSetup = CharAiId::KEFKA_IMP_CAMP_1;
    battle::showTheParty(state);
    battle::layOutParty(state);
    ASSERT_TRUE(state.castPlaces[3]);
    ASSERT_EQ(state.slotShownAsAnEnemy, kFourth);
    const BattleState started = state;

    state.scriptedSetup.reset();  // what a change to a formation with no setup writes
    battle::layOutParty(state);
    EXPECT_EQ(state.slotsShownInTheParty, started.slotsShownInTheParty);
    EXPECT_EQ(state.slotShownAsAnEnemy, started.slotShownAsAnEnemy);
    EXPECT_EQ(state.castPlaces, started.castPlaces);
    EXPECT_EQ(state.partyLinesHidden, started.partyLinesHidden);
    EXPECT_EQ(state.backgroundShown, started.backgroundShown);
    EXPECT_EQ(battle::hudLineOrder(state), battle::hudLineOrder(started));
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        EXPECT_EQ(state.at(slot).partyPlace, started.at(slot).partyPlace) << position;
    }
}

}  // namespace
}  // namespace ostinato::test
