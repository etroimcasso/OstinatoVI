// Whole battles handed to the cartridge's battle program where they jump through a table past its end
// (tools/damage-trace/README.md § The battle whole): a level up whose esper's bonus lies past the table of bonuses,
// and a command past the table of commands, written into an action's slot or picked at random by a Muddled member.
// Both sides take the jump in the same step; from it the port's battle is the cartridge's battle program kept running
// beside it, and a battle checked whole is compared at every step before the jump and at every loop frame wait both
// battle programs reach after it, to where they close, stall or reset.
//
// Every test asks the cartridge on the engine's machine and skips in a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h).

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/battle_end.h"
#include "battle/battle_state.h"
#include "battle/past_a_table.h"
#include "battle/rewards.h"
#include "cartridge/course.h"
#include "cartridge/cells/status/effects.h"
#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/game_limits.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"
#include "oracle/battle/measured_start.h"
#include "oracle/damage_oracle.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/start.h"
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

class HandedToTheCartridgeOracleTest : public ::testing::Test {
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

    // A seated record of `scenario`'s party given a command row past the table in its last row, so the battle keeps a
    // run (battle::jumpsArePossible()), where no member of the scenario's first step is Muddled or Berserk, who could pick
    // it; false where there is no such record or the first step adds either status.
    static bool givenACommandRowPastTheTable(trace::BattleScenario& scenario) {
        for (const StatusSet& added : scenario.firstStep.statusesAdded) {
            if (added.has(StatusId::CONFUSE) || added.has(StatusId::BERSERK)) {
                return false;
            }
        }
        return givenACommandRowPastTheTableNoOneReads(scenario);
    }

    // The same row laid with no look at the first step's statuses, for a party that cannot pick it whatever it is
    // given; false where no seat holds a record.
    static bool givenACommandRowPastTheTableNoOneReads(trace::BattleScenario& scenario) {
        const trace::PortBattle port = trace::portBattle(scenario, content().text, content().monsterSprites,
                                                         content().characterSheets);
        if (port.steps.empty()) {
            return false;
        }
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const std::optional<std::size_t> record = port.steps.front().at(battle::BattlerSlot::character(position)).record;
            if (!record) {
                continue;
            }
            scenario.start.cells.party.characters[*record].commands.back() =
                static_cast<BattleCommandId>(battle::kCommandTableRows);
            return true;
        }
        return false;
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
};

std::vector<std::uint8_t>* HandedToTheCartridgeOracleTest::image_ = nullptr;
assets::IngestedContent* HandedToTheCartridgeOracleTest::content_ = nullptr;

// The one jump both sides took, asserted to be `where`'s at `index` in the same step; the check's lines are the
// message where the sides part. Prints the cells the landing read first, counted by holder.
void expectHandedAt(const trace::BattleCheck& check, trace::PastATable where, std::uint8_t index) {
    std::printf("%s\n", trace::landingReadsByHolderLine(check.landingReadsByHolder).c_str());
    ASSERT_FALSE(check.cartridge.jumpsPastATable.empty());
    EXPECT_EQ(check.cartridge.jumpsPastATable.front().jump.where, where);
    EXPECT_EQ(check.cartridge.jumpsPastATable.front().jump.index, index);
    ASSERT_TRUE(check.port.handedOver);
    EXPECT_EQ(check.port.handedOver->where, where);
    EXPECT_EQ(check.port.handedOver->index, index);
    ASSERT_TRUE(check.port.handedAtStep);
    EXPECT_EQ(check.cartridge.jumpsPastATable.front().step, *check.port.handedAtStep);
    EXPECT_EQ(*check.port.handedAtStep + 1, check.port.steps.size());
    EXPECT_NE(check.cartridge.course, cartridge::HandedCourse::Running);
    EXPECT_TRUE(check.port.handedCourse);
}

// A won battle on the sweep's draws whose first seated member with a record is given an esper whose bonus lies
// past the table of bonuses, and is set back to level 1 with the most experience a record holds, so the win levels
// it up; the record's place among the party's records.
struct LevelUpPastTheTable {
    trace::BattleScenario scenario;
    std::size_t record = 0;
};

