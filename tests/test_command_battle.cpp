// A whole battle fought to a win on the battle's own executor: the party's Fights carried out by
// CommandExecutor through BattleSim, with the battle's own damage and statuses (BattleHooks).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "battle/battle_sim.h"
#include "battle/battle_hooks.h"
#include "battle/command_executor.h"
#include "battle/past_a_table.h"
#include "battle_test_support.h"
#include "party_test_support.h"

namespace ostinato::test {
namespace {

using battle::BattleInput;
using battle::BattleRequest;
using battle::BattlerSet;
using battle::BattlerSlot;
using battle::BattleSim;
using battle::BattleState;

std::string nameOf(const battle::BattleScriptCommand& command) {
    return std::visit(
        [](const auto& c) -> std::string {
            using T = std::decay_t<decltype(c)>;
            if constexpr (std::is_same_v<T, battle::ReadyStance>) return "ReadyStance";
            else if constexpr (std::is_same_v<T, battle::StepBack>) return "StepBack";
            else if constexpr (std::is_same_v<T, battle::AttackAnimation>) return "AttackAnimation";
            else return "other";
        },
        command);
}

TEST(CommandBattle, ThreeFightersBeatLoboWithFights) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::LOBO);
    BattleSim battle(start,
                     battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::EDGAR}).party,
                     {}, blankMonsterNames(), noMonsterSprites(), executor);
    const BattlerSlot lobo = BattlerSlot::monster(0);
    ASSERT_TRUE(battle.state().at(lobo).present);
    const std::uint16_t loboHp = battle.state().at(lobo).hp;

    std::vector<BattleRequest> log;
    std::vector<battle::PlayerAction> answers;
    for (int frame = 0; frame < 20000 && !battle.result(); ++frame) {
        battle.tick(BattleInput{.playerActions = std::exchange(answers, {})});
        for (BattleRequest& request : battle.takeRequests()) {
            if (const auto* menu = std::get_if<battle::OpenBattleMenu>(&request)) {
                answers.push_back({.character = menu->character,
                                   .command = BattleCommandId::FIGHT,
                                   .targets = BattlerSet::of(lobo)});
            }
            log.push_back(std::move(request));
        }
    }
    ASSERT_TRUE(battle.result().has_value());
    EXPECT_TRUE(std::holds_alternative<battle::BattleWon>(battle.result()->outcome));
    EXPECT_TRUE(battle.state().at(lobo).status.has(StatusId::DEAD));
    EXPECT_EQ(battle.state().at(lobo).hp, 0);

    // The log: the scene opens, the fighters step forward, swing and step back, and the scene
    // closes last. Every swing is a Fight: a party member's at Lobo, or Lobo's own at a party member.
    ASSERT_FALSE(log.empty());
    EXPECT_TRUE(std::holds_alternative<battle::OpenBattleScene>(log.front()));
    EXPECT_TRUE(std::holds_alternative<battle::CloseBattleScene>(log.back()));
    int stances = 0;
    int stepsBack = 0;
    int swings = 0;
    int loboSwings = 0;
    std::vector<int> damageToLobo;
    std::string sequence;
    for (const BattleRequest& request : log) {
        const auto* script = std::get_if<battle::RunBattleScript>(&request);
        if (script == nullptr) {
            continue;
        }
        for (const battle::BattleScriptCommand& command : script->commands) {
            sequence += nameOf(command) + " ";
            if (std::holds_alternative<battle::ReadyStance>(command)) ++stances;
            if (std::holds_alternative<battle::StepBack>(command)) ++stepsBack;
            if (const auto* swing = std::get_if<battle::AttackAnimation>(&command)) {
                ++swings;
                EXPECT_EQ(std::get<BattleCommandId>(swing->what), BattleCommandId::FIGHT);
                if (swing->params.attacker.isCharacter()) {
                    EXPECT_EQ(swing->params.targets, BattlerSet::of(lobo));
                } else {
                    // Lobo's script (ai_script.asm:39-45): every fighter here is level 1, so its
                    // block for a party member at level 7 or above is skipped and each turn is its
                    // Battle attack, a Fight, aimed at one party member.
                    ++loboSwings;
                    EXPECT_EQ(swing->params.attacker, lobo);
                    EXPECT_EQ(swing->params.targets.count(), 1);
                    EXPECT_TRUE(swing->params.targets.monstersOnly().empty());
                }
            }
            if (const auto* shown = std::get_if<battle::DamageNumbersShown>(&command)) {
                for (const battle::DamageNumber& number : shown->numbers) {
                    if (number.target == lobo && !number.miss) {
                        EXPECT_FALSE(number.heals);
                        damageToLobo.push_back(number.amount);
                    }
                }
            }
        }
    }
    RecordProperty("scripts", sequence);
    EXPECT_GT(stances, 0);
    // Lobo's gauge fills before the fighters bring it down, so it takes its turn.
    EXPECT_GT(loboSwings, 0);
    // Every swing is followed by a step back; a fighter still standing ready when Lobo falls never
    // swings.
    EXPECT_GE(stepsBack, swings);
    // Every hit on Lobo showed its damage, and the damage shown took it from full HP to 0: the
    // hits before the last one left it standing.
    ASSERT_FALSE(damageToLobo.empty());
    EXPECT_GE(swings, static_cast<int>(damageToLobo.size()));
    int total = 0;
    for (const int amount : damageToLobo) {
        EXPECT_GT(amount, 0);
        total += amount;
    }
    EXPECT_GE(total, loboHp);
    EXPECT_LT(total - damageToLobo.back(), loboHp);
    RecordProperty("damage", total);
    EXPECT_EQ(std::count_if(log.begin(), log.end(),
                            [](const BattleRequest& r) { return std::holds_alternative<battle::AddItemObtained>(r); }),
              0);
}

