// The start of a battle from a formation and the party, and what the game keeps when it ends:
// the formation chosen, every monster loaded from its record, the battle type, the starting
// gauges, the opening, the final battle's stages, and the writeback. Each expectation is the
// rule in battle/battle_main.asm, cited by line.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "battle/battle_hooks.h"
#include "battle/attack.h"
#include "battle/battle_layout.h"
#include "battle/battle_start.h"
#include "battle/command_executor.h"
#include "battle/party_setup.h"
#include "battle_test_support.h"
#include "data/battle_tables.h"
#include "data/char_ai.h"
#include "data/formations.h"
#include "data/item_properties.h"
#include "data/monster_items.h"
#include "data/monster_properties.h"
#include "data/monster_special_anim.h"
#include "data/rng_table.h"
#include "ostinato/text_class.h"
#include "party_test_support.h"
#include "vanilla_rom.h"

namespace ostinato::test {
namespace {

using battle::BattlerSlot;
using battle::BattleState;
using battle::BattleType;

constexpr std::size_t kMonsterNameBytes = 3840;

// A corpus holding only a monster-name table, every byte 0xFF but the eight-byte keys given.
TextCorpus monsterNames(std::initializer_list<std::pair<MonsterId, std::array<std::uint8_t, 8>>> keys) {
    std::array<std::vector<std::uint8_t>, kTextClassCount> buffers{};
    auto& names = buffers[static_cast<std::size_t>(TextClass::MONSTER_NAME)];
    names.assign(kMonsterNameBytes, 0xFF);
    for (const auto& [monster, key] : keys) {
        std::copy(key.begin(), key.end(), names.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(monster) * 8));
    }
    return TextCorpus{std::move(buffers)};
}

const TextCorpus& noNames() {
    static const TextCorpus corpus = monsterNames({});
    return corpus;
}

// No cartridge sprites: every monster but the Ghost Train measures 0 tiles across, which places it
// by its formation position alone.
const MonsterSprites& noSprites() {
    static const MonsterSprites sprites;
    return sprites;
}

// The first RNG position whose next entry lies in [low, high).
std::uint8_t positionDrawing(int low, int high) {
    for (int position = 0; position < 256; ++position) {
        const int entry = rngByte(static_cast<std::uint8_t>(position + 1));
        if (entry >= low && entry < high) {
            return static_cast<std::uint8_t>(position);
        }
    }
    ADD_FAILURE() << "no entry in [" << low << ", " << high << ")";
    return 0;
}

std::uint8_t typesOf(std::initializer_list<BattleType> types) {
    std::uint8_t mask = 0;
    for (BattleType type : types) {
        mask = static_cast<std::uint8_t>(mask | (0x10 << static_cast<int>(type)));
    }
    return mask;
}

// The first formation `wanted` accepts.
FormationId findFormation(const std::function<bool(FormationId, const Formation&, const FormationAux&)>& wanted) {
    for (const FormationEntry& entry : formations()) {
        if (wanted(entry.id, entry.record, getFormationAux(entry.id))) {
            return entry.id;
        }
    }
    ADD_FAILURE() << "no formation matches";
    return FormationId{};
}

// An ordinary battle: monsters numbered below 256, no scripted setup, not the final battle or the
// colosseum.
bool ordinary(FormationId id, const Formation& formation, const FormationAux& aux) {
    if (aux.characterAiEnabled() || id >= FormationId::UNUSED_574) {
        return false;
    }
    for (const auto& final : kFinalBattleFormations) {
        if (final == id) return false;
    }
    bool any = false;
    for (std::size_t slot = 0; slot < 6; ++slot) {
        if (formation.slotEmpty(slot)) continue;
        if (static_cast<int>(formation.monsterId(slot)) >= 256) return false;
        any = true;
    }
    return any;
}

battle::BattleStart startFor(FormationId formation) {
    battle::BattleStart start;
    start.formation = FormationRef::of(formation);
    return start;
}

game::Party threeMembers() {
    return battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR}).party;
}

// --- the formation -------------------------------------------------------------------------------

TEST(StartFormation, ARandomizedFormationAddsTheLowTwoBitsOfOneDraw) {
    // LoadBattleProp, :7956-7965: Rand & 3 added to the formation.
    for (std::uint8_t position : {std::uint8_t{0}, std::uint8_t{20}, std::uint8_t{77}, std::uint8_t{200}}) {
        BattleState state;
        state.rng = battle::BattleRng(position);
        const FormationId chosen = battle::chooseFormation(state, FormationRef::of(FormationId::LOBO, true));
        EXPECT_EQ(static_cast<int>(chosen),
                  static_cast<int>(FormationId::LOBO) + (rngByte(static_cast<std::uint8_t>(position + 1)) & 3));
        EXPECT_EQ(state.rng.position(), static_cast<std::uint8_t>(position + 1));
    }
}

TEST(StartFormation, AFormationAskedPlainlyDrawsNothing) {
    BattleState state;
    EXPECT_EQ(battle::chooseFormation(state, FormationRef::of(FormationId::LOBO)), FormationId::LOBO);
    EXPECT_EQ(state.rng.position(), 0);
}

TEST(StartFormation, EachConditionalBattleSwitchReplacesItsFormation) {
    // :7943-7955: row n of CondBattle answers switch 48 + n.
    for (std::size_t row = 0; row < 8; ++row) {
        const ConditionalBattle& conditional = getConditionalBattle(row);
        BattleState off;
        EXPECT_EQ(battle::chooseFormation(off, conditional.trigger), conditional.trigger.formationId()) << row;
        BattleState on;
        on.switches.set(game::kConditionalBattleSwitches + static_cast<int>(row));
        const FormationRef expected = conditional.replacement;
        const FormationId chosen = battle::chooseFormation(on, conditional.trigger);
        if (!expected.randomizePlus3()) {
            EXPECT_EQ(chosen, expected.formationId()) << row;
        }
    }
}

// --- the monsters --------------------------------------------------------------------------------

TEST(StartMonsters, EveryMonsterLoadsItsRecord) {
    // LoadMonsterProp :7307-7436, LoadRageProp :7504-7550, FixImmuneStatus :6359-6380 — all 384.
    for (const MonsterPropertiesEntry& entry : monsterProperties()) {
        const MonsterProperties& record = entry.record;
        BattleState state;
        battle::NullExecutor executor;
        const BattlerSlot slot = BattlerSlot::monster(0);
        battle::loadMonster(state, executor, slot, entry.id, noNames());
        const battle::Battler& monster = state.at(slot);
        SCOPED_TRACE(static_cast<int>(entry.id));

        EXPECT_EQ(monster.monster, entry.id);
        // :7310-7312: the monster it fights as, the word its special attack is named for.
        EXPECT_EQ(monster.fightsAs, entry.id);
        EXPECT_EQ(monster.aiScript, static_cast<std::uint16_t>(entry.id));
        EXPECT_EQ(monster.hp, record.hp);
        EXPECT_EQ(monster.maxHp, record.hp);
        EXPECT_EQ(monster.mp, record.mp);
        EXPECT_EQ(monster.maxMp, record.mp);
        EXPECT_EQ(monster.defense, record.defense);
        EXPECT_EQ(monster.magicDefense, record.magicDefense);
        EXPECT_EQ(monster.experience, record.experience);
        EXPECT_EQ(monster.gold, record.gold);
        EXPECT_EQ(monster.level, record.level);
        EXPECT_EQ(monster.speed, record.speed);
        EXPECT_EQ(monster.weaponHand.battlePower, record.attackPower);
        EXPECT_EQ(monster.weaponHand.hitRate, record.hitRate);
        EXPECT_EQ(monster.weaponHand.item, record.attackGraphic);
        EXPECT_EQ(monster.evadeFactor, battle::hitCheckFactor(record.evade));
        EXPECT_EQ(monster.magicBlockFactor, battle::hitCheckFactor(record.magicBlock));
        // :7385-7392: max HP / 512 + 16, at most 40.
        EXPECT_EQ(monster.stamina, std::min(40, 16 + record.hp / 512));
        // AddHalf :11864-11873: half again, at most 255.
        EXPECT_EQ(monster.magicPower, std::min(255, record.magicPower + record.magicPower / 2));
        EXPECT_GE(monster.vigor, 56);
        EXPECT_LE(monster.vigor, 63);

        EXPECT_EQ(monster.rareSteal, getMonsterItems(entry.id).rareSteal);
        EXPECT_EQ(monster.commonSteal, getMonsterItems(entry.id).commonSteal);
        EXPECT_EQ(monster.specialAttack.packed, record.specialAttack.packed);
        EXPECT_EQ(monster.specialAttackAnimation, monsterSpecialAnim(entry.id));
        EXPECT_EQ(monster.metamorph.packed, record.metamorph.packed);
        EXPECT_EQ(monster.monsterFlags.bits, record.battleFlags.bits);
        EXPECT_EQ(monster.human, record.traitFlags.has(MonsterTraitFlag::HUMAN));
        EXPECT_EQ(monster.undead, record.traitFlags.has(MonsterTraitFlag::UNDEAD));
        EXPECT_EQ(monster.diesAtZeroMp, record.traitFlags.has(MonsterTraitFlag::DIES_AT_ZERO_MP));
        EXPECT_EQ(monster.nameHidden, record.traitFlags.has(MonsterTraitFlag::DONT_DISPLAY_NAME));
        EXPECT_EQ(monster.impCritical, record.traitFlags.has(MonsterTraitFlag::IMP_CRITICAL));
        EXPECT_EQ(monster.elementsWeak.bits, record.weakElements.bits);
        EXPECT_EQ(monster.elementsAbsorbed.bits, record.absorbElements.bits);
        EXPECT_EQ(monster.elementsNullified.bits, record.nullifyElements.bits);

        // The status bytes, read as the loader reads them.
        const auto& b = record.innateStatuses.bytes;
        const std::uint8_t flying = b[2] & 0x01;
        const StatusSet innate{{b[0], b[1], static_cast<std::uint8_t>(b[2] & 0xFE),
                                static_cast<std::uint8_t>((b[3] | (flying << 7)) & 0x84)}};
        EXPECT_EQ(monster.statusesToSet.bytes, innate.bytes);
        const StatusSet held{{0, b[1], static_cast<std::uint8_t>(b[2] & 0xFE), static_cast<std::uint8_t>(flying << 7)}};
        EXPECT_EQ(monster.equipmentStatuses.bytes, held.bytes);
        EXPECT_EQ(monster.triggers.monsterRunic, (b[3] & 0x02) != 0);
        EXPECT_EQ(monster.triggers.piranha, (b[3] & 0x80) != 0);
        EXPECT_EQ(monster.relicEffects4.has(RelicEffect4::PROTECT_WEAK_ALLIES), (b[3] & 0x01) != 0);

        std::array<std::uint8_t, 4> inflictable{static_cast<std::uint8_t>(~record.blockedStatuses.bytes[0]),
                                                static_cast<std::uint8_t>(~record.blockedStatuses.bytes[1]),
                                                static_cast<std::uint8_t>(~record.blockedStatuses.bytes[2]), 0xFF};
        EXPECT_EQ(monster.instantDeathProtected, (inflictable[0] & 0x80) == 0);
        inflictable[0] = static_cast<std::uint8_t>(inflictable[0] | 0x80);
        if (record.nullifyElements.has(Element::POISON)) {
            inflictable[0] = static_cast<std::uint8_t>(inflictable[0] & ~0x04);
        }
        EXPECT_EQ(monster.inflictableStatuses.bytes, inflictable);
    }
}

