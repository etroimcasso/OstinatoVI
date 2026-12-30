// A party member's random pick over the bytes past its two tables (RandCharAction, battle_main.asm:656-745), on whole
// battles checked against the cartridge (tools/damage-trace/README.md § The battle whole). A drawn battle's Muddled or
// Berserk member is given rows past the menu's commands; the battle agrees with the cartridge at every step, and what
// the listing says each row does is read from both: the three of the battle's own commands the tests let through run
// their bodies with attack 0 and no targets, and a row the tests drop or skip is never picked.
//
// Every test asks the cartridge on the engine's machine and skips in a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h).

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/attack.h"
#include "battle/battle_requests.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/battle/looks.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/status_id.h"
#include "oracle/damage_oracle.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/whole_battle.h"
#include "scenarios/damage/damage.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using trace::DamageOracle;
using trace::everyRow;
using trace::rowsOf;
namespace cells = cartridge::cells;

// The sweep's drawn battles each case looks through for one that suits it.
constexpr int kDrawsLooked = 400;
// Bytes past the menu's commands: one the confused test drops (bit 2 of BerserkCmdTbl's first byte, $41), and two
// with bit 7, which the pick skips before either test: $85, whose bit in the bytes past the tables is clear, and
// $84, whose bit is set ($1D bit 4, RandCmdIDTbl's ninth byte), so only the skip keeps it out.
constexpr auto kDroppedByTheConfusedTest = static_cast<BattleCommandId>(0x22);
constexpr auto kRemovedRow = static_cast<BattleCommandId>(0x85);
constexpr auto kRemovedRowThePastBytesWouldLetThrough = static_cast<BattleCommandId>(0x84);
// Cmd_20 sets bit 7 of $3A47 when the targets word's bit 15 is clear: the monsters are not restored (:13210-13214).
constexpr std::uint32_t kSceneChange = cartridge::cells::kWorkRam + 0x3A47;
constexpr std::uint8_t kNotRestoredBit = 0x80;

std::size_t cellIndex(std::uint32_t at) { return at - cartridge::cells::kWorkRam; }

std::uint16_t wordAt(const trace::BattleCells& cells, std::uint32_t at) {
    return static_cast<std::uint16_t>(cells[cellIndex(at)] | cells[cellIndex(at) + 1] << 8);
}

// How many command actions of `command` the member holds at a step.
std::size_t holding(const battle::BattleState& state, battle::BattlerSlot member, BattleCommandId command) {
    const std::deque<battle::Action>& actions = state.at(member).actions;
    return static_cast<std::size_t>(std::count_if(actions.begin(), actions.end(), [command](const battle::Action& action) {
        const auto* held = std::get_if<battle::CommandAction>(&action);
        return held != nullptr && held->command == command;
    }));
}

// The first step at which the member holds one command action of `command` fewer than at the step before: the step
// its first one ran in.
std::optional<std::size_t> stepAfterItRan(const trace::PortBattle& port, battle::BattlerSlot member,
                                          BattleCommandId command) {
    for (std::size_t step = 1; step < port.steps.size(); ++step) {
        if (holding(port.steps[step], member, command) < holding(port.steps[step - 1], member, command)) {
            return step;
        }
    }
    return std::nullopt;
}

// Every command the member's pick queued over the battle.
std::set<BattleCommandId> picked(const trace::PortBattle& port, battle::BattlerSlot member) {
    std::set<BattleCommandId> commands;
    for (const battle::BattleState& state : port.steps) {
        for (const battle::Action& action : state.at(member).actions) {
            if (const auto* command = std::get_if<battle::CommandAction>(&action)) {
                commands.insert(command->command);
            }
        }
    }
    return commands;
}

// A drawn battle whose member, seated through a record and given `status` at the first step, holds `rows`.
struct PickBattle {
    trace::BattleScenario scenario;
    battle::BattlerSlot member = battle::BattlerSlot::character(0);
    trace::PortBattle port;
};

