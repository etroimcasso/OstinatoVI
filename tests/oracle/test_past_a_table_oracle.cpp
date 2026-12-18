// Whole battles the cartridge stops where it jumps through a table past its end (tools/damage-trace/README.md
// § The battle whole): a level up whose esper's bonus lies past the table of bonuses, and a command past the table
// of commands, written into an action's slot or picked at random by a Muddled member. The cartridge's battle stops
// at that jump, and a battle checked whole is compared at every step up to it.
//
// Every test asks the cartridge on the engine's machine and skips in a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/battle_end.h"
#include "battle/battle_state.h"
#include "battle/rewards.h"
#include "cartridge/cells/status/effects.h"
#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/game_limits.h"
#include "ostinato/status_id.h"
#include "oracle/damage_oracle.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/whole_battle.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using trace::DamageOracle;
namespace cells = cartridge::cells;

// The sweep's drawn battles each case looks through for one that suits it.
constexpr int kDrawsLooked = 100;
// An esper whose row's level-up bonus byte lies past the seventeen bonuses (battle_main.asm:15842-15859).
constexpr std::uint8_t kEsperWithABonusPastTheTable = 87;
// The level a record is set back to, so its experience has the next level many times over.
constexpr std::uint8_t kFirstLevel = 1;
// A command past the fifty-two the table of commands holds (:4157-4209), and one whose bit the random pick's
// confused test reads past its table's four bytes and finds set (RandCharAction :692-696, the twelve bytes after
// ConfusedCmdTbl and BerserkCmdTbl :754-768).
constexpr std::uint8_t kCommandPastTheTable = 0x40;
constexpr std::uint8_t kCommandPastTheTableThePickLetsThrough = 0x41;
// A battler's first action slot when it has none.
constexpr std::uint8_t kNoActionSlot = 0xFF;

class PastATableOracleTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        image_ = new std::vector<std::uint8_t>{vanillaRom()};
        content_ = new assets::IngestedContent{assets::ingestCartridge(image())};
    }
    static void TearDownTestSuite() {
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

    static trace::BattleScenario drawn(std::mt19937& rng, const DamageOracle& oracle) {
        return trace::drawBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                         oracle.cartridge());
    }

    static trace::PortBattle portRun(const trace::BattleScenario& scenario) {
        return trace::portBattle(scenario, content().text, content().monsterSprites, content().characterSheets);
    }

    static bool won(const trace::PortBattle& port) {
        return port.result && std::holds_alternative<battle::BattleWon>(port.result->outcome) && !port.steps.empty() &&
               !port.steps.front().colosseum;
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
};

std::vector<std::uint8_t>* PastATableOracleTest::image_ = nullptr;
assets::IngestedContent* PastATableOracleTest::content_ = nullptr;

// A won battle on the sweep's draws whose first seated member with a record is given an esper whose bonus lies
// past the table of bonuses, and is set back to level 1 with the most experience a record holds, so the win levels
// it up; the record's place among the party's records.
struct LevelUpPastTheTable {
    trace::BattleScenario scenario;
    std::size_t record = 0;
};

