// The battle's layout: the party's places by battle type against the cartridge's tables, where a
// monster stands in each battle type, how a laid-out battle starts, how attackers turn to face
// their targets by comparing centers — and, over every formation, that the centers the layout
// stands battlers at are the ones the original's tables give.

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "battle/action_executor.h"
#include "battle/attack.h"
#include "battle/battle_core.h"
#include "battle/battle_layout.h"
#include "battle/battle_start.h"
#include "battle/party_setup.h"
#include "battle_test_support.h"
#include "data/battle_gfx_tables.h"
#include "data/battle_tables.h"
#include "data/char_ai.h"
#include "data/formations.h"
#include "data/monster_align.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "fixtures/party_layout_expected.h"
#include "ostinato/formation_ref.h"
#include "ostinato/text_class.h"
#include "party_test_support.h"
#include "vanilla_rom.h"

namespace ostinato::test {
namespace {

using battle::AttackInFlight;
using battle::BattlerSet;
using battle::BattlerSlot;
using battle::BattleScriptCommand;
using battle::BattleState;
using battle::BattleType;
using battle::Facing;
using battle::FieldSide;
using battle::placeMonster;

constexpr std::array<BattleType, 4> kBattleTypes = {BattleType::Front, BattleType::Back, BattleType::Pincer,
                                                    BattleType::Side};

const BattlerSlot kTerra = BattlerSlot::character(0);
const BattlerSlot kLocke = BattlerSlot::character(1);
const BattlerSlot kGuard = BattlerSlot::monster(0);
const BattlerSlot kSoldier = BattlerSlot::monster(1);

// --- the party's places ------------------------------------------------------------------------

TEST(PartyLayout, EveryRowMatchesTheCartridgeTables) {
    for (std::size_t row = 0; row < battle::kPartyLayout.size(); ++row) {
        const battle::PartyLayoutRow& layout = battle::kPartyLayout[row];
        EXPECT_EQ(static_cast<std::size_t>(layout.battleType), row);
        for (std::size_t slot = 0; slot < 4; ++slot) {
            EXPECT_EQ(static_cast<int>(layout.slots[slot].facing), kExpectedPartyFacing[row][slot])
                << "row " << row << " slot " << slot;
            // The angle is measured from 256, straight down the middle.
            EXPECT_EQ(layout.slots[slot].slope, kExpectedPartyAngle[row][slot] - 256)
                << "row " << row << " slot " << slot;
        }
    }
}

TEST(PartyLayout, EachBattleTypePutsThePartyOnItsSideOfTheField) {
    const auto sides = [](BattleType type) {
        std::vector<FieldSide> out;
        for (const battle::PartyLayoutSlot& slot : battle::partyLayout(type).slots) {
            out.push_back(battle::sideOfSlope(slot.slope));
        }
        return out;
    };
    const FieldSide left = FieldSide::Left;
    const FieldSide center = FieldSide::Center;
    const FieldSide right = FieldSide::Right;
    EXPECT_EQ(sides(BattleType::Front), (std::vector<FieldSide>{right, right, right, right}));
    EXPECT_EQ(sides(BattleType::Back), (std::vector<FieldSide>{left, left, left, left}));
    EXPECT_EQ(sides(BattleType::Pincer), (std::vector<FieldSide>{center, center, center, center}));
    EXPECT_EQ(sides(BattleType::Side), (std::vector<FieldSide>{right, right, left, left}));
}

// --- where a monster stands --------------------------------------------------------------------

TEST(PlaceMonster, AFrontAttackLeavesTheMonsterWhereItsFormationPutsItFacingRight) {
    // _c10659 :1036-1050: the center is the left (top) edge plus half the width (height).
    const battle::MonsterPlacement placed = placeMonster(BattleType::Front, 40, 24, MonsterSpriteSize{4, 3});
    EXPECT_EQ(placed.left, 40);
    EXPECT_EQ(placed.width, 32);
    EXPECT_EQ(placed.center(), 56);
    EXPECT_EQ(placed.top, 24);
    EXPECT_EQ(placed.height, 24);
    EXPECT_EQ(placed.centerY(), 36);
    EXPECT_EQ(placed.side, FieldSide::Left);
    EXPECT_EQ(placed.facing, Facing::Right);
}

TEST(PlaceMonster, ABackAttackMirrorsTheMonsterAboutTheMiddleFacingLeft) {
    // CalcMonsterPos_01 :2715-2726: x = -x - width, flipped.
    const battle::MonsterPlacement placed = placeMonster(BattleType::Back, 16, 0, MonsterSpriteSize{4, 4});
    EXPECT_EQ(placed.left, 208);
    EXPECT_EQ(placed.side, FieldSide::Right);
    EXPECT_EQ(placed.facing, Facing::Left);
}

TEST(PlaceMonster, InAPincerAMonsterReachingAcrossPixel104JoinsTheRightGroup) {
    // CalcMonsterPos_02 :2742-2760: right edge below $68 stays left; otherwise mirrored about 160.
    const battle::MonsterPlacement left = placeMonster(BattleType::Pincer, 64, 0, MonsterSpriteSize{4, 4});   // reaches 96
    EXPECT_EQ(left.side, FieldSide::Left);
    EXPECT_EQ(left.left, 64);
    EXPECT_EQ(left.facing, Facing::Right);
    const battle::MonsterPlacement right = placeMonster(BattleType::Pincer, 72, 0, MonsterSpriteSize{4, 4});  // reaches 104
    EXPECT_EQ(right.side, FieldSide::Right);
    EXPECT_EQ(right.left, 216);
    EXPECT_EQ(right.facing, Facing::Left);
}

TEST(PlaceMonster, InASideAttackAMonsterWhoseMiddleIsLeftOfPixel128FacesLeft) {
    // CalcMonsterPos_03 :2798-2813: moved 48 right; a center below $80 is flipped.
    const battle::MonsterPlacement leftHalf = placeMonster(BattleType::Side, 56, 0, MonsterSpriteSize{5, 4});   // center 124
    EXPECT_EQ(leftHalf.left, 104);
    EXPECT_EQ(leftHalf.center(), 124);
    EXPECT_EQ(leftHalf.side, FieldSide::Center);
    EXPECT_EQ(leftHalf.facing, Facing::Left);
    const battle::MonsterPlacement rightHalf = placeMonster(BattleType::Side, 56, 0, MonsterSpriteSize{6, 4});  // center 128
    EXPECT_EQ(rightHalf.center(), 128);
    EXPECT_EQ(rightHalf.facing, Facing::Right);
}

// --- turning to face a target ------------------------------------------------------------------

// A pincer: Terra and Locke in the middle (center x 128, on the line straight down), the guard on
// the left facing right and the soldier on the right facing left. Terra faces right, Locke left.
BattleState pincer() {
    BattleState state = makeAimableBattle();
    state.battleType = BattleType::Pincer;
    state.at(kTerra).side = FieldSide::Center;
    state.at(kLocke).side = FieldSide::Center;
    state.at(kGuard).side = FieldSide::Left;
    state.at(kSoldier).side = FieldSide::Right;
    state.at(kTerra).center = {.x = 128, .y = 76};
    state.at(kLocke).center = {.x = 128, .y = 94};
    state.at(kGuard).center = {.x = 48, .y = 80};
    state.at(kSoldier).center = {.x = 208, .y = 80};
    state.facingRight = BattlerSet::of(kTerra) | BattlerSet::of(kGuard);
    return state;
}

battle::AttackAnimation animation(BattleCommandId command, BattlerSlot attacker, BattlerSet targets) {
    battle::AttackAnimation shown{.what = command};
    shown.params.attacker = attacker;
    shown.params.attackerIsMonster = attacker.isMonster();
    shown.params.targets = targets;
    return shown;
}

TEST(TurnToFace, APartyMemberTurnsToFaceTheMonsterItAttacks) {
    BattleState state = pincer();
    battle::turnToFace(state, kLocke, BattlerSet::of(kSoldier));
    EXPECT_TRUE(state.facingRight.has(kLocke));
    battle::turnToFace(state, kLocke, BattlerSet::of(kGuard));
    EXPECT_FALSE(state.facingRight.has(kLocke));
}

TEST(TurnToFace, AMonsterTurnsToFaceThePartyMemberItAttacks) {
    BattleState state = pincer();
    battle::turnToFace(state, kSoldier, BattlerSet::of(kTerra));
    EXPECT_FALSE(state.facingRight.has(kSoldier));
    state.at(kSoldier).center.x = 40;
    battle::turnToFace(state, kSoldier, BattlerSet::of(kTerra));
    EXPECT_TRUE(state.facingRight.has(kSoldier));
}

TEST(TurnToFace, NoOneTurnsToFaceTheirOwnSide) {
    // _c19aa2 :23277-23278 and :23330-23331: a party member turns only for a monster target, a
    // monster only for a party member. Each attacker here faces away from where its target is.
    BattleState state = pincer();
    battle::turnToFace(state, kTerra, BattlerSet::of(kLocke));
    EXPECT_TRUE(state.facingRight.has(kTerra));
    state.facingRight.remove(kGuard);
    battle::turnToFace(state, kGuard, BattlerSet::of(kSoldier));
    EXPECT_FALSE(state.facingRight.has(kGuard));
    battle::turnToFace(state, kTerra, BattlerSet{});
    EXPECT_TRUE(state.facingRight.has(kTerra));
}

TEST(TurnToFace, TheFirstMonsterAimedAtIsFacedAheadOfAnyPartyMember) {
    // GetTargetID :28023-28035: a monster target first, the lowest-numbered one.
    BattleState state = pincer();
    using battle::FacedTarget;
    EXPECT_EQ(battle::facedTarget(BattlerSet::of(kTerra) | BattlerSet::of(kSoldier)),
              (FacedTarget{.monster = true, .number = 1}));
    EXPECT_EQ(battle::facedTarget(BattlerSet::of(kSoldier) | BattlerSet::of(kGuard)),
              (FacedTarget{.monster = true, .number = 0}));
    EXPECT_EQ(battle::facedTarget(BattlerSet::of(kLocke) | BattlerSet::of(kTerra)),
              (FacedTarget{.monster = false, .number = 0}));
    EXPECT_EQ(battle::facedTarget(BattlerSet{}), std::nullopt);
    // A monster aiming at a monster and a party member faces the monster, so does not turn.
    battle::turnToFace(state, kSoldier, BattlerSet::of(kTerra) | BattlerSet::of(kGuard));
    EXPECT_FALSE(state.facingRight.has(kSoldier));
}

// --- the comparison, read past the tables ------------------------------------------------------

// A front attack with the first fight's standing centers (A party member's x at 195, 8 in; the
// guard's sprite 4 x 6 tiles at (32, 88)): Terra at 203 facing left, monster 0 at (48, 112).
BattleState frontAttack() {
    BattleState state = makeAimableBattle();
    state.battleType = BattleType::Front;
    state.at(kTerra).center = {.x = 203, .y = 76};
    state.at(kLocke).center = {.x = 211, .y = 94};
    state.at(kGuard).center = {.x = 48, .y = 112};
    state.at(kSoldier).center = {.x = 80, .y = 80};
    state.facingRight = BattlerSet::of(kGuard) | BattlerSet::of(kSoldier);
    return state;
}

BattlerSet word(std::uint8_t party, std::uint8_t monsters) {
    return BattlerSet{BattleSlotMask(party), BattleSlotMask(monsters)};
}

TEST(TurnToFace, APartyMemberAimedAtMonsterBitSevenComparesMonsterOnesCenterY) {
    // _c19aa2 :23284-23293: the monster number less four, doubled, indexes the six center x words
    // and runs on into the center y words from monster 0, so bit 7 reads monster 1's center y. The
    // cartridge turned Terra right with monster slot 1's top y written so its center y was 250, and
    // left her facing left with it at 0.
    BattleState state = frontAttack();
    state.at(kSoldier).center.y = 250;
    battle::turnToFace(state, kTerra, word(0x00, 0x80));
    EXPECT_TRUE(state.facingRight.has(kTerra));

    state = frontAttack();
    state.at(kSoldier).center.y = 0;
    battle::turnToFace(state, kTerra, word(0x00, 0x80));
    EXPECT_FALSE(state.facingRight.has(kTerra));
}

TEST(TurnToFace, APartyMemberAimedAtMonsterBitSixComparesMonsterZerosCenterY) {
    BattleState state = frontAttack();
    state.at(kGuard).center.y = 210;
    battle::turnToFace(state, kTerra, word(0x00, 0x40));
    EXPECT_TRUE(state.facingRight.has(kTerra));
    state = frontAttack();
    battle::turnToFace(state, kTerra, word(0x00, 0x40));  // 112 is left of 203
    EXPECT_FALSE(state.facingRight.has(kTerra));
}

TEST(TurnToFace, APartyMemberComparesOnlyTheLowNineBits) {
    // :23289, :23292: both words masked to $01FF.
    BattleState state = frontAttack();
    state.at(kGuard).center.x = 512 + 250;
    battle::turnToFace(state, kTerra, BattlerSet::of(kGuard));
    EXPECT_TRUE(state.facingRight.has(kTerra));
}

TEST(TurnToFace, AMonsterAimedAtAPartyBitPastTheFourFacesTheMemberThatBitLessFourNames) {
    // _c19aa2 :23330-23336: the party number is masked to two bits. The guard faces right and
    // turns when its own center is at or past the member's; only the member named stands left of it.
    for (int bit = 4; bit < 8; ++bit) {
        BattleState state = frontAttack();
        for (int member = 0; member < battle::kPartySlots; ++member) {
            state.at(BattlerSlot::character(member)).center.x = member == bit - 4 ? 10 : 300;
        }
        battle::turnToFace(state, kGuard, word(static_cast<std::uint8_t>(1u << bit), 0x00));
        EXPECT_FALSE(state.facingRight.has(kGuard)) << "bit " << bit;
    }
}

TEST(TurnToFace, AMonsterAimedAtAMonsterBitPastTheSixTurnsNoOne) {
    // :23330-23331: GetTargetID names a monster whenever the monsters' byte is not zero, and a
    // monster does not turn for a monster, whatever party bits are set.
    BattleState state = frontAttack();
    state.at(kTerra).center.x = 10;
    battle::turnToFace(state, kGuard, word(0x01, 0x80));
    EXPECT_TRUE(state.facingRight.has(kGuard));
}

TEST(TurnToFace, APartyMemberAimedAtThePartyAloneTurnsNoOne) {
    BattleState state = frontAttack();
    battle::turnToFace(state, kTerra, word(0x02, 0x00));
    EXPECT_FALSE(state.facingRight.has(kTerra));
    battle::turnToFace(state, kTerra, word(0xF0, 0x00));
    EXPECT_FALSE(state.facingRight.has(kTerra));
}

TEST(TurnToFace, EqualCentersTurnTheAttackerWhicheverWayItFaces) {
    // :23299-23313 and :23344-23350: each branch turns on an unsigned "at or past".
    BattleState state = frontAttack();
    state.at(kGuard).center.x = 203;
    battle::turnToFace(state, kTerra, BattlerSet::of(kGuard));  // facing left: turns right
    EXPECT_TRUE(state.facingRight.has(kTerra));
    battle::turnToFace(state, kTerra, BattlerSet::of(kGuard));  // facing right: turns left
    EXPECT_FALSE(state.facingRight.has(kTerra));

    battle::turnToFace(state, kGuard, BattlerSet::of(kTerra));  // facing right: turns left
    EXPECT_FALSE(state.facingRight.has(kGuard));
    battle::turnToFace(state, kGuard, BattlerSet::of(kTerra));  // facing left: turns right
    EXPECT_TRUE(state.facingRight.has(kGuard));
}

TEST(TurnToFace, AControlledMonsterTurnsByTheWayItIsDrawn) {
    // :23341-23353 branch on the sprite's flip, which is the facing handed to the battle inverted
    // and flipped again for a controlled monster (UpdateFacingDir :39969-39973, $2F54 at
    // :22305-22316). The controlled guard faces right but is drawn as one facing left, so it turns
    // when the member stands at or right of it.
    BattleState state = frontAttack();
    state.flippedByControl.add(kGuard);
    state.at(kTerra).center.x = 10;
    battle::turnToFace(state, kGuard, BattlerSet::of(kTerra));
    EXPECT_TRUE(state.facingRight.has(kGuard));
    state.at(kTerra).center.x = 203;
    battle::turnToFace(state, kGuard, BattlerSet::of(kTerra));
    EXPECT_FALSE(state.facingRight.has(kGuard));
}

TEST(ChangeRow, TheBattlesRowFlipsAndNothingMoves) {
    // Cmd_14 battle_main.asm:4064-4070 and TargetEffect_2b :9280-9285 toggle $3AA1 bit 5 alone; the
    // picture's row and the member's place are the graphics program's.
    BattleState state = makeBattle();
    state.battleType = BattleType::Front;
    battle::layOutParty(state);
    const battle::Battler before = state.at(kTerra);
    battle::changeRow(state, kTerra);
    EXPECT_TRUE(state.at(kTerra).backRow);
    EXPECT_FALSE(state.at(kTerra).backRowShown);
    EXPECT_EQ(state.at(kTerra).partyPlace, before.partyPlace);
    EXPECT_EQ(state.at(kTerra).center, before.center);
    battle::changeRow(state, kGuard);
    EXPECT_TRUE(state.at(kGuard).backRow);
}

TEST(WalkToTheOtherRow, APartyMembersCenterMovesWithTheRowShown) {
    // CmdAnim_14 :27184-27229 and AnimCmd_80_53 :30679-30712 move the line 6 frames of 2 toward the new
    // row, the back-row angle (CharRowOffsetTbl), $80/$54 and CmdAnim_14 toggle the row byte
    // (:30661-30673, :27197), and UpdateCharXPos :8124-8161 places the member on it.
    BattleState state = makeBattle();
    state.battleType = BattleType::Front;
    battle::layOutParty(state);
    EXPECT_EQ(state.at(kTerra).center, (battle::BattlerCenter{.x = 203, .y = 76}));
    battle::walkToTheOtherRow(state, kTerra);
    EXPECT_TRUE(state.at(kTerra).backRowShown);
    EXPECT_FALSE(state.at(kTerra).backRow);
    EXPECT_EQ(state.at(kTerra).center.x, battle::partyMemberX(380, 68) + 8);
    battle::walkToTheOtherRow(state, kTerra);
    EXPECT_FALSE(state.at(kTerra).backRowShown);
    EXPECT_EQ(state.at(kTerra).center.x, 203);
    // A monster walks nowhere (:30665, :27187).
    const battle::Battler guard = state.at(kGuard);
    battle::walkToTheOtherRow(state, kGuard);
    EXPECT_EQ(state.at(kGuard).backRowShown, guard.backRowShown);
    EXPECT_EQ(state.at(kGuard).center, guard.center);
}

TEST(LayOutParty, AMemberStandsInTheRowThePictureShows) {
    // InitCharGfxMain :8279-8334 offsets the member's angle by the party block's row byte, the
    // graphics program's row.
    BattleState state = makeBattle();
    state.battleType = BattleType::Front;
    state.at(kTerra).backRow = true;
    state.at(kTerra).backRowShown = false;
    battle::layOutParty(state);
    EXPECT_EQ(state.at(kTerra).center, (battle::BattlerCenter{.x = 203, .y = 76}));
    state.at(kTerra).backRow = false;
    state.at(kTerra).backRowShown = true;
    battle::layOutParty(state);
    EXPECT_EQ(state.at(kTerra).center.x, battle::partyMemberX(380, 68) + 8);
}

TEST(WalkTheTargetsToTheOtherRow, EveryPartyMemberAimedAtButOneBouncedOffOrBlockedWithAShield) {
    // InitAnim :25747-25767 gives the animation a thread for each target aimed at, the reflect script
    // for a target it bounced off and the shield script for a block of type 3 in its place.
    BattleState state = makeBattle();
    state.battleType = BattleType::Front;
    battle::layOutParty(state);
    const BattlerSlot kBounced = BattlerSlot::character(1);
    const BattlerSlot kShielded = BattlerSlot::character(2);
    const BattlerSlot kWalks = BattlerSlot::character(3);
    battle::AttackAnimationParams params;
    params.targets = BattlerSet::of(kBounced) | BattlerSet::of(kShielded) | BattlerSet::of(kWalks) |
                     BattlerSet::of(kGuard);
    params.reflectedOff = BattlerSet::of(kBounced);
    params.blocks[2] = battle::BlockShown::Shield;
    battle::walkTheTargetsToTheOtherRow(state, params);
    EXPECT_FALSE(state.at(kTerra).backRowShown);
    EXPECT_FALSE(state.at(kBounced).backRowShown);
    EXPECT_FALSE(state.at(kShielded).backRowShown);
    EXPECT_TRUE(state.at(kWalks).backRowShown);
    EXPECT_FALSE(state.at(kWalks).backRow);
}

TEST(TurnToFaceTargets, EachAnimationTurnsItsAttackerAndIsRemembered) {
    BattleState state = pincer();
    const std::vector<BattleScriptCommand> script = {
        animation(BattleCommandId::FIGHT, kLocke, BattlerSet::of(kSoldier)),
        animation(BattleCommandId::MAGIC, kGuard, BattlerSet::of(kLocke)),
    };
    battle::turnToFaceTargets(state, script);
    EXPECT_TRUE(state.facingRight.has(kLocke));
    EXPECT_TRUE(state.facingRight.has(kGuard));
    EXPECT_EQ(state.animationTargets, BattlerSet::of(kLocke));
}

TEST(TurnToFaceTargets, MimicRowDefAndTheRouletteCursorTurnNoOne) {
    BattleState state = pincer();
    state.animationTargets = BattlerSet::of(kGuard);
    battle::AttackAnimation roulette = animation(BattleCommandId::FIGHT, kLocke, BattlerSet::of(kSoldier));
    roulette.what = battle::SpecialAnimation::RouletteCursor;
    const std::vector<BattleScriptCommand> script = {
        animation(BattleCommandId::MIMIC, kLocke, BattlerSet::of(kSoldier)),
        animation(BattleCommandId::ROW, kLocke, BattlerSet::of(kSoldier)),
        animation(BattleCommandId::DEF, kLocke, BattlerSet::of(kSoldier)),
        roulette,
    };
    battle::turnToFaceTargets(state, script);
    EXPECT_FALSE(state.facingRight.has(kLocke));
    EXPECT_EQ(state.animationTargets, BattlerSet::of(kGuard));
}

TEST(TurnToFaceTargets, AfterThePartyRunsNoPartyMemberTurnsForTheRestOfTheScript) {
    // CmdAnim_22 :27149-27152 sets w7e62a4; _c19aa2 :23272-23273 skips a party member while it is
    // set; BtlGfx_04 :22393 clears it for the next script.
    BattleState state = pincer();
    battle::AttackAnimation run = animation(BattleCommandId::FIGHT, kTerra, BattlerSet::of(kGuard));
    run.what = battle::SpecialAnimation::PartyRunsAway;
    const std::vector<BattleScriptCommand> script = {
        run,
        animation(BattleCommandId::FIGHT, kLocke, BattlerSet::of(kSoldier)),
        animation(BattleCommandId::FIGHT, kSoldier, BattlerSet::of(kLocke)),
    };
    battle::turnToFaceTargets(state, script);
    EXPECT_TRUE(state.facingRight.has(kTerra));   // ran without turning toward the guard
    EXPECT_FALSE(state.facingRight.has(kLocke));
    EXPECT_FALSE(state.facingRight.has(kSoldier));
    const std::vector<BattleScriptCommand> next = {
        animation(BattleCommandId::FIGHT, kLocke, BattlerSet::of(kSoldier))};
    battle::turnToFaceTargets(state, next);
    EXPECT_TRUE(state.facingRight.has(kLocke));
}

// CmdAnim_16 :27536-27540 turns before anything sets the animation's targets, so the first turn is by the word the
// last animation left; set_caster_animation :27306-27318 then takes the Jump's own targets, and the landing's
// animation turns the jumper by them (measured on the side attack with the top slot's targets written FFFF:
// tests/fixtures/battles/side-attack-jump-ffff.log, frame 437).
TEST(TurnToFaceTargets, AJumpLandsTurningByTheLastAnimationsTargetsAndThenByItsOwn) {
    // The last word names the soldier, on the right; the Jump's own targets none: the first turn stands.
    BattleState state = pincer();
    const std::vector<BattleScriptCommand> before = {
        animation(BattleCommandId::FIGHT, kGuard, BattlerSet::of(kSoldier) | BattlerSet::of(kTerra))};
    battle::turnToFaceTargets(state, before);
    EXPECT_FALSE(state.facingRight.has(kLocke));
    const std::vector<BattleScriptCommand> landingOnNoOne = {animation(BattleCommandId::JUMP, kLocke, BattlerSet{})};
    battle::turnToFaceTargets(state, landingOnNoOne);
    EXPECT_TRUE(state.facingRight.has(kLocke)) << "turned toward the soldier by the last word";
    EXPECT_EQ(state.animationTargets, BattlerSet{});

    // The last word names the soldier, on the right; the Jump lands on the guard, on the left: the second turn wins.
    BattleState again = pincer();
    battle::turnToFaceTargets(again, before);
    const std::vector<BattleScriptCommand> landing = {animation(BattleCommandId::JUMP, kLocke, BattlerSet::of(kGuard))};
    battle::turnToFaceTargets(again, landing);
    EXPECT_FALSE(again.facingRight.has(kLocke)) << "turned back toward the guard by the Jump's own targets";
    EXPECT_EQ(again.animationTargets, BattlerSet::of(kGuard));
}

TEST(TurnToFaceTargets, TheReadyStanceTurnsTheActorToItsTargets) {
    // GfxCmd_0c :21841-21842 runs init_all_anim, which sets the targets and turns.
    BattleState state = pincer();
    const std::vector<BattleScriptCommand> script = {
        battle::ReadyStance{.actor = kLocke, .command = BattleCommandId::FIGHT,
                            .targets = BattlerSet::of(kSoldier)}};
    battle::turnToFaceTargets(state, script);
    EXPECT_TRUE(state.facingRight.has(kLocke));
    EXPECT_EQ(state.animationTargets, BattlerSet::of(kSoldier));
}

TEST(TurnToFaceTargets, ATurnDecidesWhetherTheNextBlowLandsInTheBack) {
    // UpdateFacingDirection :3217-3260: in a pincer a monster's blow lands in the back of a party
    // member facing the same way. Locke faces left, toward the guard; once he turns to attack the
    // soldier he faces right, the way the guard faces.
    BattleState state = pincer();
    AttackInFlight blow;
    blow.record.traits.set(AttackTrait::PHYSICAL);
    EXPECT_FALSE(battle::hitInTheBack(state, blow, kGuard).has(kLocke));
    const std::vector<BattleScriptCommand> script = {
        animation(BattleCommandId::FIGHT, kLocke, BattlerSet::of(kSoldier))};
    battle::turnToFaceTargets(state, script);
    EXPECT_TRUE(battle::hitInTheBack(state, blow, kGuard).has(kLocke));
}

// --- laying out a battle -----------------------------------------------------------------------

// Monster names are not read here: every name record is blank.
const TextCorpus& noNames() {
    static const TextCorpus corpus = [] {
        std::array<std::vector<std::uint8_t>, kTextClassCount> buffers{};
        buffers[static_cast<std::size_t>(TextClass::MONSTER_NAME)].assign(3840, 0xFF);
        return TextCorpus{std::move(buffers)};
    }();
    return corpus;
}

TEST(LayOutParty, APartyMemberFightingAgainstThePartyFacesTheOtherWay) {
    // :8457-8467: CharDirTbl, then flipped for a character acting as an enemy.
    BattleState state = makeBattle();
    state.battleType = BattleType::Side;
    state.at(kLocke).actsAsEnemy = true;
    battle::layOutParty(state);
    EXPECT_FALSE(state.facingRight.has(kTerra));
    EXPECT_TRUE(state.facingRight.has(kLocke));
    EXPECT_TRUE(state.facingRight.has(BattlerSlot::character(2)));
    EXPECT_EQ(state.at(BattlerSlot::character(3)).side, FieldSide::Left);
}

class BattleLayoutCartridgeTest : public ::testing::Test {
protected:
    inline static IngestedCartridge cartridge_;