class RandomPickOracleTest : public ::testing::Test {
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

    static trace::PortBattle portRun(const trace::BattleScenario& scenario) {
        return trace::portBattle(scenario, content().text, content().monsterSprites, content().characterSheets);
    }

    // The first of the sweep's drawn battles with a member seated through a record and given `status`, whose rows
    // become `rows`, and whose port battle `suits`.
    static std::optional<PickBattle> drawnPick(const DamageOracle& oracle, StatusId status,
                                               const std::array<BattleCommandId, 4>& rows,
                                               const std::function<bool(const PickBattle&)>& suits) {
        std::mt19937 rng{trace::kSweepSeed};
        for (int draw = 0; draw < kDrawsLooked; ++draw) {
            trace::BattleScenario scenario = trace::drawBattleScenario(
                rng, content().text, content().monsterSprites, *content().noDanceBackground, oracle.cartridge());
            const trace::PortBattle drawnPort = portRun(scenario);
            if (drawnPort.steps.empty()) {
                continue;
            }
            for (int position = 0; position < battle::kPartySlots; ++position) {
                const battle::BattlerSlot member = battle::BattlerSlot::character(position);
                const std::optional<std::size_t> record = drawnPort.steps.front().at(member).record;
                if (!record || !scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)].has(status)) {
                    continue;
                }
                PickBattle tried{.scenario = scenario, .member = member};
                tried.scenario.start.cells.party.characters[*record].commands = rows;
                tried.port = portRun(tried.scenario);
                if (suits(tried)) {
                    return tried;
                }
                break;
            }
        }
        return std::nullopt;
    }

    // A drawn battle for rows the pick should never queue: with every row empty its member picks Fight alone,
    // kPicksAtLeast times at least, and with `rows` written in the member holds them at the first step (a battle in
    // Magitek armor or one of magic alone empties the rows as it starts, InitCmdList :13708-13753).
    static std::optional<PickBattle> dropBattle(const DamageOracle& oracle, StatusId status,
                                                const std::array<BattleCommandId, 4>& rows);

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
};

std::vector<std::uint8_t>* RandomPickOracleTest::image_ = nullptr;
assets::IngestedContent* RandomPickOracleTest::content_ = nullptr;

// Whether the sweep's reach table counts `row` for a battle checked whole.
bool reaches(const trace::BattleScenario& scenario, const trace::BattleCheck& check, std::string_view row) {
    const std::vector<std::string_view> reached = trace::battleReached(scenario, check);
    return std::find(reached.begin(), reached.end(), row) != reached.end();
}

// A pick of a row that ran, on a battle checked whole.
struct RanPick {
    PickBattle battle;
    trace::BattleCheck check;
    std::size_t after = 0;  // the step after it ran
};

std::optional<RanPick> ranPick(DamageOracle& oracle, std::optional<PickBattle> drawn, BattleCommandId command) {
    if (!drawn) {
        return std::nullopt;
    }
    RanPick ran{.battle = *drawn, .check = oracle.checkBattle(drawn->scenario)};
    ran.after = *stepAfterItRan(drawn->port, drawn->member, command);
    return ran;
}

// A Muddled member whose rows hold the formation change and NONE picks it: the battle agrees whole, and the step it
// runs in leaves formation 0 with nothing restored (Cmd_20 :13206-13244, from attack 0 and targets 0).
TEST_F(RandomPickOracleTest, AMuddledMembersPickOfTheFormationChangeChangesToFormation0) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const auto ran = ranPick(oracle,
                                 drawnPick(oracle, StatusId::CONFUSE, rowsOf(battle::kFormationChangeCommand),
                                           [](const PickBattle& b) {
                                               return stepAfterItRan(b.port, b.member, battle::kFormationChangeCommand)
                                                   .has_value();
                                           }),
                                 battle::kFormationChangeCommand);
        ASSERT_TRUE(ran) << "no drawn battle's Muddled member picked the formation change";
        EXPECT_EQ(ran->check.differences, "") << trace::describe(ran->battle.scenario);
        ASSERT_LT(ran->after, ran->check.cartridge.steps.size());
        const trace::BattleCells& cells = ran->check.cartridge.steps[ran->after].cells;
        EXPECT_EQ(wordAt(cells, cartridge::cells::kFormation), 0);
        EXPECT_NE(cells[cellIndex(kSceneChange)] & kNotRestoredBit, 0);
        EXPECT_EQ(ran->battle.port.steps[ran->after].formation, FormationId{});
        EXPECT_TRUE(reaches(ran->battle.scenario, ran->check, "the random pick letting the formation change through"));
    });
}