// A level up whose esper's bonus is $11-$7F jumps through the table of bonuses past its seventeen
// (DoLevelUp :15775-15786): both sides take the jump in the win's last loop step, the battle is the port's at every
// step up to it and the cartridge's battle program's from it, and the two battle programs agree to where they settle.
// Its row of the reach table is the level up's jump.
TEST_F(HandedToTheCartridgeOracleTest, ALevelUpThroughABonusPastItsTableRunsOnTheCartridge) {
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
                // The port's battle hands over at the win's level-up: the esper byte names a row past the espers, so
                // the battle keeps a run, and the record's level-up takes the jump.
                const trace::PortBattle triedPort = portRun(tried);
                if (triedPort.handedOver && triedPort.handedOver->where == trace::PastATable::LevelUpBonus) {
                    found = LevelUpPastTheTable{.scenario = tried, .record = *record};
                }
            }
        }
        ASSERT_TRUE(found) << "no won battle of " << kDrawsLooked << " levels up a member with that esper";
        const trace::BattleCheck check = oracle.checkBattle(found->scenario);
        EXPECT_EQ(check.differences, "") << trace::describe(found->scenario);
        expectHandedAt(check, trace::PastATable::LevelUpBonus, bonus);
        const std::vector<std::string_view> reached = trace::battleReached(found->scenario, check);
        EXPECT_NE(std::find(reached.begin(), reached.end(), trace::battleJumpRows()[0]), reached.end());
        EXPECT_EQ(std::find(reached.begin(), reached.end(), std::string_view{"won"}), reached.end());
    });
}

// A command past the table of commands jumps through it past its fifty-two (ExecCmd :3110-3113): written on both
// sides over the command of the action the next step runs, both sides take the jump in that step, every step before
// it is the port's, and the two battle programs agree from it to where they settle. The battle keeps a run because a
// seated record is given a command row past the table, which no one picks: no member of it is Muddled or Berserk.
TEST_F(HandedToTheCartridgeOracleTest, ACommandPastItsTableRunsOnTheCartridge) {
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
            trace::BattleScenario scenario = drawn(rng, oracle);
            if (!givenACommandRowPastTheTable(scenario)) {
                continue;
            }
            const trace::BattleCheck plain = oracle.checkBattle(scenario);
            if (!plain.differences.empty() || !plain.cartridge.jumpsPastATable.empty() || !plain.port.keptARun) {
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
                    tried.portWrites.push_back(trace::StepCommandWrite{
                        .step = step, .battler = index, .command = static_cast<BattleCommandId>(kCommandPastTheTable)});
                    written = tried;
                    writtenAt = step;
                    break;
                }
            }
        }
        ASSERT_TRUE(written) << "no drawn battle of " << kDrawsLooked << " runs a command from a slot";
        const trace::BattleCheck check = oracle.checkBattle(*written);
        EXPECT_EQ(check.differences, "") << trace::describe(*written);
        expectHandedAt(check, trace::PastATable::Command, kCommandPastTheTable);
        EXPECT_EQ(check.port.steps.size(), writtenAt + 1);
    });
}

// Two landings on the second battle that no drawn battle reaches. The console's landing of command $78 there stalled
// with its stack in the register space: the party is in Magitek armor and picks no command at random (RandMagitekAction
// is taken first, battle_main.asm:536-546). The landing of command $6A fell through InitParty's tail into the battle loop
// at the loop's own depth and ran on without the dispatch's return: no random pick of any party lets $6A through, since
// the confused test masks every member's rows and the berserk test a Berserk member's (RandCharAction :689-703), and no
// command of the battle's own reaches the dispatch with it. Each is reached by the command written at the dispatch: over
// the second battle's measured start, every seat Berserk at the first step, the first step at which a seated member's
// first action is a command the port runs before the next step has the command written over that action on both sides.
// Both sides take the jump at the command in that step, agree from it to where they settle, and settle on a named
// course.
//
// The measured start alone keeps no run: no seat is empty, no esper byte lies past the espers and no command row past
// the table. A seated record is given a command row past the table in its last row, so the battle keeps one, and no one
// reads that row: every seated member is in Magitek armor, whose rows are built with every command but Fight, Magic,
// Item and Mimic made empty on both sides (battle_main.asm:13710-13739), and whose automatic action is the Magitek beam,
// taken before the random pick that reads the rows (:543-546).
class CommandWrittenAtTheDispatchOracleTest : public HandedToTheCartridgeOracleTest,
                                              public ::testing::WithParamInterface<std::uint8_t> {};