// A level up whose esper's bonus is $11-$7F jumps through the table of bonuses past its seventeen
// (DoLevelUp :15775-15786): the cartridge's battle stops at that jump, after its last loop step, and the battle is
// the port's at every step up to it. Its row of the reach table is the level up's stop.
TEST_F(PastATableOracleTest, ALevelUpThroughABonusPastItsTableStopsThere) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::uint8_t bonus = static_cast<std::uint8_t>((*content().esperProperties)[kEsperWithABonusPastTheTable].bonus);
    ASSERT_GE(bonus, 17);
    ASSERT_LT(bonus, 0x80);
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        std::optional<LevelUpPastTheTable> found;
        for (int draw = 0; draw < kDrawsLooked && !found; ++draw) {
            const trace::BattleScenario scenario = drawn(rng, oracle);
            const trace::PortBattle port = portRun(scenario);
            if (!won(port)) {
                continue;
            }
            for (int position = 0; position < battle::kPartySlots && !found; ++position) {
                const std::optional<std::size_t> record = port.steps.front().at(battle::BattlerSlot::character(position)).record;
                if (!record) {
                    continue;
                }
                trace::BattleScenario tried = scenario;
                game::CharacterRecord& leveled = tried.start.cells.party.characters[*record];
                leveled.esper = EquippedEsper::fromByte(kEsperWithABonusPastTheTable);
                leveled.level = kFirstLevel;
                leveled.experience = kMaxExperience;
                const trace::PortBattle triedPort = portRun(tried);
                if (won(triedPort) && triedPort.result->party.characters[*record].level > kFirstLevel) {
                    found = LevelUpPastTheTable{.scenario = tried, .record = *record};
                }
            }
        }
        ASSERT_TRUE(found) << "no won battle of " << kDrawsLooked << " levels up a member with that esper";
        const trace::BattleCheck check = oracle.checkBattle(found->scenario);
        EXPECT_EQ(check.differences, "") << trace::describe(found->scenario);
        EXPECT_FALSE(check.cartridge.ended);
        ASSERT_TRUE(check.cartridge.stoppedPastATable);
        EXPECT_EQ(check.cartridge.stoppedPastATable->where, trace::PastATable::LevelUpBonus);
        EXPECT_EQ(check.cartridge.stoppedPastATable->index, bonus);
        EXPECT_EQ(check.cartridge.steps.size(), check.port.steps.size());
        const std::vector<std::string_view> reached = trace::battleReached(found->scenario, check);
        EXPECT_NE(std::find(reached.begin(), reached.end(), trace::battleStopRows()[0]), reached.end());
        EXPECT_EQ(std::find(reached.begin(), reached.end(), std::string_view{"won"}), reached.end());
    });
}

// A command past the table of commands jumps through it past its fifty-two (ExecCmd :3110-3113): written on the
// cartridge's side alone into the slot of the action the next step runs, the cartridge's battle stops at the jump
// in that step, and every step before it is the port's.
TEST_F(PastATableOracleTest, ACommandPastItsTableStopsAtItsJump) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        // The first drawn battle with a step at which a battler's first action is a command the port runs before
        // the next step: the cartridge's slot of that action ($32CC,x, the battler's first action) is written.
        std::optional<trace::BattleScenario> written;
        std::size_t writtenAt = 0;
        for (int draw = 0; draw < kDrawsLooked && !written; ++draw) {
            const trace::BattleScenario scenario = drawn(rng, oracle);
            const trace::BattleCheck plain = oracle.checkBattle(scenario);
            if (!plain.differences.empty() || plain.cartridge.stoppedPastATable) {
                continue;
            }
            const std::vector<battle::BattleState>& states = plain.port.steps;
            for (std::size_t step = 1; step + 1 < plain.cartridge.steps.size() && !written; ++step) {
                for (int index = 0; index < battle::kBattlerSlots; ++index) {
                    const battle::BattlerSlot battler = battle::BattlerSlot::fromIndex(index);
                    const std::deque<battle::Action>& now = states[step].at(battler).actions;
                    const std::deque<battle::Action>& next = states[step + 1].at(battler).actions;
                    if (now.empty() || !std::holds_alternative<battle::CommandAction>(now.front()) ||
                        next.size() >= now.size()) {
                        continue;
                    }
                    const std::uint8_t slot =
                        plain.cartridge.steps[step].cells[cartridge::cells::kFirstAction + 2u * static_cast<std::uint32_t>(index) -
                                                          cartridge::cells::kWorkRam];
                    if (slot == kNoActionSlot) {
                        continue;
                    }
                    trace::BattleScenario tried = scenario;
                    tried.cartridgeWrites.push_back(trace::StepCellWrite{
                        .step = step, .at = cartridge::cells::kActionCommand + 2u * slot, .bytes = {kCommandPastTheTable}});
                    written = tried;
                    writtenAt = step;
                    break;
                }
            }
        }
        ASSERT_TRUE(written) << "no drawn battle of " << kDrawsLooked << " runs a command from a slot";
        const trace::BattleCheck check = oracle.checkBattle(*written);
        EXPECT_EQ(check.differences, "") << trace::describe(*written);
        ASSERT_TRUE(check.cartridge.stoppedPastATable);
        EXPECT_EQ(check.cartridge.stoppedPastATable->where, trace::PastATable::Command);
        EXPECT_EQ(check.cartridge.stoppedPastATable->index, kCommandPastTheTable);
        EXPECT_EQ(check.cartridge.steps.size(), writtenAt + 1);
    });
}