    static void SetUpTestSuite() { cartridge_ = ingestVanilla(); }

    static const MonsterSprites& sprites() { return cartridge_.content->monsterSprites; }

    // A battle in `formation` that the draw makes a `type` attack, for a party of three.
    static std::optional<BattleState> startAs(FormationId formation, BattleType type) {
        battle::NullExecutor executor;
        const game::Party party =
            battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR}).party;
        for (std::uint8_t frames = 0; frames < 60; ++frames) {
            battle::BattleStart start;
            start.formation = FormationRef::of(formation);
            start.playTimeFrames = frames;
            BattleState state = battle::startBattle(start, party, {}, noNames(), sprites(), executor);
            if (state.battleType == type) {
                return state;
            }
        }
        return std::nullopt;
    }
};

TEST_F(BattleLayoutCartridgeTest, APincerStartsWithEachGroupFacingTheParty) {
    // Tyranosaur ×2 is only ever a pincer: one on each side.
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    const auto state = startAs(FormationId::TYRANOSAUR_X2, BattleType::Pincer);
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->at(BattlerSlot::monster(0)).side, FieldSide::Left);
    EXPECT_EQ(state->at(BattlerSlot::monster(1)).side, FieldSide::Right);
    EXPECT_TRUE(state->facingRight.has(BattlerSlot::monster(0)));
    EXPECT_FALSE(state->facingRight.has(BattlerSlot::monster(1)));
    // The two side masks count every slot, empty ones by where their formation puts them
    // (CalcMonsterPos_02 :2742-2777, _c11607 :3006-3034): measured 3D and 02.
    EXPECT_EQ(state->pincerSides[0].bits, 0x3D);
    EXPECT_EQ(state->pincerSides[1].bits, 0x02);
    // CharDirTbl's pincer row: right, left, right, left.
    EXPECT_TRUE(state->facingRight.has(BattlerSlot::character(0)));
    EXPECT_FALSE(state->facingRight.has(BattlerSlot::character(1)));
    EXPECT_TRUE(state->facingRight.has(BattlerSlot::character(2)));
    EXPECT_TRUE(state->cannotRun);
}