// A hand no load, no Rage and no refresh wrote holds the start's zero fill, item 0 (InitBattle :6056-6060): a
// loaded monster's off hand (LoadMonsterProp :7395-7396 writes the main hand alone), both hands of a slot the
// formation leaves empty, and both of a seat no one sits in (InitChars :6204-6206 refreshes no empty seat).
TEST(BattleStart, AHandNothingWroteHoldsTheStartsFill) {
    const FormationId formation = findFormation([](FormationId id, const Formation& record, const FormationAux& aux) {
        bool leavesASlot = false;
        for (std::size_t slot = 0; slot < 6; ++slot) {
            leavesASlot = leavesASlot || record.slotEmpty(slot);
        }
        return leavesASlot && ordinary(id, record, aux);
    });
    battle::NullExecutor executor;
    const BattleState state = battle::startBattle(startFor(formation), threeMembers(), {}, noNames(), noSprites(), executor);
    const Formation& record = getFormation(formation);
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        const battle::Battler& slot = state.at(BattlerSlot::monster(position));
        SCOPED_TRACE(position);
        if (record.slotEmpty(static_cast<std::size_t>(position))) {
            EXPECT_EQ(slot.weaponHand.item, battle::kHandItemFilled);
        } else {
            EXPECT_EQ(slot.weaponHand.item, getMonsterProperties(*slot.monster).attackGraphic);
        }
        EXPECT_EQ(slot.shieldHand.item, battle::kHandItemFilled);
    }
    const battle::Battler& emptySeat = state.at(BattlerSlot::character(3));
    ASSERT_FALSE(emptySeat.actor.has_value());
    EXPECT_EQ(emptySeat.weaponHand.item, battle::kHandItemFilled);
    EXPECT_EQ(emptySeat.shieldHand.item, battle::kHandItemFilled);
}

// The start neither reads nor writes $7F:1630-$7F:1633: the battle holds what the start holds there.
TEST(BattleStart, TheUpperPlanesOfTheEquipmentRowsAreCarriedIntoTheBattle) {
    battle::BattleStart start = startFor(FormationId::LOBO);
    start.pastTheRecords.upperPlanesOfTheEquipmentRows = {0x12, 0x34, 0x56, 0x78};
    battle::NullExecutor executor;
    const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.pastTheRecords.upperPlanesOfTheEquipmentRows, start.pastTheRecords.upperPlanesOfTheEquipmentRows);
}

// A seat no record holds has no graphics: the battle writes a member's graphics only where a record holds its
// actor (InitParty :7872-7887), so the seat keeps the start's fill ($FF), as a seat no one sits in does.
TEST(BattleStart, ASeatNoRecordHoldsHasNoGraphics) {
    // The Vargas setup seats Sabin in the second slot with his own sprite; no record holds him here.
    BattleState state = battleWithParty({CharacterPropId::EDGAR});
    battle::placeParty(state, {.scriptedSetup = CharAiId::VARGAS});
    const battle::Battler& sabin = state.at(BattlerSlot::character(1));
    ASSERT_TRUE(sabin.actor.has_value());
    ASSERT_FALSE(sabin.record.has_value());
    EXPECT_EQ(sabin.graphics, std::nullopt);
    EXPECT_EQ(state.at(BattlerSlot::character(0)).graphics, state.party.characters[0].graphics);
    EXPECT_EQ(state.at(BattlerSlot::character(3)).graphics, std::nullopt);
}

// The setup in force is the formation's own when it turns one on (LoadBattleProp :7973-7977), none when it turns
// none on, and Gau's coming back when he does, written over the formation's bytes (InitParty :7786-7792).
TEST(BattleStart, TheSetupInForceIsTheFormationsOrGaus) {
    battle::NullExecutor executor;
    const FormationId plain = findFormation(ordinary);
    EXPECT_EQ(battle::startBattle(startFor(plain), threeMembers(), {}, noNames(), noSprites(), executor).scriptedSetup,
              std::nullopt);

    const FormationId withASetup = findFormation([](FormationId, const Formation&, const FormationAux& aux) {
        return aux.characterAiEnabled() && static_cast<CharAiId>(aux.characterAiIndex()) == CharAiId::VARGAS;
    });
    EXPECT_EQ(battle::startBattle(startFor(withASetup), threeMembers(), {}, noNames(), noSprites(), executor).scriptedSetup,
              CharAiId::VARGAS);

    // Gau comes back to a formation leaving the last monster slot empty, over whatever setup it turns on.
    const FormationId roomForGau = findFormation([](FormationId id, const Formation& record, const FormationAux& aux) {
        return record.slotEmpty(battle::kMonsterSlots - 1) && ordinary(id, record, aux);
    });
    game::Party party = threeMembers();
    party.characters[7] = startingRecord(CharacterPropId::GAU);
    battle::BattleStart veldt = startFor(roomForGau);
    veldt.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/true, /*onTheVeldt=*/true, false);
    const BattleState gau = battle::startBattle(veldt, party, {}, noNames(), noSprites(), executor);
    ASSERT_EQ(gau.at(BattlerSlot::character(3)).actor, CharacterPropId::GAU);
    EXPECT_EQ(gau.scriptedSetup, CharAiId::GAU_VELDT);
    EXPECT_EQ(gau.slotShownAsAnEnemy, BattlerSlot::character(3));
}

// A formation change runs LoadBattleProp again (Cmd_20 :13217), whose copy of the new formation's bytes replaces the
// setup in force, Gau's coming back included (:7973-7977). The graphics program's answer runs no scene setup
// (GfxCmd_12 btlgfx_main.asm:22118-22167), so the scene the start kept stands.
TEST(BattleStart, AFormationChangeTakesTheNewFormationsSetup) {
    battle::NullExecutor executor;
    BattleState state = battle::startBattle(startFor(findFormation(ordinary)), threeMembers(), {}, noNames(),
                                            noSprites(), executor);
    state.scriptedSetup = CharAiId::GAU_VELDT;
    const BattleState started = state;
    const auto expectTheSceneStands = [&](const BattleState& changed) {
        EXPECT_EQ(changed.slotsShownInTheParty, started.slotsShownInTheParty);
        EXPECT_EQ(changed.slotShownAsAnEnemy, started.slotShownAsAnEnemy);
        EXPECT_EQ(changed.castPlaces, started.castPlaces);
        EXPECT_EQ(changed.partyLinesHidden, started.partyLinesHidden);
        EXPECT_EQ(changed.backgroundShown, started.backgroundShown);
    };
    battle::changeFormation(state, executor, findFormation(ordinary), battle::MonsterHp::FromRecord, noNames(),
                            noSprites());
    EXPECT_EQ(state.scriptedSetup, std::nullopt);
    expectTheSceneStands(state);

    const FormationId vargas = findFormation([](FormationId, const Formation&, const FormationAux& aux) {
        return aux.characterAiEnabled() && static_cast<CharAiId>(aux.characterAiIndex()) == CharAiId::VARGAS;
    });
    battle::changeFormation(state, executor, vargas, battle::MonsterHp::FromRecord, noNames(), noSprites());
    EXPECT_EQ(state.scriptedSetup, CharAiId::VARGAS);
    expectTheSceneStands(state);
}

TEST(StartMonsters, VigorIsFiftySixPlusTheLowThreeBitsOfOneDraw) {
    // :7427-7431.
    for (std::uint8_t position : {std::uint8_t{0}, std::uint8_t{9}, std::uint8_t{128}}) {
        BattleState state;
        battle::NullExecutor executor;
        state.rng = battle::BattleRng(position);
        battle::loadMonster(state, executor, BattlerSlot::monster(2), MonsterId::LOBO, noNames());
        EXPECT_EQ(state.at(BattlerSlot::monster(2)).vigor,
                  56 + (rngByte(static_cast<std::uint8_t>(position + 1)) & 7));
        EXPECT_EQ(state.rng.position(), static_cast<std::uint8_t>(position + 1));
    }
}

TEST(StartMonsters, StaminaStopsAtForty) {
    // :7385-7392: the high byte halved stops at 23 with the carry set, so 23 + 16 + 1 = 40, the
    // same as 24 + 16.
    bool sawCap = false;
    for (const MonsterPropertiesEntry& entry : monsterProperties()) {
        if (entry.record.hp >= 25 * 512) {
            BattleState state;
            battle::NullExecutor executor;
            battle::loadMonster(state, executor, BattlerSlot::monster(0), entry.id, noNames());
            EXPECT_EQ(state.at(BattlerSlot::monster(0)).stamina, 40);
            sawCap = true;
        }
    }
    EXPECT_TRUE(sawCap);
}

TEST(StartMonsters, AFirstStrikeMonsterOnTheFieldActsBeforeAnyone) {
    // CheckFirstStrike :7483-7498 and :7424-7426: the gauge full and stopped, the advance wait as
    // good as done, in the advance-wait line, and the battle menus shut.
    const auto first = std::find_if(monsterProperties().begin(), monsterProperties().end(), [](const auto& entry) {
        return entry.record.battleFlags.has(MonsterBattleFlag::FIRST_STRIKE);
    });
    ASSERT_NE(first, monsterProperties().end());
    for (bool present : {true, false}) {
        BattleState state;
        battle::NullExecutor executor;
        const BattlerSlot slot = BattlerSlot::monster(1);
        state.at(slot).present = present;
        battle::loadMonster(state, executor, slot, first->id, noNames());
        const battle::Battler& monster = state.at(slot);
        EXPECT_EQ(monster.gauge.isFull(), present);
        EXPECT_EQ(monster.atbStopped, present);
        EXPECT_EQ(state.advanceWaitQueue.contains(slot), present);
        EXPECT_EQ(state.menusDisabled, present);
        if (present) {
            EXPECT_EQ(monster.advanceWaitCounter >> 8, 0xFF);
        }
    }
}

TEST(StartMonsters, MonstersOfOneNameShareTheHighestSlotsLine) {
    // :7325-7359: the first slot from the last whose loaded monster's name matches.
    const std::array<std::uint8_t, 8> guard{1, 2, 3, 4, 5, 6, 7, 8};
    const std::array<std::uint8_t, 8> other{8, 7, 6, 5, 4, 3, 2, 1};
    const TextCorpus text = monsterNames({{MonsterId{10}, guard}, {MonsterId{20}, guard}, {MonsterId{30}, other}});
    BattleState state;
    battle::NullExecutor executor;
    battle::loadMonster(state, executor, BattlerSlot::monster(5), MonsterId{10}, text);
    battle::loadMonster(state, executor, BattlerSlot::monster(3), MonsterId{20}, text);
    battle::loadMonster(state, executor, BattlerSlot::monster(1), MonsterId{30}, text);
    EXPECT_EQ(state.at(BattlerSlot::monster(5)).nameGroup, MonsterId{10});
    EXPECT_EQ(state.at(BattlerSlot::monster(3)).nameGroup, MonsterId{10});
    EXPECT_EQ(state.at(BattlerSlot::monster(1)).nameGroup, MonsterId{30});
}

TEST(StartMonsters, DoomGazeComesBackWithTheHpHeFledWith) {
    // :7378-7384.
    for (std::uint16_t remembered : {std::uint16_t{0}, std::uint16_t{1234}}) {
        BattleState state;
        battle::NullExecutor executor;
        state.startingFormation = FormationId::DOOM_GAZE;
        state.switches.setDoomGazeHp(remembered);
        battle::loadMonster(state, executor, BattlerSlot::monster(0), MonsterId::DOOM_GAZE, noNames());
        const auto& record = getMonsterProperties(MonsterId::DOOM_GAZE);
        EXPECT_EQ(state.doomGaze, BattlerSlot::monster(0));
        EXPECT_EQ(state.at(BattlerSlot::monster(0)).hp, remembered == 0 ? record.hp : remembered);
        EXPECT_EQ(state.at(BattlerSlot::monster(0)).maxHp, record.hp);
    }
}

class StartMonstersOnTheCartridge : public ::testing::Test {
protected:
    inline static IngestedCartridge cartridge_;
    static void SetUpTestSuite() { cartridge_ = ingestVanilla(); }
};

TEST_F(StartMonstersOnTheCartridge, EnglishNamesAreComparedEightBytesApartInTenByteRecords) {
    // :7319-7359 read the name table with an eight-byte stride; the English table's records are
    // ten bytes. Monsters with the same English name are therefore counted on separate lines
    // unless the eight bytes at their own offsets happen to match (docs/Bugs.md).
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    const TextCorpus& text = cartridge_.content->text;
    std::optional<std::pair<MonsterId, MonsterId>> sameName;
    for (int a = 0; a < 384 && !sameName; ++a) {
        for (int b = a + 1; b < 384 && !sameName; ++b) {
            const auto nameA = text.monsterName(static_cast<MonsterId>(a));
            const auto nameB = text.monsterName(static_cast<MonsterId>(b));
            const auto raw = text.rawBytes(TextClass::MONSTER_NAME);
            const bool sameRecord = std::equal(nameA.begin(), nameA.end(), nameB.begin(), nameB.end());
            const bool sameWindow = std::equal(raw.begin() + a * 8, raw.begin() + a * 8 + 8, raw.begin() + b * 8);
            if (sameRecord && !sameWindow) {
                sameName = std::pair{static_cast<MonsterId>(a), static_cast<MonsterId>(b)};
            }
        }
    }
    ASSERT_TRUE(sameName.has_value());
    BattleState state;
    battle::NullExecutor executor;
    battle::loadMonster(state, executor, BattlerSlot::monster(5), sameName->first, text);
    battle::loadMonster(state, executor, BattlerSlot::monster(4), sameName->second, text);
    EXPECT_EQ(state.at(BattlerSlot::monster(4)).nameGroup, sameName->second);
}