// A Muddled member's pick of the spell with no caster casts spell 0 on the first party slot, as that slot's own
// (Cmd_26 :13030-13034: the spell from the targets word, the battler from the attack byte).
TEST_F(RandomPickOracleTest, AMuddledMembersPickOfTheSpellWithNoCasterCastsSpell0OnTheFirstPartySlot) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const auto ran = ranPick(oracle,
                                 drawnPick(oracle, StatusId::CONFUSE, rowsOf(battle::kSpellWithoutCasterCommand),
                                           [](const PickBattle& b) {
                                               return stepAfterItRan(b.port, b.member, battle::kSpellWithoutCasterCommand)
                                                   .has_value();
                                           }),
                                 battle::kSpellWithoutCasterCommand);
        ASSERT_TRUE(ran) << "no drawn battle's Muddled member picked the spell with no caster";
        EXPECT_EQ(ran->check.differences, "") << trace::describe(ran->battle.scenario);
        const battle::BattlerSlot first = battle::BattlerSlot::character(0);
        const bool cast = std::any_of(
            ran->battle.port.requests.begin(), ran->battle.port.requests.end(), [&](const battle::BattleRequest& request) {
                const auto* script = std::get_if<battle::RunBattleScript>(&request);
                return script != nullptr &&
                       std::any_of(script->commands.begin(), script->commands.end(),
                                   [&](const battle::BattleScriptCommand& command) {
                                       const auto* animation = std::get_if<battle::AttackAnimation>(&command);
                                       const auto* what =
                                           animation != nullptr ? std::get_if<BattleCommandId>(&animation->what) : nullptr;
                                       return what != nullptr && *what == BattleCommandId::MAGIC &&
                                              animation->attack == AttackId{} && animation->params.attacker == first &&
                                              animation->params.targets.has(first);
                                   });
            });
        EXPECT_TRUE(cast);
        EXPECT_TRUE(reaches(ran->battle.scenario, ran->check, "the random pick letting the spell with no caster through"));
    });
}

// The AI's effect 0 resets the picker's own timer (MiscAIEffect_00 :5142-5146, $3DC0,y for the picker): the battle
// agrees whole, and the picker's timer is lower after the step it ran in than before.
void expectTheTimerReset(DamageOracle& oracle, std::optional<PickBattle> drawn) {
    const auto ran = ranPick(oracle, std::move(drawn), battle::kAiEffectCommand);
    ASSERT_TRUE(ran) << "no drawn battle's member picked the AI's effect with its timer running";
    EXPECT_EQ(ran->check.differences, "") << trace::describe(ran->battle.scenario);
    ASSERT_LT(ran->after, ran->check.cartridge.steps.size());
    const std::uint32_t timer = cartridge::cells::kOwnTimer + 2u * static_cast<std::uint32_t>(ran->battle.member.index());
    EXPECT_LT(wordAt(ran->check.cartridge.steps[ran->after].cells, timer),
              wordAt(ran->check.cartridge.steps[ran->after - 1].cells, timer));
    EXPECT_LT(ran->battle.port.steps[ran->after].at(ran->battle.member).turnTimer,
              ran->battle.port.steps[ran->after - 1].at(ran->battle.member).turnTimer);
    EXPECT_TRUE(reaches(ran->battle.scenario, ran->check, "the random pick letting the AI's effect through"));
}