TEST_F(BattleLayoutCartridgeTest, APincerWithEveryMonsterOnOneSideStillCannotBeRunFromAtFirst) {
    // InitBattle checks running (:6162, :15184-15193) before the battle graphics place the
    // monsters (:6197), so both sides read as every monster. The Latimeria stands alone on the
    // right, the five empty slots on the left (measured 3E and 01); once the check runs again it can
    // be run from, since no monster stands on the left.
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    auto state = startAs(FormationId::LATIMERIA, BattleType::Pincer);
    ASSERT_TRUE(state.has_value());
    EXPECT_EQ(state->pincerSides[0].bits, 0x3E);
    EXPECT_EQ(state->pincerSides[1].bits, 0x01);
    EXPECT_TRUE(state->cannotRun);
    battle::refreshRunDifficulty(*state);
    EXPECT_FALSE(state->cannotRun);
}

TEST_F(BattleLayoutCartridgeTest, TheNextFinalStageKeepsThePartysFacing) {
    // GfxCmd_12 :22118-22149 places the new formation's monsters; the party is left as it was.
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    battle::NullExecutor executor;
    battle::BattleStart start;
    start.formation = FormationRef::of(kFinalBattleFormations[0]);
    start.finalBattleOrder = {0, 1, 2, 3};
    const game::Party party = battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE,
                                               CharacterPropId::EDGAR, CharacterPropId::SABIN})
                                  .party;
    BattleState finished = battle::startBattle(start, party, {}, noNames(), sprites(), executor);
    finished.facingRight.add(kLocke);
    finished.animationTargets = BattlerSet::of(kGuard);
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[1]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), sprites(), executor);
    EXPECT_TRUE(next.facingRight.has(kLocke));
    EXPECT_FALSE(next.facingRight.has(kTerra));
    EXPECT_EQ(next.animationTargets, BattlerSet::of(kGuard));
}