// --- the battle type -----------------------------------------------------------------------------

TEST(StartBattleType, TheRatesFavorFrontAttacksAndCountSideFirst) {
    // ChooseBattleType :7556-7578 with RandBitWithRate :13525-13545 and row 4 of RandBitRateTbl
    // (30, 7, 7, 207): each possible type takes its weight + 1, side then pincer, back, front, and
    // RandA(total) picks the first band the draw is below. All four possible: 31, 39, 47, 255.
    for (int position = 0; position < 256; ++position) {
        BattleState state;
        state.allyCount = 3;
        state.rng = battle::BattleRng(static_cast<std::uint8_t>(position));
        const int roll = (rngByte(static_cast<std::uint8_t>(position + 1)) * 255) >> 8;
        const BattleType expected = roll < 31   ? BattleType::Side
                                    : roll < 39 ? BattleType::Pincer
                                    : roll < 47 ? BattleType::Back
                                                : BattleType::Front;
        EXPECT_EQ(battle::chooseBattleType(state, typesOf({BattleType::Front, BattleType::Back, BattleType::Pincer,
                                                           BattleType::Side})),
                  expected)
            << position;
    }
}

TEST(StartBattleType, ASingleTypeIsAlwaysChosenAndStillDraws) {
    for (BattleType only : {BattleType::Front, BattleType::Back, BattleType::Pincer, BattleType::Side}) {
        BattleState state;
        state.allyCount = 1;
        state.partyRelicEffects2.set(RelicEffect2::PREVENT_BACK_PINCER);
        EXPECT_EQ(battle::chooseBattleType(state, typesOf({only})), only);
        EXPECT_EQ(state.rng.position(), 1);
    }
}

TEST(StartBattleType, FewerThanThreeAlliesRuleOutSideAttacks) {
    // :7567-7574.
    for (int position = 0; position < 256; ++position) {
        BattleState state;
        state.allyCount = 2;
        state.rng = battle::BattleRng(static_cast<std::uint8_t>(position));
        EXPECT_NE(battle::chooseBattleType(state, typesOf({BattleType::Front, BattleType::Side})), BattleType::Side);
    }
}

TEST(StartBattleType, ABackGuardRulesOutPincerAndBackAttacks) {
    // :7557-7566.
    for (int position = 0; position < 256; ++position) {
        BattleState state;
        state.allyCount = 3;
        state.partyRelicEffects2.set(RelicEffect2::PREVENT_BACK_PINCER);
        state.rng = battle::BattleRng(static_cast<std::uint8_t>(position));
        const BattleType type = battle::chooseBattleType(
            state, typesOf({BattleType::Front, BattleType::Back, BattleType::Pincer, BattleType::Side}));
        EXPECT_NE(type, BattleType::Back);
        EXPECT_NE(type, BattleType::Pincer);
    }
}

TEST(StartBattleType, PreemptiveStrikesComeOneTimeInEightInAFrontAttack) {
    // InitBattleType_00/03 :7621-7641: Rand below X × 4 | 32, X the battle type doubled for the jump
    // table (:7590-7592) — 32 front, 56 side — doubled by a Gale Hairpin.
    const FormationAux& aux = getFormationAux(FormationId::LOBO);
    ASSERT_FALSE(aux.preemptiveDisabled());
    for (BattleType type : {BattleType::Front, BattleType::Side}) {
        for (bool galeHairpin : {false, true}) {
            const int chance = (32 | 2 * static_cast<int>(type) * 4) * (galeHairpin ? 2 : 1);
            for (int position = 0; position < 256; ++position) {
                BattleState state;
                state.battleType = type;
                if (galeHairpin) state.partyRelicEffects2.set(RelicEffect2::RAISE_PREEMPTIVE_RATE);
                state.rng = battle::BattleRng(static_cast<std::uint8_t>(position));
                battle::applyBattleType(state, aux);
                EXPECT_EQ(state.preemptive, rngByte(static_cast<std::uint8_t>(position + 1)) < chance);
            }
        }
    }
}

TEST(StartBattleType, NoPreemptiveStrikeWhileMenusAreShutOrTheFormationForbidsIt) {
    // :7623-7627: no draw either.
    const FormationAux forbids = getFormationAux(findFormation(
        [](FormationId, const Formation&, const FormationAux& aux) { return aux.preemptiveDisabled(); }));
    for (bool menusShut : {true, false}) {
        BattleState state;
        state.menusDisabled = menusShut;
        state.rng = battle::BattleRng(positionDrawing(0, 1));
        battle::applyBattleType(state, menusShut ? getFormationAux(FormationId::LOBO) : forbids);
        EXPECT_FALSE(state.preemptive);
        EXPECT_EQ(state.rng.position(), positionDrawing(0, 1));
    }
}

TEST(StartBattleType, BackAndPincerAttacksMoveTheRows) {
    // InitBattleType_01/02 :7646-7666: a pincer puts everyone in the front row, a back attack
    // swaps every row; both set the back-attack flag, and anything but a front attack keeps Gau
    // away (:7585-7589).
    const FormationAux& aux = getFormationAux(FormationId::LOBO);
    for (BattleType type : {BattleType::Back, BattleType::Pincer}) {
        BattleState state;
        state.battleType = type;
        state.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/true, false, false);
        state.at(BattlerSlot::character(0)).backRow = true;
        battle::applyBattleType(state, aux);
        EXPECT_EQ(state.at(BattlerSlot::character(0)).backRow, false);
        EXPECT_EQ(state.at(BattlerSlot::character(1)).backRow, type == BattleType::Back);
        EXPECT_TRUE(state.backAttack);
        EXPECT_FALSE(state.fieldFlags.gauMayAppear());
    }
}

// --- the starting gauges -------------------------------------------------------------------------

// Two party members and two monsters at speed `speed`, every gauge unset.
BattleState gaugesToFill(std::uint8_t speed) {
    BattleState state;
    for (BattlerSlot slot : {BattlerSlot::character(0), BattlerSlot::character(1), BattlerSlot::monster(0),
                             BattlerSlot::monster(1)}) {
        state.at(slot).present = true;
        state.at(slot).speed = speed;
    }
    return state;
}

// The meter InitGauge :6228-6299 leaves, replayed from the RNG table for the same draws.
std::array<int, battle::kBattlerSlots> expectedMeters(const BattleState& before) {
    std::array<int, battle::kBattlerSlots> meters{};
    std::uint8_t position = before.rng.position();
    auto draw = [&] { return rngByte(++position); };
    int empty = 0;
    for (const auto& battler : before.battlers) empty += battler.present ? 0 : 1;
    std::vector<int> places{0, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    for (int index = battle::kBattlerSlots - 1; index >= 0; --index) {
        const int picked = (draw() * static_cast<int>(places.size())) >> 8;
        const int place = places[static_cast<std::size_t>(picked)];
        places.erase(places.begin() + picked);
        const battle::Battler& battler = before.battlers[static_cast<std::size_t>(index)];
        meters[static_cast<std::size_t>(index)] = battler.gauge.meter();
        if (battler.gauge.meter() != 0xFF) continue;
        const bool enemy = index >= battle::kPartySlots || battler.actsAsEnemy;
        auto random = [&] {
            int v = battler.speed + ((draw() * battler.speed) >> 8);
            if (v > 255) return 255;
            v += place * 8;
            if (v > 255) return 255;
            v += empty * 16;
            return std::min(v, 255);
        };
        int value;
        if (enemy) {
            value = before.preemptive || before.battleType == BattleType::Side ? 1 : random();
        } else {
            if (before.preemptive || before.battleType == BattleType::Side) continue;
            value = before.battleType == BattleType::Front ? random() : place * 8;
        }
        meters[static_cast<std::size_t>(index)] = value == 255 ? 255 : value + 1;
    }
    return meters;
}

TEST(StartGauges, EveryBattleTypeAndPreemptiveStrike) {
    for (BattleType type : {BattleType::Front, BattleType::Back, BattleType::Pincer, BattleType::Side}) {
        for (bool preemptive : {false, true}) {
            for (std::uint8_t position : {std::uint8_t{0}, std::uint8_t{60}, std::uint8_t{199}}) {
                BattleState state = gaugesToFill(40);
                state.battleType = type;
                state.preemptive = preemptive;
                state.rng = battle::BattleRng(position);
                const auto expected = expectedMeters(state);
                battle::fillStartingGauges(state);
                for (int index = 0; index < battle::kBattlerSlots; ++index) {
                    EXPECT_EQ(state.battlers[static_cast<std::size_t>(index)].gauge.meter(),
                              expected[static_cast<std::size_t>(index)])
                        << "type " << static_cast<int>(type) << " preemptive " << preemptive << " slot " << index;
                }
            }
        }
    }
}

TEST(StartGauges, APreemptiveStrikeLeavesThePartyFullAndTheMonstersNearlyEmpty) {
    // :6264-6280: the party is skipped (still unset, full at its first update); monsters get 1,
    // stored as 2.
    BattleState state = gaugesToFill(40);
    state.preemptive = true;
    battle::fillStartingGauges(state);
    EXPECT_EQ(state.at(BattlerSlot::character(0)).gauge.meter(), 0xFF);
    EXPECT_EQ(state.at(BattlerSlot::monster(0)).gauge.meter(), 2);
}

TEST(StartGauges, ABackAttackSpreadsThePartyByPlaceAlone) {
    // :6268-6273: back and pincer give a party member its place × 8, plus one.
    BattleState state = gaugesToFill(200);
    state.battleType = BattleType::Back;
    battle::fillStartingGauges(state);
    for (int position = 0; position < 2; ++position) {
        const int meter = state.at(BattlerSlot::character(position)).gauge.meter();
        EXPECT_EQ((meter - 1) % 8, 0);
        EXPECT_LE(meter, 73);
    }
}

TEST(StartGauges, ARandomStartStopsAt255AndEmptySlotsCountSixteenEach) {
    BattleState fast = gaugesToFill(250);
    battle::fillStartingGauges(fast);
    EXPECT_EQ(fast.at(BattlerSlot::monster(0)).gauge.meter(), 255);
    // Six empty slots add 96 to a speed-1 battler's start.
    BattleState slow = gaugesToFill(1);
    battle::fillStartingGauges(slow);
    EXPECT_GE(slow.at(BattlerSlot::monster(0)).gauge.meter(), 1 + 96 + 1);
}

TEST(StartGauges, AGaugeAlreadySetIsKeptAndALaterFinalStageSetsNone) {
    BattleState state = gaugesToFill(40);
    state.at(BattlerSlot::monster(1)).gauge.setMeter(0);  // first strike
    battle::fillStartingGauges(state);
    EXPECT_TRUE(state.at(BattlerSlot::monster(1)).gauge.isFull());
    // Ten places, and a random start for every unset gauge — the empty slots' too (InitGauge does
    // not look at presence): nine.
    EXPECT_EQ(state.rng.position(), 10 + 9);

    BattleState stage = gaugesToFill(40);
    stage.finalBattleScroll = 0x90;
    battle::fillStartingGauges(stage);
    for (const auto& battler : stage.battlers) EXPECT_EQ(battler.gauge.meter(), 0xFF);
    EXPECT_EQ(stage.rng.position(), 10);
}

// --- the whole start -----------------------------------------------------------------------------

TEST(StartBattle, AnOrdinaryBattleOpens) {
    const FormationId formation = findFormation(ordinary);
    battle::NullExecutor executor;
    battle::BattleStart start = startFor(formation);
    start.playTimeFrames = 17;
    const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.formation, formation);
    EXPECT_EQ(state.startingFormation, formation);
    EXPECT_FALSE(state.finalBattleChain);
    EXPECT_FALSE(state.colosseum);
    for (int position = 0; position < 3; ++position) {
        EXPECT_TRUE(state.at(BattlerSlot::character(position)).present);
    }
    const Formation& record = getFormation(formation);
    for (int position = 0; position < 6; ++position) {
        const battle::Battler& monster = state.at(BattlerSlot::monster(position));
        EXPECT_EQ(monster.present, record.isPresent(static_cast<std::size_t>(position)));
        EXPECT_EQ(monster.monster.has_value(), !record.slotEmpty(static_cast<std::size_t>(position)));
    }
    ASSERT_FALSE(state.requests.empty());
    EXPECT_TRUE(std::holds_alternative<battle::OpenBattleScene>(state.requests.back()));
    EXPECT_FALSE(state.waitingForScript.has_value());
}