TEST_P(CommandWrittenAtTheDispatchOracleTest, OnTheSecondBattleRunsOnTheCartridge) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::uint8_t command = GetParam();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        trace::BattleScenario scenario{
            .start = trace::measuredBattleStart(oracle.cartridge(), cells::MeasuredBattle::TheSecondBattle),
            .model = trace::measuredPresentationModel(trace::kSweepSeed)};
        for (StatusSet& added : scenario.firstStep.statusesAdded) {
            added.set(StatusId::BERSERK);
        }
        ASSERT_TRUE(givenACommandRowPastTheTableNoOneReads(scenario)) << "no seat of the second battle holds a record";
        const trace::BattleCheck plain = oracle.checkBattle(scenario);
        ASSERT_EQ(plain.differences, "");
        ASSERT_TRUE(plain.port.keptARun) << "the second battle's start keeps no run on the cartridge";
        std::optional<trace::BattleScenario> written;
        std::size_t writtenAt = 0;
        const std::vector<battle::BattleState>& states = plain.port.steps;
        for (std::size_t step = 1; step + 1 < plain.cartridge.steps.size() && step + 1 < states.size() && !written;
             ++step) {
            for (int position = 0; position < battle::kPartySlots; ++position) {
                const battle::BattlerSlot member = battle::BattlerSlot::character(position);
                if (!states[step].at(member).record) {
                    continue;
                }
                const std::deque<battle::Action>& now = states[step].at(member).actions;
                const std::deque<battle::Action>& next = states[step + 1].at(member).actions;
                if (now.empty() || !std::holds_alternative<battle::CommandAction>(now.front()) ||
                    next.size() >= now.size()) {
                    continue;
                }
                const std::uint8_t slot =
                    plain.cartridge.steps[step].cells[cells::kFirstAction + 2u * static_cast<std::uint32_t>(member.index()) -
                                                      cells::kWorkRam];
                if (slot == kNoActionSlot) {
                    continue;
                }
                trace::BattleScenario tried = scenario;
                tried.cartridgeWrites.push_back(
                    trace::StepCellWrite{.step = step, .at = cells::kActionCommand + 2u * slot, .bytes = {command}});
                tried.portWrites.push_back(trace::StepCommandWrite{
                    .step = step, .battler = member.index(), .command = static_cast<BattleCommandId>(command)});
                written = tried;
                writtenAt = step;
                break;
            }
        }
        ASSERT_TRUE(written) << "no step of the second battle runs a party member's command from a slot";
        const trace::BattleCheck check = oracle.checkBattle(*written);
        EXPECT_EQ(check.differences, "") << trace::describe(*written);
        expectHandedAt(check, trace::PastATable::Command, command);
        EXPECT_EQ(check.port.steps.size(), writtenAt + 1);
        const std::vector<std::string_view> reached = trace::battleReached(*written, check);
        std::string courses;
        bool aCourseReached = false;
        for (int row = 0; row <= static_cast<int>(trace::HandedCourseRow::StalledWithItsStackOutsideWorkRam); ++row) {
            const std::string_view name = trace::handedCourseRow(static_cast<trace::HandedCourseRow>(row));
            if (std::find(reached.begin(), reached.end(), name) != reached.end()) {
                courses += std::string{name} + "; ";
                aCourseReached = true;
            }
        }
        std::printf("the course rows reached: %s\n", courses.c_str());
        EXPECT_TRUE(aCourseReached);
    });
}

std::string commandName(const ::testing::TestParamInfo<std::uint8_t>& info) {
    char name[16];
    std::snprintf(name, sizeof name, "Command%02X", static_cast<unsigned>(info.param));
    return name;
}

INSTANTIATE_TEST_SUITE_P(TheSecondBattlesLandingsNoDrawReaches, CommandWrittenAtTheDispatchOracleTest,
                         ::testing::Values(std::uint8_t{0x78}, std::uint8_t{0x6A}), commandName);