bool resetsARunningTimer(const PickBattle& b) {
    const std::optional<std::size_t> after = stepAfterItRan(b.port, b.member, battle::kAiEffectCommand);
    return after && b.port.steps[*after - 1].at(b.member).turnTimer > 0;
}

TEST_F(RandomPickOracleTest, AMuddledMembersPickOfTheAiEffectResetsItsOwnTimer) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        expectTheTimerReset(oracle,
                            drawnPick(oracle, StatusId::CONFUSE, rowsOf(battle::kAiEffectCommand), resetsARunningTimer));
    });
}

// Under the berserk rules the AI's effect passes both tests (:699-703).
TEST_F(RandomPickOracleTest, ABerserkMembersPickOfTheAiEffectResetsItsOwnTimer) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        expectTheTimerReset(oracle,
                            drawnPick(oracle, StatusId::BERSERK, rowsOf(battle::kAiEffectCommand), resetsARunningTimer));
    });
}

// A Muddled member whose rows hold Row picks it (ConfusedCmdTbl :754-755). The command toggles the battle program's row
// (Cmd_14 :4064-4070), and the command's animation toggles the graphics program's copy of it, the party block's byte
// 23, as it plays (CmdAnim_14 btlgfx_main.asm:27195-27197): the battle agrees whole with the byte compared at every
// step, and at the step after the Row ran it is toggled on the cartridge and holds the port's row — three ways.
TEST_F(RandomPickOracleTest, AMuddledMembersRowTogglesTheRowTheGraphicsProgramKeeps) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const auto ran = ranPick(oracle,
                                 drawnPick(oracle, StatusId::CONFUSE, rowsOf(BattleCommandId::ROW),
                                           [](const PickBattle& b) {
                                               return stepAfterItRan(b.port, b.member, BattleCommandId::ROW).has_value();
                                           }),
                                 BattleCommandId::ROW);
        ASSERT_TRUE(ran) << "no drawn battle's Muddled member picked Row";
        EXPECT_EQ(ran->check.differences, "") << trace::describe(ran->battle.scenario);
        ASSERT_LT(ran->after, ran->check.cartridge.steps.size());
        const battle::BattlerSlot member = ran->battle.member;
        const std::size_t row = cellIndex(cartridge::cells::kPartyBlock +
                                          static_cast<std::uint32_t>(member.position()) * cartridge::cells::kPartyBlockBytes +
                                          cartridge::cells::kPartyBlockRow);
        const std::uint8_t before = ran->check.cartridge.steps[ran->after - 1].cells[row];
        const std::uint8_t after = ran->check.cartridge.steps[ran->after].cells[row];
        EXPECT_EQ(after, before ^ cartridge::cells::kPartyBlockBackRow);
        EXPECT_EQ(after, ran->battle.port.steps[ran->after].at(member).backRow ? cartridge::cells::kPartyBlockBackRow : 0);
        EXPECT_NE(ran->battle.port.steps[ran->after].at(member).backRow,
                  ran->battle.port.steps[ran->after - 1].at(member).backRow);
    });
}

// How many times the member's pick queued an action: the steps at which its list of actions holds some after holding
// none at the step before.
int picks(const trace::PortBattle& port, battle::BattlerSlot member) {
    int queued = 0;
    for (std::size_t step = 1; step < port.steps.size(); ++step) {
        queued += port.steps[step - 1].at(member).actions.empty() && !port.steps[step].at(member).actions.empty() ? 1 : 0;
    }
    return queued;
}

// The picks a battle whose rows are never queued must hold, so that a row let through, four candidates in five at
// every pick, would have come up.
constexpr int kPicksAtLeast = 6;

// The member picks often, and picks its own command every time: with every row empty, Fight alone. A member in
// Magitek armor, dancing or raging makes its own attack instead (QueueAction :537-545) and never reads its rows.
bool pickedOften(const PickBattle& b) {
    return picks(b.port, b.member) >= kPicksAtLeast && picked(b.port, b.member) == std::set{BattleCommandId::FIGHT};
}