TEST(StartBattle, TheRandomNumbersBeginAtFourTimesThePlayClocksFrames) {
    // :6088-6090 seeds the RNG; LoadBattleProp's randomizing draw is the first after it.
    battle::NullExecutor executor;
    for (std::uint8_t frames : {std::uint8_t{0}, std::uint8_t{13}, std::uint8_t{59}}) {
        battle::BattleStart start;
        start.formation = FormationRef::of(FormationId::LOBO, true);
        start.playTimeFrames = frames;
        const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
        EXPECT_EQ(static_cast<int>(state.formation),
                  static_cast<int>(FormationId::LOBO) + (rngByte(static_cast<std::uint8_t>(frames * 4 + 1)) & 3));
    }
}

TEST(StartBattle, TheStartLeavesTheRandomNumbersWhereItsRollsLeftThem) {
    // InitBattle's rolls are the last thing it draws before the opening (:6192-6193); the loop's first advance
    // comes as the loop is entered, after the opening's frames (BattleLoop :67-68), not at the start's end.
    battle::NullExecutor executor;
    const FormationId formation = findFormation(ordinary);
    for (std::uint8_t frames : {std::uint8_t{0}, std::uint8_t{13}, std::uint8_t{59}}) {
        battle::BattleStart start = startFor(formation);
        start.playTimeFrames = frames;
        const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
        EXPECT_EQ(state.rng.position(), positionTheStartsRollsLeave(start, state)) << "play clock frames " << int{frames} << ", battle type " << static_cast<int>(state.battleType)
            << ", preemptive " << state.preemptive << ", menus disabled " << state.menusDisabled;
    }
}

TEST(StartBattle, TheChainSawRollsFromTheEntriesTheBattleStartsWith) {
    // The byte above the random numbers' position is the field's, and the Chain Saw's roll reads the table
    // 256 × that byte past the position (Rand :12378-12384 from ToolsEffect_03 :7127): a start hands the
    // battle the entries, the RNG table's own unless it says otherwise.
    battle::NullExecutor executor;
    battle::BattleStart start = startFor(findFormation(ordinary));
    EXPECT_EQ(start.chainSawRollEntries, battle::kRngTableEntries);
    EXPECT_EQ(battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor).chainSawRollEntries,
              battle::kRngTableEntries);
    start.chainSawRollEntries.fill(0x5A);
    const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.chainSawRollEntries, start.chainSawRollEntries);
}

TEST(StartBattle, ThePlayClockCountsOnFromTheFramesTheBattleStartsAt) {
    // :6088 reads the play clock's frames for the seed; the cell goes on being stepped by the
    // graphics program's interrupt (IncGameTime, menu_common.asm:3488-3519).
    battle::NullExecutor executor;
    battle::BattleStart start = startFor(findFormation(ordinary));
    start.playTimeFrames = 41;
    const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.playClockFrames, 41);
}

TEST(StartBattle, TheFirstTimeUpdateWaitsOnTheFrameCountTheBattleStartsWith) {
    // The start zeroes the last update's frame ($3A6C, InitBattle :6056-6060) whatever the frame
    // counter ($0E, the graphics program's) holds, and the opening's sheet rounds step the counter once a
    // party slot (InitCharGfx :8497), 251 to 255: from 255 the count reads 0 and then 1 on the first
    // two frames, neither two past 0, and the third updates (UpdateBattleTime :2675-2681).
    battle::NullExecutor executor;
    battle::BattleStart start = startFor(findFormation(ordinary));
    start.frameCount = 251;
    BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.frameCount, 255);
    EXPECT_EQ(state.lastTimeUpdateFrame, 0);
    const std::uint16_t before = state.turnCounter;
    battle::tickBattleTime(state, true, executor);
    battle::tickBattleTime(state, true, executor);
    EXPECT_EQ(state.turnCounter, before);
    battle::tickBattleTime(state, true, executor);
    EXPECT_EQ(state.turnCounter, before + 1);
}

TEST(StartBattle, TheLastAttacksPhysicalFlagStartsAsWhetherTheLowestMembersStaminaIsOdd) {
    // InitChars refreshes the party from slot 3 down (:6204-6221); each refresh leaves the member's
    // stamina in $11A2 (UpdateEquip :2334-2339), whose bit 0 CheckRetal reads as the last attack's
    // physical flag (:12567-12569). The lowest seated member is refreshed last.
    battle::NullExecutor executor;
    const battle::BattleStart start = startFor(findFormation(ordinary));
    std::optional<bool> before;
    for (int raised : {0, 1}) {
        game::Party party = threeMembers();
        for (game::CharacterRecord& record : party.characters) {
            if (record.actor == CharacterPropId::TERRA) {
                record.stamina = static_cast<std::uint8_t>(record.stamina + raised);
            }
        }
        const BattleState state = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
        std::optional<BattlerSlot> lowest;
        for (int position = 0; position < battle::kPartySlots && !lowest; ++position) {
            if (state.at(BattlerSlot::character(position)).actor == CharacterPropId::TERRA) {
                lowest = BattlerSlot::character(position);
            }
        }
        ASSERT_TRUE(lowest);
        ASSERT_EQ(lowest->position(), 0) << "Terra is seated first";
        EXPECT_EQ(state.lastAttackPhysical, (state.at(*lowest).stamina & 1) != 0) << "stamina raised by " << raised;
        if (before) {
            EXPECT_NE(state.lastAttackPhysical, *before);
        }
        before = state.lastAttackPhysical;
    }
}

TEST(StartBattle, APartyHoldingASecondWeaponStillStartsItsCountsFromTwenty) {
    // Each member's refresh leaves the shield hand's hit rate in $11af (UpdateEquip :2301-2304,
    // CalcEquipEffect :2640-2641), and the start writes 20 there after InitChars (:6107, :6130-6131),
    // before anything reads it.
    battle::NullExecutor executor;
    const battle::BattleStart start = startFor(findFormation(ordinary));
    game::Party party = threeMembers();
    ItemId weapon = ItemId::EMPTY;
    for (const ItemPropertiesEntry& entry : itemPropertiesEn()) {
        if (entry.id != ItemId::EMPTY && entry.record.typeAndUsage.type() == ItemType::WEAPON &&
            entry.record.hitRateOrDefense != 20) {
            weapon = entry.id;
            break;
        }
    }
    ASSERT_NE(weapon, ItemId::EMPTY);
    for (game::CharacterRecord& record : party.characters) {
        record.shield = weapon;
    }
    const BattleState state = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.lastAttackLevel, 20);
}

TEST(StartBattle, ACountdownAlreadyRunOutIsTheBattlesFromItsStart) {
    // CheckBattleEnd reads the field's own switch byte at $1DD1 (:11900-11904), switch 69, which InitBattle
    // leaves as it is (it clears bits 7, 4 and 0 of the battle's copy only, :6095-6096): a battle entered
    // with it set ends at its first end check.
    battle::NullExecutor executor;
    const battle::BattleStart start = startFor(findFormation(ordinary));
    game::BattleSwitches switches;
    EXPECT_FALSE(battle::startBattle(start, threeMembers(), switches, noNames(), noSprites(), executor).eventTimerExpired);
    switches.set(game::kTimerExpiredSwitch);
    EXPECT_TRUE(battle::startBattle(start, threeMembers(), switches, noNames(), noSprites(), executor).eventTimerExpired);
}

TEST(StartBattle, MimicsMemoryStartsAsAFightAtNoOne) {
    // InitRAM zeroes $3EE4-$3F43 (:6319-6323), so the last command and attack are 0, a Fight, at no
    // one; only X-Magic's second and the Jump are set to Mimic's own command, which names none
    // (:6329-6331). A party member in Magitek armor would leave Fire Beam (:6640-6647); none here is.
    battle::NullExecutor executor;
    const BattleState state =
        battle::startBattle(startFor(findFormation(ordinary)), threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.mimic.last.command, BattleCommandId::FIGHT);
    EXPECT_EQ(state.mimic.last.attack, AttackId{});
    EXPECT_TRUE(state.mimic.last.targets.empty());
    EXPECT_FALSE(state.mimic.secondSpell.has_value());
    EXPECT_FALSE(state.mimic.replayJump);
}

TEST(StartBattle, TheOpeningClearsTheEquipmentChangedFlags) {
    // Imp going on as the battle starts asks for its wearer's equipment to be worked out again
    // (:5595-5636 reads the flag at $2F30,x); the opening's graphics init clears $2F30-$2F33
    // (btlgfx_main.asm:2488-2490), so the loop's first step finds none asked for. The statuses are
    // put on by the command executor.
    battle::BattleHooks hooks;
    const TextCorpus& names = noNames();
    const MonsterSprites& sprites = noSprites();
    battle::CommandExecutor executor{hooks, names, sprites};
    game::Party party = threeMembers();
    party.characters[0].status.set(StatusId::IMP);
    const BattleState state = battle::startBattle(startFor(findFormation(ordinary)), party, {}, names, sprites, executor);
    ASSERT_TRUE(state.at(BattlerSlot::character(0)).status.has(StatusId::IMP));
    EXPECT_EQ(state.equipmentChangeFlags, (std::array<std::uint8_t, battle::kPartySlots>{}));
}

TEST(StartBattle, TheOpeningStandsTheFormationsMonstersPresent) {
    // The opening lays the formation's monsters present, its second byte's low six bits, as the
    // monsters standing (btlgfx_main.asm:2011-2013, :2203-2205); a monster held back for later is not
    // one of them.
    const FormationId formation = findFormation([](FormationId id, const Formation& record, const FormationAux& aux) {
        bool heldBack = false;
        for (std::size_t slot = 0; slot < 6; ++slot) {
            heldBack = heldBack || (!record.slotEmpty(slot) && !record.isPresent(slot));
        }
        return heldBack && ordinary(id, record, aux);
    });
    battle::NullExecutor executor;
    const BattleState state = battle::startBattle(startFor(formation), threeMembers(), {}, noNames(), noSprites(), executor);
    const Formation& record = getFormation(formation);
    for (int position = 0; position < 6; ++position) {
        EXPECT_EQ(state.monstersStanding.has(BattlerSlot::monster(position)), record.isPresent(static_cast<std::size_t>(position)))
            << "monster slot " << position;
    }
}