// A battle in `formation` as `type`, with the formation's monsters in their slots and laid out.
BattleState laidOut(FormationId formation, BattleType type, const MonsterSprites& sprites) {
    BattleState state = makeAimableBattle();
    state.formation = formation;
    state.battleType = type;
    const Formation& record = getFormation(formation);
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        battle::Battler& battler = state.at(BattlerSlot::monster(position));
        battler.monster.reset();
        if (!record.slotEmpty(static_cast<std::size_t>(position))) {
            battler.monster = record.monsterId(static_cast<std::size_t>(position));
        }
    }
    battle::layOutMonsters(state, sprites);
    return state;
}

TEST_F(BattleLayoutCartridgeTest, AMonsterSlotWithNoMonsterStandsWhereItsFormationPutsItWithNoWidth) {
    // The graphics program's start clears every slot's size (_c2d3d5 :43456-43460) and loads one only
    // for a slot holding a monster (LoadMonsterStencil :4649-4652), so an empty slot is placed like any
    // other with a width of zero (_c10659 :1036-1050). Measured: the first fight's four empty slots at
    // (0, 0) in a front, back and pincer attack and (48, 0) in a side attack; formation 109's empty
    // slot 1 at (96, 0), (160, 0), (96, 0) and (144, 0).
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    const std::array<std::pair<BattleType, int>, 4> guards = {
        {{BattleType::Front, 0}, {BattleType::Back, 0}, {BattleType::Pincer, 0}, {BattleType::Side, 48}}};
    for (const auto& [type, x] : guards) {
        const BattleState state = laidOut(FormationId::GUARD_X2, type, sprites());
        for (int position : {0, 1, 4, 5}) {
            EXPECT_EQ(state.at(BattlerSlot::monster(position)).center, (battle::BattlerCenter{.x = x, .y = 0}))
                << "battle type " << static_cast<int>(type) << ", slot " << position;
        }
    }
    const std::array<std::pair<BattleType, int>, 4> slotOne = {
        {{BattleType::Front, 96}, {BattleType::Back, 160}, {BattleType::Pincer, 96}, {BattleType::Side, 144}}};
    for (const auto& [type, x] : slotOne) {
        const BattleState state = laidOut(FormationId::HARVESTER_GABBLDEGAK_X2, type, sprites());
        EXPECT_EQ(state.at(kSoldier).center, (battle::BattlerCenter{.x = x, .y = 0}))
            << "battle type " << static_cast<int>(type);
    }
}