// The random pick of a Muddled party member (RandCharAction :656-745) lets a row of $41 through its confused test,
// which reads it past the table's four bytes (:692-696), and queues it with attack 0 and no targets; the step that
// runs it jumps through the table of commands past its fifty-two (ExecCmd :3110-3113). The member's rows are
// written $41 on both sides: both sides take the jump in that step, every step before it is the port's, which picks
// the same row with the same draw and queues it, and the two battle programs agree from the jump to where they settle.
// A battle whose picks all come up Fight is looked past.
TEST_F(HandedToTheCartridgeOracleTest, TheRandomPickOfARowPastTheCommandTableRunsOnTheCartridge) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        // The first drawn battle in which a Muddled member's record holds a command, given the row past the command
        // table in place of each command it holds, and in which the member then picks the row and the battle jumps.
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
                if (!check.cartridge.jumpsPastATable.empty() || check.port.handedOver) {
                    stopped = std::move(check);
                    written = scenario;
                    picker = battle::BattlerSlot::character(position);
                }
                break;
            }
        }
        ASSERT_TRUE(stopped) << "no Muddled member of " << kDrawsLooked << " drawn battles picked the row";
        EXPECT_EQ(stopped->differences, "") << trace::describe(*written);
        expectHandedAt(*stopped, trace::PastATable::Command, kCommandPastTheTableThePickLetsThrough);
        // The port queued the picked row by the step both sides jumped in.
        const std::size_t reached = stopped->port.steps.size();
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


// --- every landing the two aims draw ----------------------------------------------------------------
//
// One case per landing: each of the nine esper bytes whose bonus lies past the bonus table, and each of the twenty
// commands past the command table the random pick lets through. A battle aimed at the landing's jump
// (trace::BattleAim::LevelUpThroughABonusPastTheTable, PickOfACommandPastTheTable) is given that landing's esper or
// command and checked whole. A landing's course turns on the cells its garbage reads, the battle's own and the ones
// other programs left, so the case proves the seam: the two sides take the same jump and agree from it to where they
// settle, and the cartridge's battle program settles on a named course — returned through its dispatch, ran the
// loop nested, stalled through a BRK, at the interrupt's trampolines or with its stack outside work RAM — and not
// still running. The cells the landing read first are printed by holder (trace::landingReadsByHolderLine()).

struct Landing {
    trace::PastATable where = trace::PastATable::Command;
    std::uint8_t index = 0;  // the esper byte, or the command
};

constexpr auto kBonus = trace::PastATable::LevelUpBonus;
constexpr auto kCommand = trace::PastATable::Command;
constexpr std::array<Landing, 29> kLandings{{
    {.where = kBonus, .index = 59},     {.where = kBonus, .index = 66},     {.where = kBonus, .index = 71},
    {.where = kBonus, .index = 77},     {.where = kBonus, .index = 78},     {.where = kBonus, .index = 86},
    {.where = kBonus, .index = 87},     {.where = kBonus, .index = 91},     {.where = kBonus, .index = 125},
    {.where = kCommand, .index = 0x36}, {.where = kCommand, .index = 0x3D}, {.where = kCommand, .index = 0x41},
    {.where = kCommand, .index = 0x48}, {.where = kCommand, .index = 0x49}, {.where = kCommand, .index = 0x4A},
    {.where = kCommand, .index = 0x4C}, {.where = kCommand, .index = 0x50}, {.where = kCommand, .index = 0x51},
    {.where = kCommand, .index = 0x52}, {.where = kCommand, .index = 0x59}, {.where = kCommand, .index = 0x5B},
    {.where = kCommand, .index = 0x64}, {.where = kCommand, .index = 0x68}, {.where = kCommand, .index = 0x69},
    {.where = kCommand, .index = 0x6C}, {.where = kCommand, .index = 0x72}, {.where = kCommand, .index = 0x73},
    {.where = kCommand, .index = 0x78}, {.where = kCommand, .index = 0x79},
}};

// The most aimed battles a case draws before it gives up on one that takes its landing's jump.
constexpr int kLandingTries = 8;