constexpr std::array<BattleCommandId, 4> kEmptyRows{BattleCommandId::NONE, BattleCommandId::NONE, BattleCommandId::NONE,
                                                    BattleCommandId::NONE};

// `scenario` with the member's record holding `rows`.
trace::BattleScenario withRows(const PickBattle& chosen, const std::array<BattleCommandId, 4>& rows) {
    trace::BattleScenario written = chosen.scenario;
    written.start.cells.party.characters[*chosen.port.steps.front().at(chosen.member).record].commands = rows;
    return written;
}

std::optional<PickBattle> RandomPickOracleTest::dropBattle(const DamageOracle& oracle, StatusId status,
                                                           const std::array<BattleCommandId, 4>& rows) {
    return drawnPick(oracle, status, kEmptyRows, [&rows](const PickBattle& b) {
        if (!pickedOften(b)) {
            return false;
        }
        const trace::PortBattle written = portRun(withRows(b, rows));
        const battle::Battler& member = written.steps.front().at(b.member);
        for (std::size_t row = 0; row < rows.size(); ++row) {
            if (member.commands[row].command != rows[row]) {
                return false;
            }
        }
        return true;
    });
}

// Rows the pick never queues, written into a battle dropBattle() chose: the battle agrees whole, no row of `rows`
// is ever picked, and the sweep's reach table counts `row`.
void expectNeverPicked(DamageOracle& oracle, const std::optional<PickBattle>& chosen,
                       const std::array<BattleCommandId, 4>& rows, std::string_view row,
                       const std::function<trace::PortBattle(const trace::BattleScenario&)>& portOf) {
    ASSERT_TRUE(chosen) << "no drawn battle's member picked " << kPicksAtLeast << " times holding the rows";
    const trace::BattleScenario written = withRows(*chosen, rows);
    const trace::PortBattle port = portOf(written);
    const trace::BattleCheck check = oracle.checkBattle(written);
    EXPECT_EQ(check.differences, "") << trace::describe(written);
    const std::set<BattleCommandId> queued = picked(port, chosen->member);
    for (const BattleCommandId held : rows) {
        EXPECT_EQ(queued.count(held), 0u) << static_cast<int>(held);
    }
    EXPECT_TRUE(reaches(written, check, row));
}

constexpr std::string_view kDroppedRow = "the random pick dropping a row past the menu's commands";
constexpr std::string_view kSkippedRow = "the random pick skipping a removed row";

// Under the berserk rules the formation change is dropped by the berserk test: bit 0 of RandCmdIDTbl's first byte,
// $02 (:699-703).
TEST_F(RandomPickOracleTest, ABerserkMemberNeverPicksTheFormationChange) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        constexpr auto rows = everyRow(battle::kFormationChangeCommand, battle::kFormationChangeCommand);
        expectNeverPicked(oracle, dropBattle(oracle, StatusId::BERSERK, rows), rows, kDroppedRow, portRun);
    });
}

// $22 is dropped by the confused test (:693-696).
TEST_F(RandomPickOracleTest, AMuddledMemberNeverPicksARowTheConfusedTestDrops) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        constexpr auto rows = everyRow(kDroppedByTheConfusedTest, kDroppedByTheConfusedTest);
        expectNeverPicked(oracle, dropBattle(oracle, StatusId::CONFUSE, rows), rows, kDroppedRow, portRun);
    });
}

// A row with bit 7 is skipped before either table is read (:690-692): $85 as the first row and $84 in the others.
TEST_F(RandomPickOracleTest, AMuddledMemberNeverPicksARemovedRow) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        constexpr auto rows = everyRow(kRemovedRowThePastBytesWouldLetThrough, kRemovedRow);
        expectNeverPicked(oracle, dropBattle(oracle, StatusId::CONFUSE, rows), rows, kSkippedRow, portRun);
    });
}

}  // namespace
}  // namespace ostinato::test
