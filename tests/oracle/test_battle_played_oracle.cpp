// Whole battles with a player on the oracle (tools/damage-trace/README.md § The battle whole): records the port's run
// draws, landed at drawn frames and handed to both sides, each way a record reaches the battle program checked whole
// against the cartridge — taken in at the loop's wait with the byte the intake leaves below the records, on a script's
// own frame, at the battle's end, the ring's fifth place, X-Magic, a Mimic of X-Magic and of a dance of none, a Jump
// while another action holds the top action slot, the Item menu's trade and its use, and a record while a menu stops
// battle time — each three ways where it has a cell to read: the rule, the cartridge's cells and the port's state, the
// whole battle agreeing on both sides, and red with the record, the trade or the stop handed to the port's side alone;
// and 100 drawn played battles the port's to their ends, every row of the played reach table reached.
//
// Every test asks the cartridge on the engine's machine, and skips in a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h).

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/action_queue.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/past_the_records.h"
#include "battle/player_intake.h"
#include "oracle/damage_oracle.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/item_id.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/played.h"
#include "scenarios/battle/whole_battle.h"
#include "scenarios/damage/damage.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using trace::BattleAim;
using trace::DamageOracle;

// The played battles PlayedBattlesAreThePorts draws.
constexpr int kPlayedBattles = 100;
// Each hand case's aimed battle is drawn from the sweep's seed plus its own number.
constexpr std::uint32_t kCaseSeed = trace::kSweepSeed;

class BattlePlayedOracleTest : public ::testing::Test {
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

    // The battle aimed at `aim` drawn from the case's seed, and checked whole on both sides.
    struct Played {
        trace::AimedBattle drawn;
        trace::BattleCheck check;
    };
    static Played checkedAim(DamageOracle& oracle, BattleAim aim, std::uint32_t caseNumber) {
        std::mt19937 rng{kCaseSeed + caseNumber};
        Played played{.drawn = trace::drawAimedPlayedBattle(rng, content().text, content().monsterSprites,
                                                            *content().noDanceBackground, oracle.cartridge(), aim),
                      .check = {}};
        played.check = oracle.checkBattle(played.drawn.scenario);
        return played;
    }

    // The first landing of `port` that `wanted` takes.
    template <typename Wanted>
    static const trace::PlayedLanding* firstLanding(const trace::PortBattle& port, Wanted wanted) {
        const auto found = std::find_if(port.landings.begin(), port.landings.end(), wanted);
        return found == port.landings.end() ? nullptr : &*found;
    }

    // The port's answers with the records landed on `frame` taken out: the cartridge's side handed none of them.
    static auto withoutTheRecordsOn(std::uint64_t frame) {
        return [frame](trace::PlayedAnswers answers) {
            answers.records.erase(frame);
            return answers;
        };
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
};

std::vector<std::uint8_t>* BattlePlayedOracleTest::image_ = nullptr;
assets::IngestedContent* BattlePlayedOracleTest::content_ = nullptr;

// The step recorded at a loop wait a record landed on.
std::size_t stepOf(const trace::PlayedLanding& landing) { return landing.stepsBefore - 1; }

// The first loop step recorded after `frame`.
std::optional<std::size_t> firstStepAfter(const trace::PortBattle& port, std::uint64_t frame) {
    for (std::size_t step = 0; step < port.stepFrames.size(); ++step) {
        if (port.stepFrames[step] > frame) {
            return step;
        }
    }
    return std::nullopt;
}

// A record taken in at the loop's wait leaves the intake's byte below the records, at the step the wait is: the
// command's own, or 0 for a command priced with a spell cost (actorTheIntakeLeaves(), GetBitPtr :13476, GetMPCost
// :12991). Three ways: the rule, the cartridge's step and the port's.
TEST_F(BattlePlayedOracleTest, ARecordAtTheLoopsWaitLeavesTheIntakesByteBelowTheRecords) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedAtTheLoopsWait, 1);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PortBattle& port = played.check.port;
        const trace::PlayedLanding* landing = firstLanding(port, [&](const trace::PlayedLanding& l) {
            return l.kind == trace::LandingFrame::TheLoopsWait &&
                   port.steps[stepOf(l)].actorLeftBelowTheRecords ==
                       battle::actorTheIntakeLeaves(l.record.command, l.mimicking);
        });
        ASSERT_NE(landing, nullptr);
        const std::size_t step = stepOf(*landing);
        const std::uint8_t rule = battle::actorTheIntakeLeaves(landing->record.command, landing->mimicking);
        ASSERT_LT(step, played.check.cartridge.steps.size());
        EXPECT_EQ(played.check.cartridge.steps[step].actorLeftBelowTheRecords, rule);
        EXPECT_EQ(port.steps[step].actorLeftBelowTheRecords, rule);
        EXPECT_NE(oracle.checkBattle(played.drawn.scenario, withoutTheRecordsOn(landing->frame)).differences, "")
            << "the record handed to the port's side alone";
    });
}