class HandedLandingOracleTest : public HandedToTheCartridgeOracleTest,
                                public ::testing::WithParamInterface<Landing> {
protected:
    // An aimed battle given `landing`'s esper or command in place of the one its aim drew, whose port battle takes
    // the landing's jump; none when kLandingTries aimed battles do not.
    static std::optional<trace::BattleScenario> aimedAt(const Landing& landing, const DamageOracle& oracle) {
        std::mt19937 rng{trace::kSweepSeed};
        const trace::BattleAim aim = landing.where == kBonus ? trace::BattleAim::LevelUpThroughABonusPastTheTable
                                                             : trace::BattleAim::PickOfACommandPastTheTable;
        for (int tried = 0; tried < kLandingTries; ++tried) {
            trace::AimedBattle drawn =
                trace::drawAimedBattleScenario(rng, content().text, content().monsterSprites,
                                               *content().noDanceBackground, oracle.cartridge(), aim);
            if (!drawn.reached) {
                continue;
            }
            const trace::PortBattle before = portRun(drawn.scenario);
            const battle::BattleState& seating = before.steps.front();
            bool given = false;
            for (game::CharacterRecord& record : drawn.scenario.start.cells.party.characters) {
                if (landing.where == kBonus) {
                    const std::vector<std::uint8_t> espers = trace::espersWithABonusPastTheTable(seating);
                    if (record.esper.isEquipped() &&
                        std::find(espers.begin(), espers.end(), record.esper.byte()) != espers.end()) {
                        record.esper = EquippedEsper::fromByte(landing.index);
                        given = true;
                    }
                } else {
                    const std::vector<BattleCommandId> commands = trace::commandsPastTheTableThePickLetsThrough(seating);
                    if (std::find(commands.begin(), commands.end(), record.commands.front()) != commands.end()) {
                        record.commands = trace::rowsOf(static_cast<BattleCommandId>(landing.index));
                        given = true;
                    }
                }
            }
            if (!given) {
                continue;
            }
            const trace::PortBattle port = portRun(drawn.scenario);
            if (port.handedOver && port.handedOver->where == landing.where) {
                return drawn.scenario;
            }
        }
        return std::nullopt;
    }
};

// The index the jump takes for `landing`: the esper's bonus byte, or the command.
std::uint8_t indexTaken(const Landing& landing, const assets::IngestedContent& content) {
    return landing.where == kBonus ? static_cast<std::uint8_t>((*content.esperProperties)[landing.index].bonus)
                                   : landing.index;
}

TEST_P(HandedLandingOracleTest, RunsOnTheCartridgeInStepThroughTheJump) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const Landing landing = GetParam();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario = aimedAt(landing, oracle);
        ASSERT_TRUE(scenario) << "no aimed battle of " << kLandingTries << " takes the jump";
        const trace::BattleCheck check = oracle.checkBattle(*scenario);
        EXPECT_EQ(check.differences, "") << trace::describe(*scenario);
        expectHandedAt(check, landing.where, indexTaken(landing, content()));
        const std::vector<std::string_view> reached = trace::battleReached(*scenario, check);
        const std::span<const std::string_view> jumps = trace::battleJumpRows();
        EXPECT_NE(std::find(reached.begin(), reached.end(), jumps[static_cast<std::size_t>(landing.where)]),
                  reached.end());
        std::string courses;
        for (int row = 0; row <= static_cast<int>(trace::HandedCourseRow::StalledWithItsStackOutsideWorkRam); ++row) {
            const std::string_view name = trace::handedCourseRow(static_cast<trace::HandedCourseRow>(row));
            if (std::find(reached.begin(), reached.end(), name) != reached.end()) {
                courses += std::string{name} + "; ";
            }
        }
        EXPECT_NE(courses, "") << "no course row reached";
        EXPECT_NE(check.cartridge.course, cartridge::HandedCourse::Running);
        std::printf("the course rows reached: %s\n", courses.c_str());
    });
}

std::string landingName(const ::testing::TestParamInfo<Landing>& info) {
    char name[32];
    std::snprintf(name, sizeof name, "%s%u", info.param.where == kBonus ? "Esper" : "Command",
                  static_cast<unsigned>(info.param.index));
    return name;
}

INSTANTIATE_TEST_SUITE_P(EveryLanding, HandedLandingOracleTest, ::testing::ValuesIn(kLandings), landingName);