TEST(StartBattle, AScriptedSetupKeepsTheMonstersItLeavesOutOutOfReach) {
    // The opening lays $FF into $2F46, then the scripted setup's own reach byte when the formation has
    // one (btlgfx_main.asm:2197-2201, :41253-41267); the aim reads it as the monsters in reach
    // (_c25917 :14635-14642). A setup whose byte is $FE leaves monster slot 0 out.
    const FormationId scripted = findFormation([](FormationId, const Formation&, const FormationAux& aux) {
        return aux.characterAiEnabled() &&
               charAiSetup(static_cast<CharAiId>(aux.characterAiIndex())).validMonsterTargets.bits == 0xFE;
    });
    battle::NullExecutor executor;
    const BattleState state = battle::startBattle(startFor(scripted), threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.aiUntargetable.monsters.bits, 0x01);
    EXPECT_TRUE(state.aiUntargetable.charactersOnly().empty());

    const BattleState plain =
        battle::startBattle(startFor(findFormation(ordinary)), threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_TRUE(plain.aiUntargetable.empty());
}

TEST(StartBattle, TheSwitchesTheBattleClearsAsItStarts) {
    // :6093-6096: 63, and 64, 68 and 71 (party defeated, ran out of time, Zone Eater); 69, the
    // timer, is left.
    battle::NullExecutor executor;
    game::BattleSwitches switches;
    for (int number : {game::kClearedAtBattleStartSwitch, game::kPartyDefeatedSwitch, game::kRanOutOfTimeSwitch,
                       game::kEatenByZoneEaterSwitch, game::kTimerExpiredSwitch, 3}) {
        switches.set(number);
    }
    const BattleState state =
        battle::startBattle(startFor(findFormation(ordinary)), threeMembers(), switches, noNames(), noSprites(),
                            executor);
    EXPECT_FALSE(state.switches.isSet(game::kClearedAtBattleStartSwitch));
    EXPECT_FALSE(state.switches.isSet(game::kPartyDefeatedSwitch));
    EXPECT_FALSE(state.switches.isSet(game::kRanOutOfTimeSwitch));
    EXPECT_FALSE(state.switches.isSet(game::kEatenByZoneEaterSwitch));
    EXPECT_TRUE(state.switches.isSet(game::kTimerExpiredSwitch));
    EXPECT_TRUE(state.switches.isSet(3));
}

TEST(StartBattle, TheStorySwitchesSetTheBattlesRules) {
    battle::NullExecutor executor;
    game::BattleSwitches switches;
    switches.set(game::kMagicOnlySwitch);
    switches.set(game::kMorphAvailableSwitch);
    switches.set(game::kGauObtainedSwitch);
    switches.set(game::kShadowStaysSwitch);
    const BattleState state =
        battle::startBattle(startFor(findFormation(ordinary)), threeMembers(), switches, noNames(), noSprites(),
                            executor);
    EXPECT_TRUE(state.magicOnly);
    EXPECT_TRUE(state.morphAvailable);
    EXPECT_FALSE(state.permanentMorph);
    EXPECT_TRUE(state.gauObtained);
    EXPECT_TRUE(state.shadowStays);
}

TEST(StartBattle, TheOpeningMessageNamesTheBattleType) {
    // :6138-6161: back 35, pincer 37, side 36, preemptive 34 (overriding side); none for a front
    // attack without one, and none at all where the formation forbids preemptive strikes.
    const FormationId formation = findFormation([](FormationId id, const Formation& record, const FormationAux& aux) {
        return ordinary(id, record, aux) && !aux.preemptiveDisabled() && aux.frontPossible() && aux.backPossible() &&
               aux.pincerPossible() && aux.sidePossible();
    });
    battle::NullExecutor executor;
    std::array<bool, 4> seenType{};
    bool seenPreemptive = false;
    for (std::uint8_t frames = 0; frames < 60; ++frames) {
        battle::BattleStart start = startFor(formation);
        start.playTimeFrames = frames;
        const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
        seenType[static_cast<std::size_t>(state.battleType)] = true;
        seenPreemptive = seenPreemptive || state.preemptive;
        std::optional<std::uint8_t> expected;
        switch (state.battleType) {
            case BattleType::Back: expected = 35; break;
            case BattleType::Pincer: expected = 37; break;
            case BattleType::Side: expected = state.preemptive ? 34 : 36; break;
            case BattleType::Front: if (state.preemptive) expected = 34; break;
        }
        if (!expected) {
            EXPECT_TRUE(state.immediateActions.empty()) << static_cast<int>(frames);
            continue;
        }
        ASSERT_EQ(state.immediateActions.size(), 1u) << static_cast<int>(frames);
        EXPECT_EQ(std::get<battle::BattleMessageAction>(state.immediateActions[0]).message, *expected);
    }
    EXPECT_TRUE(seenType[0]);
    EXPECT_TRUE(seenPreemptive);
}

// The opening message's action stores the targets being made as its own (CreateAction :12960-12961): the slots the
// setup in force seats (InitParty :7720-7830; Gau coming back takes the first empty slot) over the byte the field
// left above them. The start then clears both bytes (InitBattle :6164-6165).
TEST(StartBattle, TheOpeningMessageStoresTheSetupsSlotsOverTheByteTheFieldLeft) {
    constexpr std::uint8_t kFieldsByte = 0x8F;
    const FormationId roomForGau = findFormation([](FormationId id, const Formation& record, const FormationAux& aux) {
        return record.slotEmpty(battle::kMonsterSlots - 1) && ordinary(id, record, aux) && !aux.preemptiveDisabled() &&
               (aux.backPossible() || aux.pincerPossible());
    });
    game::Party party = threeMembers();
    party.characters[7] = startingRecord(CharacterPropId::GAU);
    battle::NullExecutor executor;
    bool seenAMessage = false;
    for (std::uint8_t frames = 0; frames < 60 && !seenAMessage; ++frames) {
        battle::BattleStart start = startFor(roomForGau);
        start.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/true, /*onTheVeldt=*/true, false);
        start.targetsMonstersByteAtEntry = kFieldsByte;
        start.playTimeFrames = frames;
        const BattleState state = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
        if (state.immediateActions.empty()) {
            continue;
        }
        seenAMessage = true;
        ASSERT_EQ(state.at(BattlerSlot::character(3)).actor, CharacterPropId::GAU);
        const auto& message = std::get<battle::BattleMessageAction>(state.immediateActions[0]);
        const battle::TargetsBeingMade gausSlotOverTheFieldsByte{.characters = 0x08, .monsters = kFieldsByte};
        EXPECT_EQ(message.targetsStored, gausSlotOverTheFieldsByte);
        EXPECT_EQ(state.topActionSlot.targets.characters.bits, 0x08);
        EXPECT_EQ(state.topActionSlot.targets.monsters.bits, kFieldsByte);
        EXPECT_EQ(state.targetsBeingMade, battle::TargetsBeingMade{});
    }
    EXPECT_TRUE(seenAMessage);
}

TEST(StartBattle, AFormationThatForbidsPreemptiveStrikesOpensSilently) {
    const FormationId formation = findFormation([](FormationId id, const Formation& record, const FormationAux& aux) {
        return ordinary(id, record, aux) && aux.preemptiveDisabled() && !aux.frontPossible();
    });
    battle::NullExecutor executor;
    const BattleState state =
        battle::startBattle(startFor(formation), threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_NE(state.battleType, BattleType::Front);
    EXPECT_TRUE(state.immediateActions.empty());
}

TEST(StartBattle, EveryBattlerHasItsRecalculationsPendingAndItsDamageOverTimeBeatDrawn) {
    // :6097-6106: the pending updates are worked out once by AfterAction2 at the start, so
    // afterwards none are left; the ATB rate is one of them.
    battle::NullExecutor executor;
    const BattleState state =
        battle::startBattle(startFor(findFormation(ordinary)), threeMembers(), {}, noNames(), noSprites(), executor);
    for (const auto& battler : state.battlers) {
        if (!battler.present) continue;
        EXPECT_NE(battler.atbRate, 0);
        EXPECT_EQ(battler.condemnedNumber, 0);
    }
}

TEST(StartBattle, AColosseumMatchPutsTheFighterFirstAndTheOpponentInEverySlot) {
    // InitParty :7748-7756, InitMonsters :7693-7698.
    battle::NullExecutor executor;
    ASSERT_FALSE(getFormationAux(FormationId::PUGS).characterAiEnabled());
    battle::BattleStart start = startFor(FormationId::PUGS);
    start.colosseum = battle::ColosseumMatch{.wager = ItemId::ELIXIR, .prize = ItemId::MEGALIXIR,
                                             .opponent = MonsterId::LOBO, .fighter = CharacterPropId::LOCKE};
    const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_TRUE(state.colosseum);
    EXPECT_EQ(state.at(BattlerSlot::character(0)).actor, CharacterPropId::LOCKE);
    EXPECT_FALSE(state.at(BattlerSlot::character(1)).actor.has_value());
    const Formation& record = getFormation(FormationId::PUGS);
    for (int position = 0; position < 6; ++position) {
        const bool below256 = (record.monsterIdHigh & (1u << position)) == 0;
        EXPECT_EQ(state.at(BattlerSlot::monster(position)).monster,
                  below256 ? std::optional<MonsterId>(MonsterId::LOBO) : std::nullopt);
    }
}

// --- the final battle ----------------------------------------------------------------------------

game::Party sixInLine() {
    return battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR,
                            CharacterPropId::SABIN, CharacterPropId::CELES, CharacterPropId::SETZER})
        .party;
}

battle::BattleStart finalBattle() {
    battle::BattleStart start = startFor(kFinalBattleFormations[0]);
    start.finalBattleOrder = {4, 0, 1, 2, 3, 5};
    return start;
}

TEST(StartFinalBattle, TheFirstStageFieldsTheFirstFourInLine) {
    // InitParty :7721-7747 with the order the player chose.
    battle::NullExecutor executor;
    const BattleState state = battle::startBattle(finalBattle(), sixInLine(), {}, noNames(), noSprites(), executor);
    EXPECT_TRUE(state.finalBattleChain);
    EXPECT_EQ(state.at(BattlerSlot::character(0)).actor, CharacterPropId::CELES);
    EXPECT_EQ(state.at(BattlerSlot::character(1)).actor, CharacterPropId::TERRA);
    EXPECT_EQ(state.at(BattlerSlot::character(2)).actor, CharacterPropId::LOCKE);
    EXPECT_EQ(state.at(BattlerSlot::character(3)).actor, CharacterPropId::EDGAR);
    EXPECT_EQ(state.finalBattleReserve.size(), 2u);
}

// A later stage writes the setup in force again from its own formation (LoadBattleProp runs again, :7973-7977), and
// works out again how it shows the party, from that setup and the members it seats: the stage's graphics run
// scene_init as the opening's do (btlgfx_main.asm _c10076 :157, _c10fe0 :2201).
TEST(StartFinalBattle, TheNextStageWritesItsSetupAndWorksOutHowItShowsTheParty) {
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    game::Party party = sixInLine();
    // The first in reserve, who takes a fallen member's place at the next stage, holds Kefka's last form.
    party.characters[3].actor = CharacterPropId::KEFKA_7;
    BattleState finished = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
    EXPECT_EQ(finished.scriptedSetup, std::nullopt);
    EXPECT_EQ(finished.slotsShownInTheParty, battle::BattlerSet::allCharacters());
    finished.at(BattlerSlot::character(1)).status.set(StatusId::DEAD);
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next = battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(),
                                                               noSprites(), executor);
    const FormationAux& aux = getFormationAux(kFinalBattleFormations[1]);
    EXPECT_EQ(next.scriptedSetup, aux.characterAiEnabled()
                                      ? std::optional<CharAiId>(static_cast<CharAiId>(aux.characterAiIndex()))
                                      : std::nullopt);
    // Kefka's last form in a seated slot is shown out of the party (scene_init :41311-41327).
    ASSERT_EQ(next.at(BattlerSlot::character(1)).actor, CharacterPropId::KEFKA_7);
    EXPECT_EQ(next.slotsShownInTheParty,
              battle::BattlerSet::allCharacters().without(battle::BattlerSet::of(BattlerSlot::character(1))));
    EXPECT_EQ(next.slotShownAsAnEnemy, std::nullopt);
}

TEST(StartFinalBattle, TheNextStageKeepsTheStandingAndReplacesTheFallen) {
    // BattleEnd_06 :12204-12239: a fallen, absent or air-anchored fighter makes way, the standing
    // keep their statuses less Dance, Rage and Chant, every monster's are cleared, and the stage
    // opens with the background scrolling to it and no gauge set.
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.at(BattlerSlot::character(1)).status.set(StatusId::DEAD);
    finished.at(BattlerSlot::character(2)).status.set(StatusId::DANCE);
    finished.at(BattlerSlot::character(2)).status.set(StatusId::PROTECT);
    finished.at(BattlerSlot::monster(0)).status.set(StatusId::SLOW);
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const battle::BattleResult handedBack = battle::writeBack(finished);
    const BattleState next =
        battle::startNextFinalBattleStage(finished, handedBack, start, noNames(), noSprites(), executor);

    EXPECT_EQ(next.formation, kFinalBattleFormations[1]);
    EXPECT_EQ(next.startingFormation, kFinalBattleFormations[0]);
    EXPECT_EQ(next.at(BattlerSlot::character(0)).actor, CharacterPropId::CELES);
    EXPECT_EQ(next.at(BattlerSlot::character(1)).actor, CharacterPropId::SABIN);  // next in line
    EXPECT_EQ(next.at(BattlerSlot::character(2)).actor, CharacterPropId::LOCKE);
    EXPECT_FALSE(next.at(BattlerSlot::character(2)).status.has(StatusId::DANCE));
    EXPECT_TRUE(next.at(BattlerSlot::character(2)).status.has(StatusId::PROTECT));
    EXPECT_FALSE(next.at(BattlerSlot::monster(0)).status.has(StatusId::SLOW));
    EXPECT_EQ(next.finalBattleScroll, kFinalBattleScroll[0].scroll);
    ASSERT_EQ(next.requests.size(), 1u);
    const auto& script = std::get<battle::RunBattleScript>(next.requests[0]);
    ASSERT_EQ(script.commands.size(), 1u);
    // GfxCmd_12 :22118-22167 reads b1 bit 7 as "scroll the background" and the low bits as the
    // departing monsters' exit; the first stage's byte is 144.
    const auto& arrives = std::get<battle::FormationChanges>(script.commands[0]);
    EXPECT_TRUE(arrives.scrollBackground);
    EXPECT_EQ(arrives.exit, MonsterEntranceType::UNUSED_16);
    EXPECT_EQ(arrives.monsters, next.alive.monstersOnly());
    EXPECT_TRUE(next.waitingForScript.has_value());
    for (const auto& battler : next.battlers) EXPECT_EQ(battler.gauge.meter(), 0xFF);
}