// A record landing on one of a script's own frames is taken in by that frame's clock (UpdateBattleTime :2671, called
// from WaitFrame btlgfx_main.asm:436): its member's menu is closed at the next step on both sides.
TEST_F(BattlePlayedOracleTest, ARecordOnAScriptsOwnFrameIsTakenInOnIt) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedOnAScriptsOwnFrame, 2);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PortBattle& port = played.check.port;
        const trace::PlayedLanding* landing = firstLanding(
            port, [](const trace::PlayedLanding& l) { return l.kind == trace::LandingFrame::AScriptsOwnFrame; });
        ASSERT_NE(landing, nullptr);
        const std::optional<std::size_t> next = firstStepAfter(port, landing->frame);
        ASSERT_TRUE(next.has_value());
        EXPECT_FALSE(port.steps[*next].at(landing->record.character).inBattleMenu);
        EXPECT_NE(oracle.checkBattle(played.drawn.scenario, withoutTheRecordsOn(landing->frame)).differences, "")
            << "the record handed to the port's side alone";
    });
}

// X-Magic's record carries two spells, each with its targets: the intake queues the first as Magic and the second as
// X-Magic (FixPlayerCmd :12663-12699), both on both sides.
TEST_F(BattlePlayedOracleTest, XMagicsRecordQueuesItsTwoSpells) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedXMagic, 3);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PortBattle& port = played.check.port;
        const trace::PlayedLanding* landing = firstLanding(port, [](const trace::PlayedLanding& l) {
            return l.record.command == BattleCommandId::X_MAGIC;
        });
        ASSERT_NE(landing, nullptr);
        EXPECT_NE(oracle.checkBattle(played.drawn.scenario, withoutTheRecordsOn(landing->frame)).differences, "")
            << "the record handed to the port's side alone";
    });
}

// A Mimic after X-Magic replays both spells: the memory holds the second (SaveForMimic :333-368), and the Mimic
// record taken in finds it.
TEST_F(BattlePlayedOracleTest, AMimicOfXMagicFindsBothSpellsRemembered) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedMimicOfXMagic, 4);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PlayedLanding* landing = firstLanding(played.check.port, [](const trace::PlayedLanding& l) {
            return l.record.command == BattleCommandId::MIMIC && l.mimic.secondSpell.has_value();
        });
        ASSERT_NE(landing, nullptr);
        EXPECT_NE(oracle.checkBattle(played.drawn.scenario, withoutTheRecordsOn(landing->frame)).differences, "")
            << "the record handed to the port's side alone";
    });
}

// A Jump answered while another action holds the top action slot: the stance aims at the holder's targets, which the
// comparison holds at every step (the top slot's targets, scriptShown()).
TEST_F(BattlePlayedOracleTest, AJumpAnsweredWhileTheTopSlotIsHeldTakesTheHoldersTargets) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedJumpWithTheTopSlotHeld, 5);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PlayedLanding* landing = firstLanding(played.check.port, [](const trace::PlayedLanding& l) {
            return l.record.command == BattleCommandId::JUMP && l.topSlotHeldByAnother;
        });
        ASSERT_NE(landing, nullptr);
        EXPECT_NE(oracle.checkBattle(played.drawn.scenario, withoutTheRecordsOn(landing->frame)).differences, "")
            << "the record handed to the port's side alone";
    });
}