TEST_F(BattleLayoutCartridgeTest, AStanceAimedAtAnEmptySlotComparesWhereThatSlotStands) {
    // _c19aa2 :23297-23306: a party member facing right turns left when its center x is at or past
    // the target's. Measured with a Jump's ready stance by member 0 (center 53, facing right) in a back
    // attack: aimed at formation 109's empty slot 1 (center 160) it kept facing right; aimed at the
    // first fight's empty slot 0 (center 0) it turned left.
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    BattleState harvesters = laidOut(FormationId::HARVESTER_GABBLDEGAK_X2, BattleType::Back, sprites());
    harvesters.at(kTerra).center = {.x = 53, .y = 76};
    harvesters.facingRight.add(kTerra);
    battle::turnToFace(harvesters, kTerra, word(0x00, 0x02));
    EXPECT_TRUE(harvesters.facingRight.has(kTerra));

    BattleState guards = laidOut(FormationId::GUARD_X2, BattleType::Back, sprites());
    guards.at(kTerra).center = {.x = 53, .y = 76};
    guards.facingRight.add(kTerra);
    battle::turnToFace(guards, kTerra, word(0x00, 0x01));
    EXPECT_FALSE(guards.facingRight.has(kTerra));
}

TEST_F(BattleLayoutCartridgeTest, AReinforcementStandsWithItsSpriteBeforeItAppears) {
    // A slot holding a monster that is not yet present is loaded like any other (InitMonsterGfx
    // :5352-5364): measured in formation 40, slot 3's sprite 2 x 5 tiles with its center at (64, 92).
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    const auto state = startAs(FormationId::OFFICER_B_DAY_SUIT, BattleType::Front);
    ASSERT_TRUE(state.has_value());
    const battle::Battler& reinforcement = state->at(BattlerSlot::monster(3));
    EXPECT_FALSE(reinforcement.present);
    EXPECT_EQ(reinforcement.spriteSize, (MonsterSpriteSize{.width = 2, .height = 5}));
    EXPECT_EQ(reinforcement.center, (battle::BattlerCenter{.x = 64, .y = 92}));
}