TEST(StartFinalBattle, TheNextStageKeepsTheChainSawsEntries) {
    // RestartBattle runs InitBattle again (:63-64), which seeds the position's own byte, one byte wide
    // (:6080, :6088-6090), and writes nothing to the byte above it that the Chain Saw's roll also reads
    // (:6053-6195): the next stage rolls from the entries the stage before rolled from.
    battle::NullExecutor executor;
    battle::BattleStart start = finalBattle();
    start.chainSawRollEntries.fill(0x11);
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.chainSawRollEntries.fill(0x22);
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    EXPECT_EQ(next.chainSawRollEntries, finished.chainSawRollEntries);
}

// A later stage's start seats the monsters' byte of the targets being made as the stage before left it: nothing from
// a stage's last wait to the next InitBattle's after-action checks writes $B9, and InitParty writes the party's byte
// alone (:7720, :7754, :7830), so a pose reset the start's checks make (RemoveAllActions :1599-1600; here for a member
// whose Cursed Shield puts Sleep on as the stage starts, closing the menu) stores the party's byte over the stage
// before's monsters' byte; InitBattle :6164-6165 then clears both.
TEST(StartFinalBattle, TheNextStagesPoseResetsStoreTheMonstersByteTheStageBeforeLeft) {
    constexpr std::uint8_t kLeftByTheStageBefore = 0x10;
    battle::BattleHooks hooks;
    battle::CommandExecutor executor{hooks, noNames(), noSprites()};
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.at(BattlerSlot::character(1)).status.set(StatusId::DEAD);
    // The next in line comes in dead: Dead going on closes the menu and drops every action (SetStatus_07 :11460-11476).
    for (game::CharacterRecord& record : finished.party.characters) {
        if (record.actor == CharacterPropId::SABIN) {
            record.status.set(StatusId::DEAD);
        }
    }
    finished.targetsBeingMade = battle::TargetsBeingMade{.characters = 0, .monsters = kLeftByTheStageBefore};
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next = battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(),
                                                               noSprites(), executor);
    const auto reset = std::find_if(next.immediateActions.begin(), next.immediateActions.end(), [](const auto& action) {
        return std::holds_alternative<battle::ResetBattlePose>(action);
    });
    ASSERT_NE(reset, next.immediateActions.end());
    EXPECT_EQ(std::get<battle::ResetBattlePose>(*reset).targetsStored.monsters, kLeftByTheStageBefore);
    EXPECT_EQ(next.targetsBeingMade, battle::TargetsBeingMade{});
}

// A start finds in the top action slot what the cell held before the battle — no fill of the start touches it
// (InitBattle :6063-6067 fills $2000-$341F; InitRAM :6317-6333 writes $3ED4-$3F43) — until its first action's store
// writes over it: at a battle's start the two bytes the field leaves, at a later stage's the stage before's.
TEST(StartBattle, TheTopSlotHoldsTheBytesTheFieldLeftUntilAnActionTakesIt) {
    const FormationId silent = findFormation([](FormationId id, const Formation& record, const FormationAux& aux) {
        return ordinary(id, record, aux) && aux.preemptiveDisabled() && !aux.frontPossible();
    });
    battle::NullExecutor executor;
    battle::BattleStart start = startFor(silent);
    start.topSlotTargetsAtEntry = battle::BattlerSet{BattleSlotMask(0x12), BattleSlotMask(0x34)};
    const BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    ASSERT_TRUE(state.immediateActions.empty());
    EXPECT_EQ(state.topActionSlot.holder, std::nullopt);
    EXPECT_EQ(state.topActionSlot.targets.characters.bits, 0x12);
    EXPECT_EQ(state.topActionSlot.targets.monsters.bits, 0x34);
}

TEST(StartFinalBattle, TheNextStageFindsTheStageBeforesTopSlotTargets) {
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.topActionSlot.holder.reset();
    finished.topActionSlot.targets = battle::BattlerSet{BattleSlotMask(0x05), BattleSlotMask(0x21)};
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next = battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(),
                                                               noSprites(), executor);
    ASSERT_TRUE(next.immediateActions.empty());
    EXPECT_EQ(next.topActionSlot.targets.characters.bits, 0x05);
    EXPECT_EQ(next.topActionSlot.targets.monsters.bits, 0x21);
}

// The battle program writes the battle's background at a dance alone and RestartBattle's InitBattle leaves it
// (Cmd_13 battle_main.asm:3711-3725), so a dance's background outlasts the stage; the graphics program steps the
// background it shows to the next tier as the stage scrolls on (_c19275 btlgfx_main.asm:22044).
TEST(StartFinalBattle, AStageKeepsADancedBackgroundAndStepsTheBackgroundShown) {
    battle::NullExecutor executor;
    battle::BattleStart start = finalBattle();
    start.background = BattleBackgroundId::FINAL_BATTLE_1;
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(finished.backgroundShown, BattleBackgroundId::FINAL_BATTLE_1);
    // A dance changed the battle's background and left the tier shown, which the table keeps.
    finished.background = BattleBackgroundId::FIELD_WOB;
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    EXPECT_EQ(next.background, BattleBackgroundId::FIELD_WOB);
    EXPECT_EQ(next.backgroundShown, BattleBackgroundId::FINAL_BATTLE_2);
}

// The party block's row byte is the graphics program's: InitBattleType writes it from $3AA1 bit 5 after the
// battle type's own row changes (battle_main.asm:7594-7606), at the opening and at each later stage, and the
// sheets' load places the member by it (btlgfx_main.asm:8279-8334).
TEST(StartFinalBattle, TheNextStageShowsEachMemberInTheBattlesRow) {
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    game::Party party = sixInLine();
    party.membership[4].backRow = true;  // Celes, first in line
    BattleState finished = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
    const BattlerSlot celes = BattlerSlot::character(0);
    ASSERT_EQ(finished.at(celes).actor, CharacterPropId::CELES);
    EXPECT_TRUE(finished.at(celes).backRowShown);
    // An R. Polarity that missed her walked her to the front row in the picture alone.
    finished.at(celes).backRowShown = false;
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    ASSERT_EQ(next.at(celes).actor, CharacterPropId::CELES);
    EXPECT_TRUE(next.at(celes).backRow);
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& member = next.at(BattlerSlot::character(position));
        EXPECT_EQ(member.backRowShown, member.backRow) << position;
    }
    EXPECT_EQ(next.at(celes).partyPlace,
              next.castPlaces[0].value_or(battle::partyPlace(next.battleType, 0, true, false, false)));
}

TEST(StartFinalBattle, TheNextStageStandsTheFormationsMonstersPresent) {
    // The next stage's graphics init lays the formation's monsters present as the monsters standing, as
    // the opening's does (_c10076 btlgfx_main.asm:155-174 runs _c10fe0, :2202-2206); a monster the
    // formation holds back is not one of them.
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    const Formation& record = getFormation(kFinalBattleFormations[1]);
    bool heldBack = false;
    for (int position = 0; position < 6; ++position) {
        const bool present = record.isPresent(static_cast<std::size_t>(position));
        heldBack = heldBack || !present;
        EXPECT_EQ(next.monstersStanding.has(BattlerSlot::monster(position)), present) << "monster slot " << position;
    }
    EXPECT_TRUE(heldBack);
}

// The next stage after a stage whose party slots in `imps` were left in Imp, its statuses put on by the
// battle's own pass.
BattleState nextStageWithImps(std::initializer_list<int> imps, WallpaperId wallpaper = WallpaperId::WALLPAPER_0) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor{hooks, noNames(), noSprites()};
    battle::BattleStart start = finalBattle();
    game::Party party = sixInLine();
    party.config.wallpaper = static_cast<std::uint8_t>(wallpaper);
    BattleState finished = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
    for (const int position : imps) {
        finished.at(BattlerSlot::character(position)).status.set(StatusId::IMP);
    }
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    return battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                             executor);
}

// Which party slots the loop's equipment step refreshes: each slot's hand is given a weapon its record
// does not hold, and a refreshed member's record takes it (UpdateCharProp :5609-5613).
std::array<bool, battle::kPartySlots> refreshedAtTheFirstStep(BattleState state) {
    for (std::size_t position = 0; position < battle::kPartySlots; ++position) {
        state.inventory.weaponHands[position] = battle::battleItem(state, ItemId::DIRK, 1);
        state.party.characters[*state.at(BattlerSlot::character(static_cast<int>(position))).record].weapon =
            ItemId::EMPTY;
    }
    battle::NullExecutor executor;
    battle::applyEquipmentChanges(state, executor);
    std::array<bool, battle::kPartySlots> refreshed{};
    for (std::size_t position = 0; position < battle::kPartySlots; ++position) {
        const auto record = *state.at(BattlerSlot::character(static_cast<int>(position))).record;
        refreshed[position] = state.party.characters[record].weapon == ItemId::DIRK;
    }
    return refreshed;
}

TEST(StartFinalBattle, TheNextStageStartsEveryEquipmentFlagAtTheFill) {
    // RestartBattle runs InitBattle again (:63-64), whose fill leaves $FF in $2F30-$2F33 (:6061-6067);
    // only the opening's graphics init clears them (btlgfx_main.asm:2488-2490). The loop's first step
    // then refreshes every seated member (UpdateCharProp :5597-5631).
    const BattleState next = nextStageWithImps({});
    EXPECT_EQ(next.equipmentChangeFlags, (std::array<std::uint8_t, battle::kPartySlots>{0xFF, 0xFF, 0xFF, 0xFF}));
    EXPECT_EQ(refreshedAtTheFirstStep(next), (std::array<bool, battle::kPartySlots>{true, true, true, true}));
}

TEST(StartFinalBattle, AnImpAtTheNextStageZeroesItsFlagAndTheNextSlots) {
    // The member's Imp is put on again from its record (LoadCharProp :6640-6641, UpdateStatus :6128), and
    // SetStatus_05 falls into RemoveStatus_18's sixteen-bit `inc $2f30,x` (:11413-11432): $FF goes to 0
    // and carries into the next slot's $FF, which goes to 0 too. Neither is refreshed.
    const BattleState next = nextStageWithImps({0});
    ASSERT_TRUE(next.at(BattlerSlot::character(0)).status.has(StatusId::IMP));
    EXPECT_EQ(next.equipmentChangeFlags, (std::array<std::uint8_t, battle::kPartySlots>{0x00, 0x00, 0xFF, 0xFF}));
    EXPECT_EQ(refreshedAtTheFirstStep(next), (std::array<bool, battle::kPartySlots>{false, false, true, true}));
}

TEST(StartFinalBattle, TwoImpsSideBySideAtTheNextStageLeaveTheHigherSlotsFlagAtOne) {
    // UpdateStatus walks the battlers from the last (:11036): slot 3's increment carries out of $2F33 first,
    // then slot 2's carries into $2F33's 0, leaving 1. Slot 3 is refreshed; slot 2 is not.
    const BattleState next = nextStageWithImps({2, 3});
    EXPECT_EQ(next.equipmentChangeFlags, (std::array<std::uint8_t, battle::kPartySlots>{0xFF, 0xFF, 0x00, 0x01}));
    EXPECT_EQ(refreshedAtTheFirstStep(next), (std::array<bool, battle::kPartySlots>{true, true, false, true}));
}