// The Item menu's trade sets the member's equipment-change flag as its frame begins, and the loop's next head refreshes
// the member and clears it (UpdateCharProp :5597-5631): at the first step recorded after the trade the flag is clear
// again on both sides, and the trade laid on the port's side alone parts the two.
TEST_F(BattlePlayedOracleTest, AnItemMenuTradeIsRefreshedAtTheNextStepsHead) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedTradeListItemFirst, 6);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PortBattle& port = played.check.port;
        const auto traded = std::find_if(port.itemMenuWrites.begin(), port.itemMenuWrites.end(), [](const auto& write) {
            return write.second.form == trace::ItemMenuWrite::Form::HandTraded && trace::flagsTheMember(write.second);
        });
        ASSERT_NE(traded, port.itemMenuWrites.end());
        const std::uint64_t frame = traded->first;
        const std::size_t slot = port.played.trades.at(frame).slot;
        const std::optional<std::size_t> next = firstStepAfter(port, frame);
        ASSERT_TRUE(next.has_value());
        EXPECT_EQ(port.steps[*next].equipmentChangeFlags[slot], 0u);
        EXPECT_NE(oracle
                      .checkBattle(played.drawn.scenario,
                                   [frame](trace::PlayedAnswers answers) {
                                       answers.trades.erase(frame);
                                       return answers;
                                   })
                      .differences,
                  "")
            << "the trade laid on the port's side alone";
    });
}

// A record landing while the battle's end plays, on a wrap-up wait the menu never makes it on: the clock takes it in
// (UpdateBattleTime :2671, from WaitFrame), both sides alike, and the battle still closes.
TEST_F(BattlePlayedOracleTest, ARecordLandingDuringTheEndIsTakenInByTheClock) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedWhileTheEndPlays, 7);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PlayedLanding* landing =
            firstLanding(played.check.port, [](const trace::PlayedLanding& l) { return l.endUnderWay; });
        ASSERT_NE(landing, nullptr);
        EXPECT_EQ(landing->kind, trace::LandingFrame::AWrapUpWait);
        EXPECT_TRUE(played.check.port.result.has_value());
        EXPECT_NE(oracle.checkBattle(played.drawn.scenario, withoutTheRecordsOn(landing->frame)).differences, "")
            << "the record handed to the port's side alone";
    });
}

// The ring of the player's records holds four places, from the position $3A6A holds on: the fifth record of a battle
// takes the first place again (_c16d56 btlgfx_main.asm:16724-16730), on both sides.
TEST_F(BattlePlayedOracleTest, TheFifthRecordWrapsTheRing) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedFifthRecord, 8);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const std::vector<trace::PlayedLanding>& landings = played.check.port.landings;
        ASSERT_GT(landings.size(), 4u);
        EXPECT_NE(oracle.checkBattle(played.drawn.scenario, withoutTheRecordsOn(landings[4].frame)).differences, "")
            << "the fifth record handed to the port's side alone";
    });
}

// A Dance carrying no dance leaves the last dance none, and a Mimic of it by a member who has never danced dances none,
// reading the byte past the dances' backgrounds (Cmd_13 :3722-3723): the battle the port's to its end.
TEST_F(BattlePlayedOracleTest, AMimicOfADanceOfNoneDancesNone) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedMimicOfADanceOfNone, 9);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PlayedLanding* landing = firstLanding(played.check.port, [](const trace::PlayedLanding& l) {
            return l.record.command == BattleCommandId::MIMIC && l.mimic.last.command == BattleCommandId::DANCE &&
                   l.lastDanceNone && l.memberDancesNone;
        });
        ASSERT_NE(landing, nullptr);
        EXPECT_NE(oracle.checkBattle(played.drawn.scenario, withoutTheRecordsOn(landing->frame)).differences, "")
            << "the Mimic handed to the port's side alone";
    });
}

// A record landing inside a command's stop under wait mode is taken in on its frame, and the gauges stand through the
// frames the menu takes to close after it (UpdateBattleTime :2671-2674, UpdateMenuWindow_22 btlgfx_main.asm:9437): two
// steps inside the stop hold the same gauges, and the stop handed to the port's side alone parts the two.
TEST_F(BattlePlayedOracleTest, ARecordInsideAStopIsTakenInAndTheGaugesStand) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedInsideAStopThatOutlastsIt, 10);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PortBattle& port = played.check.port;
        const std::set<std::uint64_t>& stops = port.played.timeStops;
        bool stood = false;
        for (std::size_t step = 0; step + 1 < port.steps.size() && !stood; ++step) {
            bool inside = true;
            for (std::uint64_t frame = port.stepFrames[step]; frame <= port.stepFrames[step + 1] && inside; ++frame) {
                inside = stops.contains(frame);
            }
            if (!inside) {
                continue;
            }
            stood = true;
            for (std::size_t battler = 0; battler < port.steps[step].battlers.size(); ++battler) {
                EXPECT_EQ(port.steps[step].battlers[battler].gauge.counter,
                          port.steps[step + 1].battlers[battler].gauge.counter)
                    << "battler " << battler << " at step " << step;
            }
        }
        EXPECT_TRUE(stood) << "no two steps inside one stop";
        EXPECT_NE(oracle
                      .checkBattle(played.drawn.scenario,
                                   [](trace::PlayedAnswers answers) {
                                       answers.timeStops.clear();
                                       return answers;
                                   })
                      .differences,
                  "")
            << "the stops laid on the port's side alone";
    });
}