TEST_F(BattleLayoutCartridgeTest, AFormationChangeKeepsTheSizeOfASlotItLeavesEmpty) {
    // A formation change loads the new monsters' sizes and clears none (GfxCmd_12 :22146-22149,
    // InitMonsterGfx :5343-5350): a slot the new formation leaves empty stands at its new place plus
    // the size the old monster's sprite had.
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    BattleState state = laidOut(FormationId::SHORT_ARM_LONG_ARM_FACE, BattleType::Front, sprites());
    state.formation = FormationId::GIRL_SLEEP;
    const Formation& girl = getFormation(FormationId::GIRL_SLEEP);
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        battle::Battler& battler = state.at(BattlerSlot::monster(position));
        battler.monster.reset();
        if (!girl.slotEmpty(static_cast<std::size_t>(position))) {
            battler.monster = girl.monsterId(static_cast<std::size_t>(position));
        }
    }
    battle::layOutMonsters(state, sprites());
    EXPECT_EQ(state.at(BattlerSlot::monster(0)).spriteSize, (MonsterSpriteSize{.width = 8, .height = 8}));
    EXPECT_EQ(state.at(BattlerSlot::monster(0)).center, (battle::BattlerCenter{.x = 32, .y = 32}));
    EXPECT_EQ(state.at(BattlerSlot::monster(4)).spriteSize, (MonsterSpriteSize{.width = 4, .height = 4}));
    EXPECT_EQ(state.at(BattlerSlot::monster(4)).center, (battle::BattlerCenter{.x = 16, .y = 16}));
    EXPECT_EQ(state.at(BattlerSlot::monster(1)).center, (battle::BattlerCenter{.x = 0, .y = 0}));
    const auto box = monsterSpriteBox(girl.vramMap(), 2);
    ASSERT_TRUE(box.has_value());
    const MonsterSpriteSize girlSize = sprites().size(girl.monsterId(2), *box);
    EXPECT_EQ(state.at(BattlerSlot::monster(2)).spriteSize, girlSize);
    EXPECT_EQ(state.at(BattlerSlot::monster(2)).center,
              (battle::BattlerCenter{.x = girl.positionX(2) + girlSize.width * 4,
                                     .y = girl.positionY(2) + girlSize.height * 4}));
}

TEST_F(BattleLayoutCartridgeTest, TheNextFinalStageKeepsTheSizeOfEachSlotItLeavesEmpty) {
    // The final battle's next stage loads its own monsters' sizes and clears none (measured at the
    // first change, 471 to 512): slots 0, 1 and 4, held by the second stage and empty in the third,
    // keep their sizes and stand at their new places moved by them.
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    battle::NullExecutor executor;
    battle::BattleStart start;
    start.formation = FormationRef::of(kFinalBattleFormations[1]);
    start.finalBattleOrder = {0, 1, 2, 3};
    const game::Party party = battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE,
                                               CharacterPropId::EDGAR, CharacterPropId::SABIN})
                                  .party;
    BattleState finished = battle::startBattle(start, party, {}, noNames(), sprites(), executor);
    finished.outcome = battle::BattleEnded{.reason = battle::BattleEndReason::FinalBattleNextStage,
                                           .nextFormation = kFinalBattleFormations[2]};
    const BattleState next =
        battle::startNextFinalBattleStage(finished, battle::writeBack(finished), start, noNames(), sprites(), executor);
    const Formation& third = getFormation(kFinalBattleFormations[2]);
    for (int position : {0, 1, 4}) {
        const MonsterSpriteSize held = finished.at(BattlerSlot::monster(position)).spriteSize;
        const auto at = static_cast<std::size_t>(position);
        ASSERT_NE(held, MonsterSpriteSize{}) << "slot " << position;
        ASSERT_TRUE(third.slotEmpty(at)) << "slot " << position;
        EXPECT_EQ(next.at(BattlerSlot::monster(position)).spriteSize, held) << "slot " << position;
        EXPECT_EQ(next.at(BattlerSlot::monster(position)).center,
                  (battle::BattlerCenter{.x = third.positionX(at) + held.width * 4,
                                         .y = third.positionY(at) + held.height * 4}))
            << "slot " << position;
    }
}

TEST_F(BattleLayoutCartridgeTest, TheFirstFightStandsEveryoneWhereTheCartridgeDoes) {
    // Measured on the cartridge at the first fight's stances: the party's x 195, 203, 211, 218 at
    // depths 68, 86, 104, 122, each center 8 right and below; the two guards' sprites 4 x 6 tiles
    // with their top-left corners at (32, 88) and (64, 56).
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    const auto state = startAs(FormationId::GUARD_X2, BattleType::Front);
    ASSERT_TRUE(state.has_value());
    const std::array<battle::BattlerCenter, 4> party = {{{203, 76}, {211, 94}, {219, 112}, {226, 130}}};
    for (int member = 0; member < battle::kPartySlots; ++member) {
        EXPECT_EQ(state->at(BattlerSlot::character(member)).center, party[static_cast<std::size_t>(member)])
            << "member " << member;
    }
    // The two guards stand in monster slots 2 and 3.
    EXPECT_EQ(state->at(BattlerSlot::monster(2)).center, (battle::BattlerCenter{.x = 48, .y = 112}));
    EXPECT_EQ(state->at(BattlerSlot::monster(3)).center, (battle::BattlerCenter{.x = 80, .y = 80}));
    // Handed to the battle program as measured: every slot on the first side, and every monster slot
    // facing right with no party member.
    EXPECT_EQ(state->pincerSides[0].bits, 0x3F);
    EXPECT_EQ(state->pincerSides[1].bits, 0x00);
    EXPECT_EQ(state->facingRight, BattlerSet::allMonsters());
}