TEST(StartFinalBattle, TheFourthSlotsCarryGoesIntoTheWallpaperTheStageThenLaysAgain) {
    // The fourth slot's flag at $FF carries into $2F34, the windows' wallpaper ...
    BattleState state;
    state.equipmentChangeFlags.fill(battle::kEquipmentChangeFlagFilled);
    state.menuWindowDesign = 2;
    battle::statusChangeAsksForEquipmentRefresh(state, BattlerSlot::character(3));
    EXPECT_EQ(state.equipmentChangeFlags, (std::array<std::uint8_t, battle::kPartySlots>{0xFF, 0xFF, 0xFF, 0x00}));
    EXPECT_EQ(state.menuWindowDesign, 3);
    // ... and the stage's graphics init lays the configuration's wallpaper over it before anything reads it
    // (_c10076 btlgfx_main.asm:155-157 runs _c10fe0, :2193-2195).
    const BattleState next = nextStageWithImps({3}, WallpaperId::WALLPAPER_5);
    EXPECT_EQ(next.equipmentChangeFlags[3], 0x00);
    EXPECT_EQ(next.menuWindowDesign, 5);
}

TEST(StartFinalBattle, AnEmptySlotAtTheNextStageHasItsMenuDrawnAgainAtTheFirstStep) {
    // A slot nobody fills at a later stage keeps the fill's $FF flag, and UpdateCharProp refreshes it
    // whoever is in it (:5597-5631); UpdateCmdList marks its menu to be drawn again (:13568-13569).
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.at(BattlerSlot::character(3)).status.set(StatusId::DEAD);
    finished.finalBattleReserve.clear();
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    ASSERT_FALSE(next.at(BattlerSlot::character(3)).actor.has_value());
    ASSERT_EQ(next.equipmentChangeFlags[3], battle::kEquipmentChangeFlagFilled);
    next.menusToRefresh = {};
    battle::BattleHooks hooks;
    battle::CommandExecutor refresher{hooks, noNames(), noSprites()};
    battle::applyEquipmentChanges(next, refresher);
    EXPECT_EQ(next.equipmentChangeFlags[3], 0);
    EXPECT_TRUE(next.menusToRefresh.has(BattlerSlot::character(3)));
}

TEST(StartFinalBattle, AFighterStillInTheAirComesDownAsTheStageOpens) {
    // :6164-6179: queued as a Jump with its gauge full.
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.awayFromTheField.add(BattlerSlot::character(3));
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    const battle::Battler& jumper = next.at(BattlerSlot::character(3));
    EXPECT_TRUE(next.actionQueue.contains(BattlerSlot::character(3)));
    EXPECT_TRUE(jumper.gauge.isFull());
    EXPECT_TRUE(jumper.atbStopped);
    ASSERT_FALSE(jumper.actions.empty());
    EXPECT_EQ(std::get<battle::CommandAction>(jumper.actions.back()).command, BattleCommandId::JUMP);
}

TEST(StartFinalBattle, AMemberWhoStaysKeepsTheirDesperationUsedAndOneWhoLeavesLosesIt) {
    // InitBattle's clear at every later stage stops short of $3F2F (:6055-6060); the stage's end takes a
    // member who leaves out of it with $3F2C and $3F2E (BattleEnd_06 :12226-12231) and leaves a member who
    // stays in it, so a desperation attack is still used up at the next stage.
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.desperationUsed.add(BattlerSlot::character(0));
    finished.desperationUsed.add(BattlerSlot::character(3));
    finished.at(BattlerSlot::character(3)).status.set(StatusId::DEAD);
    finished.finalBattleReserve.clear();
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    EXPECT_TRUE(next.desperationUsed.has(BattlerSlot::character(0)));
    EXPECT_FALSE(next.desperationUsed.has(BattlerSlot::character(3)));
}

TEST(StartFinalBattle, TheNextStageStartsWithNothingMadeAndAJumpInTheAirTakesZero) {
    // RestartBattle runs InitBattle at every later stage (:63-64), whose clear zeroes $3A20-$3C79
    // (:6056-6060), $3A7A-$3A7B among them; a fighter in the air is then queued its Jump with the command
    // written alone (:6175-6176), so its place stores attack 0.
    battle::NullExecutor executor;
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    finished.commandBeingMade = battle::kPoseResetCommand;
    finished.attackBeingMade = 0x04;
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    EXPECT_EQ(next.commandBeingMade, BattleCommandId::FIGHT);
    EXPECT_EQ(next.attackBeingMade, 0);

    finished.awayFromTheField.add(BattlerSlot::character(3));
    const BattleState jumping =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    const auto& jump = std::get<battle::CommandAction>(jumping.at(BattlerSlot::character(3)).actions.back());
    EXPECT_EQ(jump.command, BattleCommandId::JUMP);
    EXPECT_EQ(static_cast<std::uint8_t>(jump.attack), 0);
    EXPECT_EQ(jumping.commandBeingMade, BattleCommandId::JUMP);
    EXPECT_EQ(jumping.attackBeingMade, 0);
}

TEST(StartFinalBattle, ANearFatalRelicsSpellAtAStagesStartIsTheAttackAJumpInTheAirTakes) {
    // The stage's start settles every battler (AfterAction2 :6132), and a member near fatal whose chance
    // is set (every stage's fill sets it, :6064-6067) has its relic's spells made with no caster
    // (NearFatalEffect :1619-1653): command $26, attack twice the member's index. The Jump is made after
    // (:6175-6177), so it stores that attack byte. On the machine, Shell and Safe from a Czarina Ring
    // went into slots 127 and 126 with the word 26 00 for party slot 0.
    battle::BattleHooks hooks;
    battle::CommandExecutor executor{hooks, noNames(), noSprites()};
    const battle::BattleStart start = finalBattle();
    BattleState finished = battle::startBattle(start, sixInLine(), {}, noNames(), noSprites(), executor);
    constexpr BattlerSlot kWearer = BattlerSlot::character(2);
    constexpr BattlerSlot kJumper = BattlerSlot::character(3);
    finished.party.characters[*finished.at(kWearer).record].relic1 = ItemId::CZARINA_RING;
    finished.at(kWearer).hp = 1;
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState noJump =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);
    EXPECT_EQ(noJump.commandBeingMade, battle::kSpellWithoutCasterCommand);
    EXPECT_EQ(noJump.attackBeingMade, 4);

    finished.awayFromTheField.add(kJumper);
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), noSprites(),
                                          executor);

    std::vector<AttackId> spells;
    for (const battle::Action& action : next.immediateActions) {
        const auto* spell = std::get_if<battle::SpellWithoutCaster>(&action);
        ASSERT_NE(spell, nullptr);
        EXPECT_EQ(spell->target, kWearer);
        spells.push_back(spell->spell);
    }
    EXPECT_EQ(spells, (std::vector<AttackId>{AttackId::SHELL, AttackId::SAFE}));

    const auto& jump = std::get<battle::CommandAction>(next.at(kJumper).actions.back());
    EXPECT_EQ(jump.command, BattleCommandId::JUMP);
    EXPECT_EQ(static_cast<std::uint8_t>(jump.attack), 4);
    EXPECT_EQ(next.commandBeingMade, BattleCommandId::JUMP);
    EXPECT_EQ(next.attackBeingMade, 4);
}

TEST(StartBattle, ABattleStartsWithNothingMade) {
    // The start's clear writes $3A7A-$3A7B 0 (the first fight's frame 0), and a start that makes no
    // action leaves them there.
    battle::NullExecutor executor;
    const BattleState state =
        battle::startBattle(startFor(findFormation(ordinary)), threeMembers(), {}, noNames(), noSprites(), executor);
    ASSERT_TRUE(state.immediateActions.empty());
    EXPECT_EQ(state.commandBeingMade, BattleCommandId::FIGHT);
    EXPECT_EQ(state.attackBeingMade, 0);
}

// --- the writeback -------------------------------------------------------------------------------

BattleState finishedBattle(battle::BattleOutcome outcome) {
    battle::NullExecutor executor;
    BattleState state =
        battle::startBattle(startFor(findFormation(ordinary)), threeMembers(), {}, noNames(), noSprites(), executor);
    state.outcome = outcome;
    return state;
}

TEST(WriteBack, HpMpAndTheLastingStatusesGoBackToTheRecords) {
    // UpdateSRAM :12092-12122: status 1 whole, and Float and Interceptor of status 4.
    BattleState state = finishedBattle(battle::BattleWon{});
    battle::Battler& terra = state.at(BattlerSlot::character(0));
    terra.hp = 7;
    terra.maxMp = 50;
    terra.mp = 3;
    terra.status = StatusSet::of(StatusId::POISON, StatusId::FLOAT, StatusId::PROTECT, StatusId::INTERCEPTOR);
    battle::Battler& edgar = state.at(BattlerSlot::character(2));
    edgar.maxMp = 0;
    edgar.mp = 99;
    const battle::BattleResult result = battle::writeBack(state);
    const auto& record = result.party.characters[*terra.record];
    EXPECT_EQ(record.hp, 7);
    EXPECT_EQ(record.mp, 3);
    EXPECT_EQ(record.status.bytes, StatusSet::of(StatusId::POISON, StatusId::FLOAT, StatusId::INTERCEPTOR).bytes);
    EXPECT_NE(result.party.characters[*edgar.record].mp, 99);  // no MP to keep
}

TEST(WriteBack, AFallenGhostAndAPossessedCharacterLeaveTheParty) {
    // :12094-12106.
    for (bool ghost : {true, false}) {
        BattleState state = finishedBattle(battle::BattleWon{});
        const BattlerSlot slot = BattlerSlot::character(1);
        battle::Battler& battler = state.at(slot);
        if (ghost) {
            battler.actor = CharacterPropId::GHOST_1;
            battler.status.set(StatusId::PETRIFY);
        } else {
            state.takenFromTheParty.add(slot);
        }
        const battle::BattleResult result = battle::writeBack(state);
        EXPECT_EQ(result.party.membership[*battler.record].party, 0);
        EXPECT_EQ(result.party.membership[*state.at(BattlerSlot::character(0)).record].party, 1);
    }
}

TEST(WriteBack, TheInventoryGoesBackWithEmptySlotsAtZero) {
    // :12123-12134.
    BattleState state = finishedBattle(battle::BattleWon{});
    state.inventory.items[0] = battle::BattleItem{.item = ItemId::POTION, .quantity = 4};
    state.inventory.items[1] = battle::BattleItem{.item = ItemId::EMPTY, .quantity = 9};
    const battle::BattleResult result = battle::writeBack(state);
    EXPECT_EQ(result.party.inventory[0].item, ItemId::POTION);
    EXPECT_EQ(result.party.inventory[0].quantity, 4);
    EXPECT_EQ(result.party.inventory[1].item, ItemId::EMPTY);
    EXPECT_EQ(result.party.inventory[1].quantity, 0);
}

TEST(WriteBack, TheColosseumWagerIsGivenUpUnlessTimeRanOut) {
    // :12135-12150, last slot first: slot 6 runs out, and its `lda #$ff` leaves the search looking for
    // empty slots, so slot 5 keeps both; BattleEnd_01 :11972-11976 forgets the wager.
    for (bool ranOut : {false, true}) {
        BattleState state = finishedBattle(ranOut ? battle::BattleOutcome{battle::BattleEnded{
                                                        .reason = battle::BattleEndReason::RanOutOfTime}}
                                                  : battle::BattleOutcome{battle::BattleLost{}});
        state.colosseum = true;
        state.colosseumWager = ItemId::ELIXIR;
        state.inventory.items[5] = battle::BattleItem{.item = ItemId::ELIXIR, .quantity = 2};
        state.inventory.items[6] = battle::BattleItem{.item = ItemId::ELIXIR, .quantity = 1};
        const battle::BattleResult result = battle::writeBack(state);
        EXPECT_EQ(result.party.inventory[5].quantity, 2);
        EXPECT_EQ(result.party.inventory[6].item, ranOut ? ItemId::ELIXIR : ItemId::EMPTY);
    }
}