// The landings above are every one the two aims draw from: the esper bytes whose bonus lies past the bonus table and
// the commands past the command table the random pick lets through, on the cartridge's own tables. The aims at a course
// draw from sets of those landings alone: the espers returning through the dispatch and stalling through a BRK are
// espers of the bonus landings, and the command running the loop nested one of the command landings.
TEST_F(HandedToTheCartridgeOracleTest, TheLandingCasesAreEveryLandingTheAimsDraw) {
    OSTINATO_SKIP_WHEN_BRIEF();
    battle::BattleState state;
    trace::takeTheCartridgesTables(state, assets::HiRomImage{image()});
    std::vector<std::uint8_t> espers;
    std::vector<std::uint8_t> commands;
    for (const Landing& landing : kLandings) {
        (landing.where == kBonus ? espers : commands).push_back(landing.index);
    }
    EXPECT_EQ(espers, trace::espersWithABonusPastTheTable(state));
    std::vector<std::uint8_t> picked;
    for (const BattleCommandId command : trace::commandsPastTheTableThePickLetsThrough(state)) {
        picked.push_back(static_cast<std::uint8_t>(command));
    }
    EXPECT_EQ(commands, picked);
    const auto drawnFrom = [](std::span<const std::uint8_t> set, const std::vector<std::uint8_t>& landings) {
        return std::all_of(set.begin(), set.end(), [&](std::uint8_t index) {
            return std::find(landings.begin(), landings.end(), index) != landings.end();
        });
    };
    EXPECT_TRUE(drawnFrom(trace::kEspersReturningThroughTheDispatch, espers));
    EXPECT_TRUE(drawnFrom(trace::kEspersStallingThroughABreak, espers));
    EXPECT_TRUE(drawnFrom(trace::kCommandsRunningTheLoopNested, commands));
}

// --- the course rows only the measured starts reach ---------------------------------------------------------
//
// Each drawn for by its aim (trace::aimFor()) over the start the landings were measured on
// (trace::measuredStartFor()): the battle takes its jump on both sides, the two battle programs agree from it to where
// they settle, and the row is among those the battle reached.

class MeasuredCourseOracleTest : public HandedToTheCartridgeOracleTest,
                                 public ::testing::WithParamInterface<trace::HandedCourseRow> {};

TEST_P(MeasuredCourseOracleTest, TheAimOverAMeasuredStartReachesTheRow) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::string_view row = trace::handedCourseRow(GetParam());
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleAim> aim = trace::aimFor(row);
        ASSERT_TRUE(aim) << "no aim for " << row;
        std::mt19937 rng{trace::kSweepSeed};
        const trace::AimedBattle drawn =
            trace::drawAimedBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                           oracle.cartridge(), *aim, trace::measuredStartFor(*aim, oracle.cartridge()));
        ASSERT_TRUE(drawn.reached) << "no battle of " << trace::kAimTries << " aimed at " << row << " took its jump";
        const trace::BattleCheck check = oracle.checkBattle(drawn.scenario);
        std::printf("%s\n", trace::landingReadsByHolderLine(check.landingReadsByHolder).c_str());
        EXPECT_EQ(check.differences, "") << trace::describe(drawn.scenario);
        const std::vector<std::string_view> reached = trace::battleReached(drawn.scenario, check);
        std::string courses;
        for (int course = 0; course <= static_cast<int>(trace::HandedCourseRow::StalledWithItsStackOutsideWorkRam);
             ++course) {
            const std::string_view name = trace::handedCourseRow(static_cast<trace::HandedCourseRow>(course));
            if (std::find(reached.begin(), reached.end(), name) != reached.end()) {
                courses += std::string{name} + "; ";
            }
        }
        std::printf("the course rows reached: %s\n", courses.c_str());
        EXPECT_NE(std::find(reached.begin(), reached.end(), row), reached.end()) << trace::describe(drawn.scenario);
    });
}

std::string courseName(const ::testing::TestParamInfo<trace::HandedCourseRow>&) { return "TheTrampolines"; }

INSTANTIATE_TEST_SUITE_P(TheMeasuredStartsRows, MeasuredCourseOracleTest,
                         ::testing::Values(trace::HandedCourseRow::StalledAtTheTrampolines), courseName);

}  // namespace
}  // namespace ostinato::test