// --- the proof: the layout stands every battler where the original's tables do --------------------

// Where the original stands a party member (CalcCharXPos :8171-8197): on a line leaning `angle`
// from a point 104 pixels above the screen, at depth `y`, about the middle at x = 120. The depth
// is a byte, as there. A party member's middle is 8 pixels in (_c10659 :1091).
constexpr int kApexAbovePx = 104;
constexpr int kPartyMiddleX = 120;
constexpr int kPartyHalfWidthPx = 8;

int partyMemberCenter(int angle, int y) {
    const int depth = (y + kApexAbovePx) & 0xFF;
    const int lean = (angle & 0x1FF) - 256;
    const int left = lean >= 0 ? kPartyMiddleX + ((lean * depth) >> 8)
                               : kPartyMiddleX - (((-lean - 1) * depth) >> 8) - 1;
    return left + kPartyHalfWidthPx;
}

// A step forward to attack moves 24 pixels (GfxCmd_0d :23133-23203 steps back 8 frames of 3).
constexpr int kStepForwardPx = 24;

// The colosseum's formation centers its one monster (InitMonsterPos :2858-2891) and stands the
// fighter at depth 104 (:8370-8376).
constexpr int colosseumMonsterLeft(int widthPx) {
    return ((128 - widthPx) >> 1) + 24;
}
constexpr int kColosseumGroundY = 128;
constexpr int kColosseumFighterY = 104;

struct Standing {
    int center;
    int centerY;
    FieldSide side;
    bool held;  // a monster is in the slot
};

// Every monster slot's place in `formation` in battle type `type`: its center from the formation's
// place and the size in tiles of the sprite in it (_c10659 :1036-1050), an empty slot's size zero
// (_c2d3d5 :43456-43460). The colosseum centers its one monster, in slot 0 (InitMonsterPos
// :2858-2891).
std::vector<std::pair<std::size_t, Standing>> monstersOf(
    const Formation& formation, FormationId id, BattleType type,
    const std::function<MonsterSpriteSize(std::size_t, MonsterId)>& size, MonsterId colosseumOpponent) {
    std::vector<std::pair<std::size_t, Standing>> out;
    for (std::size_t slot = 0; slot < 6; ++slot) {
        const bool held = !formation.slotEmpty(slot);
        const bool colosseum = held && id == FormationId::PUGS;
        const MonsterId monster = colosseum ? colosseumOpponent : formation.monsterId(slot);
        const MonsterSpriteSize tiles = held ? size(slot, monster) : MonsterSpriteSize{};
        battle::MonsterPlacement placed = placeMonster(type, formation.positionX(slot), formation.positionY(slot), tiles);
        int top = formation.positionY(slot);
        const int height = tiles.height * 8;
        if (colosseum) {
            placed.left = colosseumMonsterLeft(placed.width);
            const MonsterVerticalAlignment alignment = getMonsterAlignment(monster);
            top = alignment == MonsterVerticalAlignment::CEILING
                      ? 0
                      : kColosseumGroundY - height + colosseumAlignOffset(alignment);
        }
        out.push_back({slot, Standing{.center = placed.left + tiles.width * 4, .centerY = top + tiles.height * 4,
                                      .side = placed.side, .held = held}});
    }
    return out;
}

bool possible(const FormationAux& aux, BattleType type) {
    switch (type) {
    case BattleType::Front: return aux.frontPossible();
    case BattleType::Back: return aux.backPossible();
    case BattleType::Pincer: return aux.pincerPossible();
    case BattleType::Side: return aux.sidePossible();
    }
    return false;
}

// The original's answer: is the target to the right of the attacker? Equal middles turn the
// attacker whichever way it faces, which no side can say.
enum class Answer { Right, Left, Toggles };

Answer byPosition(int attacker, int target) {
    return target > attacker ? Answer::Right : target < attacker ? Answer::Left : Answer::Toggles;
}

Answer bySide(FieldSide attacker, FieldSide target) {
    return target > attacker ? Answer::Right : target < attacker ? Answer::Left : Answer::Toggles;
}

struct Disagreement {
    FormationId formation;
    BattleType type;
    int partySlot;  // the party slot; a monster's slot plus 4; -1 for a scripted battle's cast; -2 the side masks
    bool backRow;
};

// Every party place a battle type gives: each slot, front row and back, on the battle type's
// depths and the magitek train car's.
template <typename Visit>
void forEachPartyPlace(BattleType type, Visit visit) {
    const auto row = static_cast<std::size_t>(type);
    for (std::size_t slot = 0; slot < 4; ++slot) {
        for (bool backRow : {false, true}) {
            for (std::size_t depths : {row, std::size_t{4}}) {
                const int angle = kExpectedPartyAngle[row][slot] + (backRow ? kExpectedPartyBackRowAngle[row][slot] : 0);
                visit(static_cast<int>(slot), backRow, partyMemberCenter(angle, kExpectedPartyY[depths][slot]));
            }
        }
    }
}