// The random pick of a Muddled party member (RandCharAction :656-745) lets a row of $41 through its confused test,
// which reads it past the table's four bytes (:692-696), and queues it with attack 0 and no targets; the step that
// runs it jumps through the table of commands past its fifty-two (ExecCmd :3110-3113). The member's rows are
// written $41 on both sides: the cartridge's battle stops at that jump, and every step before it is the port's,
// which picks the same row with the same draw and queues it. A battle whose picks all come up Fight is looked past.
TEST_F(PastATableOracleTest, TheRandomPickOfARowPastTheCommandTableStopsAtItsJump) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        // The first drawn battle in which a Muddled member's record holds a command, given the row past the command
        // table in place of each command it holds, and in which the cartridge then stops at the command's jump.
        std::optional<trace::BattleCheck> stopped;
        std::optional<trace::BattleScenario> written;
        battle::BattlerSlot picker = battle::BattlerSlot::character(0);
        for (int draw = 0; draw < kDrawsLooked && !stopped; ++draw) {
            trace::BattleScenario scenario = drawn(rng, oracle);
            const trace::PortBattle port = portRun(scenario);
            if (port.steps.empty()) {
                continue;
            }
            for (int position = 0; position < battle::kPartySlots; ++position) {
                const battle::Battler& member = port.steps.front().at(battle::BattlerSlot::character(position));
                if (!member.record ||
                    !scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)].has(StatusId::CONFUSE)) {
                    continue;
                }
                for (BattleCommandId& command : scenario.start.cells.party.characters[*member.record].commands) {
                    if (command != BattleCommandId::NONE) {
                        command = static_cast<BattleCommandId>(kCommandPastTheTableThePickLetsThrough);
                    }
                }
                trace::BattleCheck check = oracle.checkBattle(scenario);
                if (check.cartridge.stoppedPastATable) {
                    stopped = std::move(check);
                    written = scenario;
                    picker = battle::BattlerSlot::character(position);
                }
                break;
            }
        }
        ASSERT_TRUE(stopped) << "no Muddled member of " << kDrawsLooked << " drawn battles picked the row";
        EXPECT_EQ(stopped->differences, "") << trace::describe(*written);
        EXPECT_FALSE(stopped->cartridge.ended);
        EXPECT_EQ(stopped->cartridge.stoppedPastATable->where, trace::PastATable::Command);
        EXPECT_EQ(stopped->cartridge.stoppedPastATable->index, kCommandPastTheTableThePickLetsThrough);
        // The port queued the picked row before the step the cartridge stopped in.
        const std::size_t reached = stopped->cartridge.steps.size();
        ASSERT_LE(reached, stopped->port.steps.size());
        const bool queued = std::any_of(stopped->port.steps.begin(), stopped->port.steps.begin() + reached,
                                        [&](const battle::BattleState& state) {
                                            const std::deque<battle::Action>& actions = state.at(picker).actions;
                                            return std::any_of(actions.begin(), actions.end(), [](const battle::Action& action) {
                                                const auto* command = std::get_if<battle::CommandAction>(&action);
                                                return command != nullptr &&
                                                       command->command == static_cast<BattleCommandId>(
                                                                               kCommandPastTheTableThePickLetsThrough);
                                            });
                                        });
        EXPECT_TRUE(queued);
    });
}

}  // namespace
}  // namespace ostinato::test
