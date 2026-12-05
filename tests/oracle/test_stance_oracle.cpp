// A battler's advance wait ending, run on the cartridge (_gaugefull, battle/battle_main.asm:5731-5790) and on
// the port (battle::startAdvanceWait()) over the same laid loop step: a Jump's ready stance faces the targets
// the top action slot holds, whatever action holds or last held it.
//
// Each case lays a step whose lists were built through battle/actions.h, so the port's top slot is what the
// cartridge's AddToQueue would have made of the same adds (:12815-12826), and the writer puts its holder in
// slot 127. Every case is checked three ways: the cartridge and the port agree on the stance's script and the
// state after it (DamageOracle::checkStance()), and the cartridge's stance carries the targets the listing
// gives for the case: slot 127's, read at :5779 with Y left at $FE by UpdateCharGfxBuf (:5773,
// :15259-15275).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/action_queue.h"
#include "battle/attack.h"
#include "battle/actions.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "data/ai_scripts.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/status_id.h"

#include "oracle/damage_oracle.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/stance.h"
#include "scenarios/damage/damage.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using battle::BattlerSet;
using battle::BattlerSlot;
using trace::DamageOracle;

const BattlerSlot kJumper = BattlerSlot::character(0);
const BattlerSlot kOtherMember = BattlerSlot::character(1);
const BattlerSlot kFirstMonster = BattlerSlot::monster(0);

class StanceOracleTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        image_ = new std::vector<std::uint8_t>{vanillaRom()};
        content_ = new assets::IngestedContent{assets::ingestCartridge(image())};
    }
    static void TearDownTestSuite() {
        delete base_;
        base_ = nullptr;
        delete content_;
        content_ = nullptr;
        delete image_;
        image_ = nullptr;
    }

    static std::span<const std::uint8_t> image() { return assets::stripCopierHeader(*image_); }
    static const assets::IngestedContent& content() { return *content_; }

    static void ready(DamageOracle& oracle) {
        oracle.start();
        oracle.useText(content().text);
        oracle.useMonsterSprites(content().monsterSprites);
    }

    // The step every case starts from: the first drawn loop step with four party members seated and
    // standing and the first monster on the field and standing. Every battler's actions and counterattacks
    // and the interrupting actions are taken off through battle/actions.h, the lines emptied, the party's
    // statuses that hold a turn or turn its aim cleared, and the top slot left free holding no targets.
    static const trace::LoopStep& base(DamageOracle& oracle) {
        if (base_ == nullptr) {
            std::mt19937 rng{trace::kSweepSeed};
            while (base_ == nullptr) {
                trace::LoopStep step = trace::drawLoopStep(rng, content().text, content().monsterSprites,
                                                           *content().noDanceBackground, oracle.cartridge());
                battle::BattleState& state = step.state;
                int standing = 0;
                for (int position = 0; position < battle::kPartySlots; ++position) {
                    const battle::Battler& member = state.at(BattlerSlot::character(position));
                    standing += member.actor && member.present && !member.status.has(StatusId::DEAD) ? 1 : 0;
                }
                const battle::Battler& monster = state.at(kFirstMonster);
                if (standing != battle::kPartySlots || !monster.present || monster.status.has(StatusId::DEAD)) {
                    continue;
                }
                for (int index = 0; index < battle::kBattlerSlots; ++index) {
                    const BattlerSlot slot = BattlerSlot::fromIndex(index);
                    while (!state.at(slot).actions.empty()) {
                        battle::removeAction(state, slot);
                    }
                    while (!state.at(slot).counterActions.empty()) {
                        battle::removeCounterAction(state, slot);
                    }
                }
                while (!state.immediateActions.empty()) {
                    (void)battle::takeImmediateAction(state);
                }
                state.advanceWaitQueue = {};
                state.actionQueue = {};
                state.counterQueue = {};
                state.actingBattler.reset();
                state.counteringBattler.reset();
                state.topActionSlot = battle::TopActionSlot{};
                for (int position = 0; position < battle::kPartySlots; ++position) {
                    battle::Battler& member = state.at(BattlerSlot::character(position));
                    for (const StatusId status : {StatusId::CONFUSE, StatusId::ZOMBIE, StatusId::IMP,
                                                  StatusId::HIDE, StatusId::CHANT, StatusId::BERSERK,
                                                  StatusId::STOP, StatusId::SLEEP, StatusId::PETRIFY}) {
                        member.status.clear(status);
                    }
                    member.charmedBy.reset();
                    member.mayActAfterJump = true;
                    member.heldByStatus = false;
                    member.aiTakesTurns = false;
                }
                state.statusChanged = {};
                base_ = new trace::LoopStep{std::move(step)};
            }
        }
        return *base_;
    }

    // A Jump by `actor` at the first monster.
    static battle::CommandAction jumpAt(BattlerSlot target) {
        return battle::CommandAction{.command = BattleCommandId::JUMP, .targets = BattlerSet::of(target)};
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
    static trace::LoopStep* base_;
};