TEST(WriteBack, HowTheBattleEndedSetsItsSwitch) {
    // LoseBattle :15590, BattleEnd_01 :11975, CheckBattleEnd :11900-11914.
    struct Case {
        battle::BattleOutcome outcome;
        int number;
    };
    const std::vector<Case> cases{
        {battle::BattleLost{}, game::kPartyDefeatedSwitch},
        {battle::BattleEnded{.reason = battle::BattleEndReason::RanOutOfTime}, game::kRanOutOfTimeSwitch},
        {battle::BattleEnded{.reason = battle::BattleEndReason::TimerExpired}, game::kTimerExpiredSwitch},
        {battle::BattleEnded{.reason = battle::BattleEndReason::EatenByZoneEater}, game::kEatenByZoneEaterSwitch},
    };
    for (const Case& c : cases) {
        const battle::BattleResult result = battle::writeBack(finishedBattle(c.outcome));
        EXPECT_TRUE(result.switches.isSet(c.number)) << c.number;
    }
    const battle::BattleResult won = battle::writeBack(finishedBattle(battle::BattleWon{}));
    EXPECT_FALSE(won.switches.isSet(game::kPartyDefeatedSwitch));
}

TEST(WriteBack, DoomGazesHpIsKept) {
    BattleState state = finishedBattle(battle::BattleWon{});
    state.doomGaze = BattlerSlot::monster(0);
    state.at(BattlerSlot::monster(0)).hp = 4321;
    EXPECT_EQ(battle::writeBack(state).switches.doomGazeHp(), 4321);
}

TEST(WriteBack, ShadowsLeavingIsHandedBackAsTheEndCheckLeftIt) {
    // ShadowLeaves :11990-12001 takes his record out of the party as he leaves (RemoveChar :11879-11885),
    // and nothing at the battle's end writes $1850 again: the records go back as the battle left them.
    BattleState state = finishedBattle(battle::BattleWon{});
    state.party.characters[3] = startingRecord(CharacterPropId::SHADOW);
    state.party.membership[3] = game::PartyMembership{};
    state.party.characters[4] = startingRecord(CharacterPropId::SHADOW);
    state.party.characters[4].esper = EquippedEsper::of(EsperId::RAMUH);
    state.party.membership[4] = {.party = 2, .slot = 1};
    state.shadowLeftParty = true;
    const battle::BattleResult result = battle::writeBack(state);
    EXPECT_TRUE(result.shadowLeftParty);
    EXPECT_EQ(result.party.membership[3].party, 0);
    EXPECT_EQ(result.party.membership[4].party, 2);
    EXPECT_EQ(result.party.membership[4].slot, 1);
    EXPECT_EQ(result.party.characters[4].esper, EquippedEsper::of(EsperId::RAMUH));
}

TEST(WriteBack, AFormationJoinsTheVeldtWhenItsMonstersCanBeFoundThere) {
    // :12163-12178: a monster below 256, a formation below 512, and the formation's leave.
    BattleState allowed = finishedBattle(battle::BattleWon{});
    ASSERT_FALSE(getFormationAux(allowed.formation).veldtDisabled());
    EXPECT_EQ(battle::writeBack(allowed).veldtFormation, allowed.startingFormation);

    const FormationId kept = findFormation([](FormationId id, const Formation& record, const FormationAux& aux) {
        return ordinary(id, record, aux) && aux.veldtDisabled();
    });
    battle::NullExecutor executor;
    BattleState barred = battle::startBattle(startFor(kept), threeMembers(), {}, noNames(), noSprites(), executor);
    barred.outcome = battle::BattleWon{};
    EXPECT_FALSE(battle::writeBack(barred).veldtFormation.has_value());

    BattleState late = finishedBattle(battle::BattleWon{});
    late.startingFormation = static_cast<FormationId>(512);
    late.formation = static_cast<FormationId>(512);
    if (!getFormationAux(late.formation).veldtDisabled()) {
        EXPECT_FALSE(battle::writeBack(late).veldtFormation.has_value());
    }
}

// --- the field's cells after the background -------------------------------------------------------

// The field's battle flags, $11E4: bit 0 Gau may come back (InitParty :7785-7788, :11930-11932), bit 1 the Veldt
// (InitCmd_01 :13857-13858, :15329-15331), bit 3 the field's music (btlgfx_main.asm:259-261). Every bit of the byte
// is kept, the five no program reads included, and clearing Gau's bit leaves the other seven.
TEST(FieldBattleFlags, EachReadBitIsItsOwnAndEveryByteIsKept) {
    for (int byte = 0; byte < 256; ++byte) {
        battle::FieldBattleFlags flags{.bits = static_cast<std::uint8_t>(byte)};
        EXPECT_EQ(flags.gauMayAppear(), (byte & 0x01) != 0) << byte;
        EXPECT_EQ(flags.onTheVeldt(), (byte & 0x02) != 0) << byte;
        EXPECT_EQ(flags.keepFieldMusic(), (byte & 0x08) != 0) << byte;
        flags.clearGauMayAppear();
        EXPECT_EQ(flags.bits, byte & 0xFE) << byte;
    }
    EXPECT_EQ(battle::FieldBattleFlags::of(true, true, true).bits, 0x0B);
    EXPECT_EQ(battle::FieldBattleFlags::of(false, false, false).bits, 0x00);
}

// The byte after the background, the field's flags and the seven bytes after them come into a battle from its start
// and go back out in its result as the battle leaves them; with no spell placed past the list, the start clears
// nothing of them but the flags' Gau bit, and the battle writes no cell of the field's direct page.
TEST(StartBattle, TheFieldsBytesAfterTheBackgroundComeInAndGoBackOut) {
    battle::NullExecutor executor;
    battle::BattleStart start = startFor(findFormation(ordinary));
    start.byteAfterTheBackground = 0x12;
    start.fieldFlags = battle::FieldBattleFlags{.bits = 0xF2};  // the Veldt, and four bits nothing reads
    start.bytesAfterTheFieldFlags = {1, 2, 3, 4, 5, 6, 7};
    BattleState state = battle::startBattle(start, threeMembers(), {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.byteAfterTheBackground, 0x12);
    EXPECT_EQ(state.fieldFlags.bits, 0xF2);
    EXPECT_EQ(state.bytesAfterTheFieldFlags, start.bytesAfterTheFieldFlags);

    state.outcome = battle::BattleWon{};
    const battle::BattleResult result = battle::writeBack(state);
    EXPECT_EQ(result.byteAfterTheBackground, 0x12);
    EXPECT_EQ(result.fieldFlags.bits, 0xF2);
    EXPECT_EQ(result.bytesAfterTheFieldFlags, start.bytesAfterTheFieldFlags);
    EXPECT_EQ(result.fieldDirectPage, battle::FieldDirectPageWrites{});
}

// InitBattle reads the field's flags for the Veldt setup (InitParty :7785-7788, from :6092) before InitChars lays
// the spell lists (:6107, InitSpellList :6203): under spell order 6 a known Cure 2 (46) is written over the byte
// only after Gau has been staged, and the battle runs with 46 — the Veldt and the field's music, Gau's bit clear —
// and hands it back.
TEST(StartBattle, TheVeldtSetupReadsTheFieldsFlagsBeforeASpellOrderOfSixWritesThem) {
    battle::NullExecutor executor;
    battle::BattleStart start =
        startFor(findFormation([](FormationId id, const Formation& formation, const FormationAux& aux) {
            return ordinary(id, formation, aux) && formation.slotEmpty(battle::kMonsterSlots - 1);
        }));
    start.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/true, false, false);
    start.magicOrderRun = kCartridgesMagicOrderRun;
    game::Party party = battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE}).party;
    party.config.spellOrder = 6;
    party.spells[static_cast<std::size_t>(CharacterPropId::TERRA)].progress[static_cast<std::size_t>(AttackId::CURE_2)] =
        game::SpellProgress::kSpellLearned;
    BattleState state = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
    EXPECT_EQ(state.at(BattlerSlot::character(2)).actor, CharacterPropId::GAU);
    EXPECT_EQ(state.fieldFlags.bits, static_cast<std::uint8_t>(AttackId::CURE_2));
    EXPECT_FALSE(state.fieldFlags.gauMayAppear());
    EXPECT_TRUE(state.fieldFlags.onTheVeldt());
    EXPECT_TRUE(state.fieldFlags.keepFieldMusic());
    state.outcome = battle::BattleWon{};
    EXPECT_EQ(battle::writeBack(state).fieldFlags, state.fieldFlags);
}

// Under spell order 7 the battle writes white magic over the field's scratchpad cells and effect magic over its map
// cells, and hands those cells back; a later final-battle stage lays its own lists over the cells as the stage
// before left them, its result carrying both stages' writes.
TEST(StartBattle, TheFieldsDirectPageCellsASpellOrderOfSevenWritesGoBackOut) {
    battle::NullExecutor executor;
    battle::BattleStart start = finalBattle();
    start.magicOrderRun = kCartridgesMagicOrderRun;
    game::Party party = sixInLine();
    party.config.spellOrder = 7;
    party.spells[static_cast<std::size_t>(CharacterPropId::CELES)].progress[static_cast<std::size_t>(AttackId::CURE)] =
        game::SpellProgress::kSpellLearned;
    BattleState finished = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
    constexpr std::size_t kCuresCell = 0x24;  // Cure (45) + $57 = place 132, the page's $24
    EXPECT_EQ(finished.fieldDirectPage.cells[kCuresCell], std::optional<std::uint8_t>(45));

    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    battle::BattleResult handedBack = battle::writeBack(finished);
    EXPECT_EQ(handedBack.fieldDirectPage, finished.fieldDirectPage);
    handedBack.party.config.spellOrder = 6;
    handedBack.party.spells[static_cast<std::size_t>(CharacterPropId::CELES)]
        .progress[static_cast<std::size_t>(AttackId::SCAN)] = game::SpellProgress::kSpellLearned;
    const BattleState next =
        battle::startNextFinalBattleStage(finished, handedBack, start, noNames(), noSprites(), executor);
    constexpr std::size_t kScansCell = 0x8B;  // Scan (24) + $D3 = place 235, the page's $8B
    EXPECT_EQ(next.fieldDirectPage.cells[kCuresCell], std::optional<std::uint8_t>(45));
    EXPECT_EQ(next.fieldDirectPage.cells[kScansCell], std::optional<std::uint8_t>(24));
    EXPECT_EQ(next.byteAfterTheBackground, 45);  // Cure at 6: place 67
}

// --- the player's settings ------------------------------------------------------------------------

// InitBattle reads the configuration at every start (:6108-6123, :14101; the wallpaper the graphics program's
// _c10fe0, btlgfx_main.asm:2193-2195), a final battle's later stages included: a setting the party carries
// changed between stages is the next stage's.
TEST(BattleStart, TheSettingsAreTheConfigurationsAtEveryStart) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor{hooks, noNames(), noSprites()};
    const battle::BattleStart start = finalBattle();
    game::Party party = sixInLine();
    party.config.battleMode = game::BattleMode::Active;
    party.config.battleSpeed = 7;
    party.config.gaugeShown = false;
    party.config.spellOrder = 6;
    party.config.wallpaper = 13;
    BattleState finished = battle::startBattle(start, party, {}, noNames(), noSprites(), executor);
    EXPECT_FALSE(finished.config.waitMode);
    EXPECT_EQ(finished.config.speedSetting, 7);
    EXPECT_EQ(finished.config.monsterSpeedFactor(), 255 - 24 * 7);
    EXPECT_FALSE(finished.config.gaugeShown);
    EXPECT_EQ(finished.config.magicOrder, 6);
    EXPECT_EQ(finished.config.wallpaper, WallpaperId::WALLPAPER_5);

    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    battle::BattleResult handedBack = battle::writeBack(finished);
    handedBack.party.config.battleMode = game::BattleMode::Wait;
    handedBack.party.config.battleSpeed = 1;
    handedBack.party.config.spellOrder = 7;
    const BattleState next =
        battle::startNextFinalBattleStage(finished, handedBack, start, noNames(), noSprites(), executor);
    EXPECT_TRUE(next.config.waitMode);
    EXPECT_EQ(next.config.speedSetting, 1);
    EXPECT_EQ(next.config.magicOrder, 7);
    EXPECT_FALSE(next.config.gaugeShown);
}

}  // namespace
}  // namespace ostinato::test