// An Item record's use writes the list as the menu writes the record, before the frame's clock (G:17361-17381): a
// place holding one becomes the emptied record, and the next step's list holds no place of the item on both sides.
TEST_F(BattlePlayedOracleTest, AnItemRecordsUseEmptiesItsPlace) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const Played played = checkedAim(oracle, BattleAim::PlayedUseEmptyingItsPlace, 11);
        ASSERT_TRUE(played.drawn.reached);
        EXPECT_EQ(played.check.differences, "") << trace::describe(played.drawn.scenario);
        const trace::PortBattle& port = played.check.port;
        const trace::PlayedLanding* landing = firstLanding(port, [](const trace::PlayedLanding& l) {
            return l.record.command == BattleCommandId::ITEM && l.quantityBefore && !l.quantityAfter;
        });
        ASSERT_NE(landing, nullptr);
        const auto item = static_cast<ItemId>(landing->record.attack);
        const std::optional<std::size_t> next = firstStepAfter(port, landing->frame);
        ASSERT_TRUE(next.has_value());
        const auto& list = port.steps[*next].inventory.items;
        EXPECT_TRUE(std::none_of(list.begin(), list.end(), [&](const battle::BattleItem& place) {
            return place.item == item;
        }));
        const std::uint64_t frame = landing->frame;
        EXPECT_NE(oracle
                      .checkBattle(played.drawn.scenario,
                                   [frame](trace::PlayedAnswers answers) {
                                       answers.trades.erase(frame);
                                       return answers;
                                   })
                      .differences,
                  "")
            << "the use written on the port's side alone";
    });
}

TEST_F(BattlePlayedOracleTest, PlayedBattlesAreThePorts) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::map<std::string_view, int> reached;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        for (int draw = 0; draw < kPlayedBattles; ++draw) {
            const trace::AimedBattle drawn = trace::drawPlayedBattle(rng, content().text, content().monsterSprites,
                                                                     *content().noDanceBackground, oracle.cartridge());
            const trace::BattleCheck check = oracle.checkBattle(drawn.scenario);
            EXPECT_EQ(check.differences, "") << "draw " << draw << ": " << trace::describe(drawn.scenario);
            if (check.differences.empty()) {
                for (const std::string_view row : trace::playedBattleReached(drawn.scenario, check)) {
                    ++reached[row];
                }
            }
        }
        for (const std::string_view row : trace::playedBattleReachRows()) {
            if (reached[row] > 0) {
                continue;
            }
            const std::optional<BattleAim> aim = trace::playedAimFor(row);
            ASSERT_TRUE(aim.has_value()) << row;
            const trace::AimedBattle drawn = trace::drawAimedPlayedBattle(
                rng, content().text, content().monsterSprites, *content().noDanceBackground, oracle.cartridge(), *aim);
            if (!drawn.reached) {
                ADD_FAILURE() << "no battle of " << trace::kAimTries << " aimed at " << row << " reached it";
                continue;
            }
            const trace::BattleCheck check = oracle.checkBattle(drawn.scenario);
            EXPECT_EQ(check.differences, "") << "aimed at " << row << ": " << trace::describe(drawn.scenario);
            if (check.differences.empty()) {
                for (const std::string_view taken : trace::playedBattleReached(drawn.scenario, check)) {
                    ++reached[taken];
                }
            }
        }
    });
    for (const std::string_view row : trace::playedBattleReachRows()) {
        EXPECT_GT(reached[row], 0) << row;
    }
}

}  // namespace
}  // namespace ostinato::test