std::vector<std::uint8_t>* StanceOracleTest::image_ = nullptr;
assets::IngestedContent* StanceOracleTest::content_ = nullptr;
trace::LoopStep* StanceOracleTest::base_ = nullptr;

// The ready stance the cartridge played, as its block holds it; none when it played none.
std::optional<battle::ReadyStance> stanceOf(const DamageOracle::StanceRun& run) {
    for (const trace::ScriptCommandRead& read : run.script) {
        if (const auto* stance = read.command ? std::get_if<battle::ReadyStance>(&*read.command) : nullptr) {
            return *stance;
        }
    }
    return std::nullopt;
}

// The case run both ways: the cartridge and the port agree, and the cartridge's stance faces `faced`.
void expectStanceFaces(DamageOracle& oracle, const trace::StanceCase& c, BattlerSet faced) {
    EXPECT_EQ(oracle.checkStance(c), "") << trace::describe(c);
    const std::optional<battle::ReadyStance> stance = stanceOf(oracle.stance(c));
    ASSERT_TRUE(stance.has_value()) << "no ready stance: " << trace::describe(c);
    EXPECT_EQ(stance->command, BattleCommandId::JUMP);
    EXPECT_EQ(stance->targets, faced) << trace::describe(c);
}

// A Jump added while no waiting action holds the top slot takes it, and its stance faces its own targets.
TEST_F(StanceOracleTest, AJumpThatTakesAFreeTopSlotFacesItsOwnTargets) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::addAction(c.step.state, kJumper, jumpAt(kFirstMonster));
        ASSERT_TRUE(c.step.state.topActionSlot.holder.has_value());
        expectStanceFaces(oracle, c, c.step.state.topActionSlot.targets);
    });
}

// A Jump added below a Fight that holds the top slot: its stance faces the Fight's targets.
TEST_F(StanceOracleTest, AJumpBelowAFightHoldingTheTopSlotFacesTheFightsTargets) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::BattleState& state = c.step.state;
        const BattlerSet fightTargets = BattlerSet::of(kJumper);
        battle::addAction(state, kOtherMember,
                          battle::CommandAction{.command = BattleCommandId::FIGHT, .targets = fightTargets});
        battle::addAction(state, kJumper, jumpAt(kFirstMonster));
        expectStanceFaces(oracle, c, fightTargets);
    });
}

// The top slot's holder taken off after the Jump was added below it: the slot is free and keeps the
// holder's targets, which the stance faces.
TEST_F(StanceOracleTest, AJumpAfterTheTopSlotsHolderIsGoneFacesItsStaleTargets) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::BattleState& state = c.step.state;
        const BattlerSet fightTargets = BattlerSet::of(kOtherMember);
        battle::addAction(state, kOtherMember,
                          battle::CommandAction{.command = BattleCommandId::FIGHT, .targets = fightTargets});
        battle::addAction(state, kJumper, jumpAt(kFirstMonster));
        battle::removeAction(state, kOtherMember);
        ASSERT_FALSE(state.topActionSlot.holder.has_value());
        expectStanceFaces(oracle, c, fightTargets);
    });
}