TEST_F(BattleLayoutCartridgeTest, TheLayoutStandsEveryBattlerAtTheCentersTheTablesGive) {
    // For every formation and every battle type it allows: each monster slot's center from its place
    // and sprite, an empty slot's with no width, the two side masks over all six slots, and each party
    // member's center, front row and back, on the battle type's depths and the magitek train car's, as
    // layOutMonsters() and layOutParty() stand them — equal to the centers and masks the cartridge's
    // tables give, and no party member's center x ever a monster's. The colosseum's
    // fighter against every monster; the scripted battles' cast at their own places
    // (_c2be6e :41368-41424, InitCharGfxMain :8379-8393: angle 2x + 128, depth 2y).
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    const auto sizeIn = [](const Formation& formation) {
        return [&formation](std::size_t slot, MonsterId monster) {
            const auto box = monsterSpriteBox(formation.vramMap(), slot);
            return box ? sprites().size(monster, *box) : MonsterSpriteSize{};
        };
    };
    int compared = 0;
    int emptyAndHeld = 0;
    std::vector<Disagreement> wrong;
    const auto check = [&](const FormationEntry& entry, BattleType type, int slot, bool backRow,
                           const battle::BattlerCenter& laid, int expectedX, int expectedY,
                           const std::vector<std::pair<std::size_t, Standing>>& monsters) {
        bool agrees = laid.x == expectedX && laid.y == expectedY;
        for (const auto& [monsterSlot, monster] : monsters) {
            if (!monster.held) {
                continue;
            }
            ++compared;
            agrees = agrees && monster.center != laid.x;
        }
        if (!agrees) {
            wrong.push_back({entry.id, type, slot, backRow});
        }
    };

    for (const FormationEntry& entry : formations()) {
        const FormationAux& aux = getFormationAux(entry.id);
        for (BattleType type : kBattleTypes) {
            if (!possible(aux, type)) {
                continue;
            }
            const auto row = static_cast<std::size_t>(type);
            const bool colosseum = entry.id == FormationId::PUGS;
            for (int opponent = 0; opponent < (colosseum ? 384 : 1); ++opponent) {
                const auto monsterId = static_cast<MonsterId>(opponent);
                const auto monsters = monstersOf(entry.record, entry.id, type, sizeIn(entry.record), monsterId);
                BattleState state;
                state.formation = entry.id;
                state.battleType = type;
                state.colosseum = colosseum;
                for (std::size_t slot = 0; slot < 6; ++slot) {
                    battle::Battler& battler = state.at(BattlerSlot::monster(static_cast<int>(slot)));
                    if (!entry.record.slotEmpty(slot)) {
                        battler.monster = colosseum ? monsterId : entry.record.monsterId(slot);
                    }
                }
                battle::layOutMonsters(state, sprites());
                // The two side masks (_c1145a :2648-2656, _c11467 :2662-2669, CalcMonsterPos_02
                // :2742-2777): every slot on the first in a front attack, on the second in a back or
                // side attack, and in a pincer attack each slot on the side it stands on.
                std::array<std::uint8_t, 2> sides{};
                for (const auto& [slot, monster] : monsters) {
                    ++emptyAndHeld;
                    const battle::Battler& laid = state.at(BattlerSlot::monster(static_cast<int>(slot)));
                    if (laid.center != battle::BattlerCenter{.x = monster.center, .y = monster.centerY} ||
                        laid.side != monster.side) {
                        wrong.push_back({entry.id, type, static_cast<int>(slot) + 4, false});
                    }
                    const bool first = type == BattleType::Front ||
                                       (type == BattleType::Pincer && monster.side == FieldSide::Left);
                    sides[first ? 0 : 1] |= static_cast<std::uint8_t>(1u << slot);
                }
                if (state.pincerSides[0].bits != sides[0] || state.pincerSides[1].bits != sides[1]) {
                    wrong.push_back({entry.id, type, -2, false});
                }
                for (bool train : {false, true}) {
                    for (bool backRow : {false, true}) {
                        state.backgroundShown = train ? BattleBackgroundId::MAGITEK_TRAIN : BattleBackgroundId{};
                        for (int slot = 0; slot < battle::kPartySlots; ++slot) {
                            state.at(BattlerSlot::character(slot)).backRowShown = backRow;
                        }
                        battle::showTheParty(state);
                        battle::layOutParty(state);
                        for (std::size_t slot = 0; slot < 4; ++slot) {
                            const int angle = kExpectedPartyAngle[row][slot] +
                                              (backRow ? kExpectedPartyBackRowAngle[row][slot] : 0);
                            int y = kExpectedPartyY[train ? 4 : row][slot];
                            if (colosseum && slot == 0) {
                                y = kColosseumFighterY;
                            }
                            check(entry, type, static_cast<int>(slot), backRow,
                                  state.at(BattlerSlot::character(static_cast<int>(slot))).center,
                                  partyMemberCenter(angle, y), y + kPartyHalfWidthPx, monsters);
                        }
                    }
                }
            }
            if (!aux.characterAiEnabled()) {
                continue;
            }
            // Gau's place on the Veldt is not among them: his entry gives no place, and he appears
            // only once every monster is down (:11933-11942), so never faces one.
            const auto setupId = static_cast<CharAiId>(aux.characterAiIndex());
            const CharAiSetup& setup = charAiSetup(setupId);
            const auto monsters = monstersOf(entry.record, entry.id, type, sizeIn(entry.record), MonsterId{});
            BattleState state;
            state.formation = entry.id;
            state.battleType = type;
            state.scriptedSetup = setupId;
            // Each cast member a record holds, in its entry's slot: the walk matches a setup's entries to the slots
            // whose block a record match wrote (btlgfx_main.asm:41384-41386).
            for (std::size_t slot = 0; slot < 4; ++slot) {
                const CharAiSlot& cast = setup.slots[slot];
                battle::Battler& member = state.at(BattlerSlot::character(static_cast<int>(slot)));
                member.actor = cast.isEmpty() ? std::nullopt : std::optional(cast.character.characterProperties());
                if (member.actor) {
                    member.record = slot;
                }
            }
            battle::showTheParty(state);
            battle::layOutParty(state);
            for (std::size_t slot = 0; slot < 4; ++slot) {
                const CharAiSlot& cast = setup.slots[slot];
                if (cast.isEmpty() || cast.x == 0xFF) {
                    continue;
                }
                check(entry, type, -1, false, state.at(BattlerSlot::character(static_cast<int>(slot))).center,
                      partyMemberCenter(2 * cast.x + 128, 2 * cast.y), 2 * cast.y + kPartyHalfWidthPx, monsters);
            }
        }
    }
    EXPECT_GT(compared, 50000);
    EXPECT_GT(emptyAndHeld, 6 * 576);
    EXPECT_TRUE(wrong.empty()) << wrong.size() << " places disagree, first in formation "
                               << (wrong.empty() ? -1 : static_cast<int>(wrong.front().formation)) << " slot "
                               << (wrong.empty() ? 0 : wrong.front().partySlot);
}

TEST_F(BattleLayoutCartridgeTest, AStepForwardCarriesPartyMemberZeroPastAMonsterInTwoSideAttacks) {
    // A party member that has stepped forward toward one monster and is then shown attacking
    // another: in two side-attack formations the step takes party member 0, front row, past a
    // monster whose middle is at 184, and the original turns it around. The side rule does not
    // follow the step; these twelve are every place it differs.
    OSTINATO_REQUIRE_CARTRIDGE(cartridge_);
    std::set<FormationId> where;
    int count = 0;
    for (const FormationEntry& entry : formations()) {
        const FormationAux& aux = getFormationAux(entry.id);
        for (BattleType type : kBattleTypes) {
            if (!possible(aux, type)) {
                continue;
            }
            const auto& row = battle::partyLayout(type);
            const auto monsters = monstersOf(entry.record, entry.id, type,
                                             [&](std::size_t slot, MonsterId monster) {
                                                 const auto box = monsterSpriteBox(entry.record.vramMap(), slot);
                                                 return box ? sprites().size(monster, *box) : MonsterSpriteSize{};
                                             },
                                             MonsterId{});
            forEachPartyPlace(type, [&](int slot, bool backRow, int center) {
                const FieldSide side = battle::sideOfSlope(row.slots[static_cast<std::size_t>(slot)].slope);
                for (const auto& [firstSlot, first] : monsters) {
                    if (!first.held) {
                        continue;
                    }
                    const int stepped = center + (first.center > center ? kStepForwardPx : -kStepForwardPx);
                    for (const auto& [nextSlot, next] : monsters) {
                        if (!next.held || byPosition(stepped, next.center) == bySide(side, next.side)) {
                            continue;
                        }
                        ++count;
                        where.insert(entry.id);
                        EXPECT_EQ(type, BattleType::Side);
                        EXPECT_EQ(slot, 0);
                        EXPECT_FALSE(backRow);
                        EXPECT_EQ(next.center, 184);
                    }
                }
            });
        }
    }
    EXPECT_EQ(count, 12);
    EXPECT_EQ(where, (std::set<FormationId>{FormationId::CEPHALER_X3, FormationId::OROG_POWERDEMON_X2}));
}

}  // namespace
}  // namespace ostinato::test