// A command past the battle's fifty-two command bodies jumps through the command table past its end (ExecCmd
// :3110-3113): the executor records the jump and runs nothing.
TEST(CommandBattle, ACommandPastTheTableRecordsTheJumpAndRunsNothing) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::LOBO);
    BattleSim battle(start, battleWithParty({CharacterPropId::TERRA}).party, {}, blankMonsterNames(),
                     noMonsterSprites(), executor);
    BattleState& state = battle.state();
    const BattlerSlot terra = BattlerSlot::character(0);
    const BattlerSlot lobo = BattlerSlot::monster(0);
    for (const std::uint8_t past : {battle::kCommandTableRows, std::uint8_t{0x7F}}) {
        state.handedToTheCartridge.reset();
        const std::uint16_t loboHp = state.at(lobo).hp;
        const std::uint8_t levelBefore = state.lastAttackLevel;
        const std::vector<battle::BattleScriptCommand> script = executor.execute(
            state, terra,
            battle::CommandAction{.command = static_cast<BattleCommandId>(past), .targets = BattlerSet::of(lobo)});
        EXPECT_TRUE(script.empty()) << static_cast<int>(past);
        ASSERT_TRUE(state.handedToTheCartridge) << static_cast<int>(past);
        EXPECT_EQ(*state.handedToTheCartridge,
                  (battle::JumpPastATable{.where = battle::PastATable::Command, .index = past}));
        EXPECT_EQ(state.at(lobo).hp, loboHp);
        EXPECT_EQ(state.lastAttackLevel, levelBefore);
    }
}

// A command no route queues as a command — one of the battle's own actions' commands, which run through their own
// bodies, or a byte with bit 7 — has no body here.
TEST(CommandBattle, ACommandWithNoRouteThrows) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor(hooks, blankMonsterNames(), noMonsterSprites());
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::LOBO);
    BattleSim battle(start, battleWithParty({CharacterPropId::TERRA}).party, {}, blankMonsterNames(),
                     noMonsterSprites(), executor);
    const BattlerSlot terra = BattlerSlot::character(0);
    for (const BattleCommandId command : {battle::kDamageOverTimeCommand, static_cast<BattleCommandId>(0x33),
                                          static_cast<BattleCommandId>(0x80)}) {
        EXPECT_THROW(executor.execute(battle.state(), terra, battle::CommandAction{.command = command}),
                     std::logic_error)
            << static_cast<int>(command);
        EXPECT_FALSE(battle.state().handedToTheCartridge);
    }
}

}  // namespace
}  // namespace ostinato::test