// Palidor's jump goes to the front of the carried member's list (TargetEffect_13 :9217) with no targets
// (:9229), taking the free top slot: its stance faces what the slot holds as the stance's re-aim leaves it.
TEST_F(StanceOracleTest, PalidorsJumpInTheTopSlotFacesWhatTheSlotHolds) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::BattleState& state = c.step.state;
        battle::addActionAtFront(state, kJumper, battle::CommandAction{.command = BattleCommandId::JUMP});
        ASSERT_TRUE(state.topActionSlot.holder.has_value());
        EXPECT_EQ(state.topActionSlot.targets, BattlerSet{});
        const trace::PortStance port = trace::portStance(c);
        expectStanceFaces(oracle, c, port.state.topActionSlot.targets);
    });
}

// Mimic repeating a Jump: the jumper's list holds the Jump Mimic became, and Mimic holds a Jump to repeat,
// so the stance's word store (:5763-5764) leaves the Jump's attack byte, $3F29, at 0.
TEST_F(StanceOracleTest, AMimickedJumpFacesTheTopSlotsTargets) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::BattleState& state = c.step.state;
        state.mimic.replayJump = true;
        state.mimic.jumpTargets = BattlerSet::of(kFirstMonster);
        const BattlerSet fightTargets = BattlerSet::of(BattlerSlot::character(2));
        battle::addAction(state, kOtherMember,
                          battle::CommandAction{.command = BattleCommandId::FIGHT, .targets = fightTargets});
        battle::addAction(state, kJumper, jumpAt(kFirstMonster));
        expectStanceFaces(oracle, c, fightTargets);
    });
}

// A monster's script dialog holding the top slot (`21 23 00/FE`, as the cartridge stores it): its targets
// are the dialog number's high byte and the first byte of the script's next step, which the stance faces.
TEST_F(StanceOracleTest, AScriptsDialogHoldingTheTopSlotIsWhatTheStanceFaces) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::BattleState& state = c.step.state;
        battle::addAction(state, kFirstMonster, battle::MonsterDialogAction{.dialog = 73, .nextStepByte = 0xFB});
        battle::addAction(state, kJumper, jumpAt(kFirstMonster));
        expectStanceFaces(oracle, c, BattlerSet{BattleSlotMask(0x00), BattleSlotMask(0xFB)});
    });
}

// The same with a script's effect holding the slot (`30 03 00/F3`): the step's third byte and the next
// step's first.
TEST_F(StanceOracleTest, AScriptsEffectHoldingTheTopSlotIsWhatTheStanceFaces) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::BattleState& state = c.step.state;
        battle::addAction(state, kFirstMonster,
                          battle::AiEffectAction{.effect = AiEffect::RecruitGau, .nextStepByte = 0xF3});
        battle::addAction(state, kJumper, jumpAt(kFirstMonster));
        expectStanceFaces(oracle, c, BattlerSet{BattleSlotMask(0x00), BattleSlotMask(0xF3)});
    });
}

// The same with a script's variable change holding the slot: Kefka's counter at the Sealed Gate adds one to
// battle variable 0 and ends (`F8 00 81`, then `FF`), so the stance faces the step's third byte and the
// next step's first.
TEST_F(StanceOracleTest, AScriptsVariableChangeHoldingTheTopSlotIsWhatTheStanceFaces) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::BattleState& state = c.step.state;
        battle::addAction(state, kFirstMonster,
                          battle::BattleVariableAction{.variable = AiVariable::battle(0),
                                                       .change = AiVariableChange::Add,
                                                       .amount = 1,
                                                       .nextStepByte = 0xFF});
        battle::addAction(state, kJumper, jumpAt(kFirstMonster));
        expectStanceFaces(oracle, c, BattlerSet{BattleSlotMask(0x81), BattleSlotMask(0xFF)});
    });
}

// A command past the menu's thirty returns before the stance (:5747-5749): the Roulette target's command
// $1E, made by a party member, plays none on either side.
TEST_F(StanceOracleTest, ACommandPastTheMenusThirtyPlaysNoStance) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::StanceCase c{.step = base(oracle), .actor = kJumper};
        battle::addAction(c.step.state, kJumper,
                          battle::CommandAction{.command = battle::kRouletteCommand,
                                                .targets = BattlerSet::of(kFirstMonster)});
        EXPECT_EQ(oracle.checkStance(c), "") << trace::describe(c);
        EXPECT_FALSE(stanceOf(oracle.stance(c)).has_value());
    });
}

}  // namespace
}  // namespace ostinato::test
