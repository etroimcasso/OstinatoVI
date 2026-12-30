// Fights recorded on the running cartridge (tools/damage-trace/README.md § Tracing with no window) replayed through
// the port: the recording's lines read back (trace/whole_parse.h), the port's battle ticked once per run of the
// graphics program's interrupt with each run's facts read off the log, and the state, the requests and what the game
// keeps compared with the recording's at every loop step and at the close (DamageOracle::replayRecording()). Reading
// a recording, a player's record, a tool's write and the bytes past the records need no machine and run in every run
// of the tests; every replay hosts the cartridge on the engine's machine and is skipped by a brief run
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h).
//
// Authority: docs/contracts/battle_core.md § What the graphics program hands the battle program.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "battle/battle_requests.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/player_intake.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/read/monster_names.h"
#include "cartridge/read/records.h"
#include "game/battle_switches.h"
#include "oracle/damage_oracle.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"
#include "scenarios/battle/recording.h"
#include "trace/whole_parse.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

namespace fs = std::filesystem;
using trace::CallKind;
using trace::Recording;
using trace::RecordedSpan;

Recording parse(const std::string& text) {
    std::istringstream in{text};
    return trace::readRecording(in);
}

// ─── reading a recording ────────────────────────────────────────────────────────────────────────

TEST(RecordingParse, ASpanIsAnInterruptRunAndTheLinesToTheNext) {
    const Recording recording = parse(
        "battle entered 0\n"
        "start $7E:0000 00FF\n"
        "start $7F:15E7 0102\n"
        "run 0 00\n"
        "call 3 00 D7 FF804100FF FFFFFFFFFFFFFFFFFFFFFFFF 00 00\n"
        "past 71 C000000000000000000000000000000000000000000000000000000000000000000000000000000000000000 graphics\n"
        "tick 4\n"
        "resume 5 00\n"
        "step 5\n"
        "graphics 5 01\n"
        "call 5 01 00 FF804100FF FFFFFFFFFFFFFFFFFFFFFFFF 00 00\n"
        "tick 5\n"
        "record 6 0 011D000008FF0000\n"
        "look 6 1\n"
        "clock 6\n"
        "resume 6 01\n"
        "below 6 1D clock\n"
        "window 6 01\n"
        "call 6 0B 02 FF804100FF FFFFFFFFFFFFFFFFFFFFFFFF 00 00\n"
        "step 6\n"
        "wrote 6 $00B0 0000\n"
        "handed 6 $000E 2A\n"
        "carried 6 $00B9 8F\n"
        "graphics 6 01\n"
        "call 6 01 00 FF804100FF FFFFFFFFFFFFFFFFFFFFFFFF 00 00\n"
        "tick 6\n"
        "clock 7\n"
        "stop 7 01\n"
        "load 7\n"
        "call 7 04 00 FF804100FF 000000000000000000000000 00 00\n"
        "script 7 02270000FF 0002 \n"
        "written 8 $7E:361E 0000\n"
        "read 7 clock $7E:2BAE FF graphics\n"
        "battle returned 9\n"
        "end $7E:0000 00FF\n");
    EXPECT_EQ(recording.enteredOn, 0u);
    ASSERT_EQ(recording.start.size(), 2u);
    EXPECT_EQ(recording.start[1].at, 0x7F15E7u);
    EXPECT_EQ(recording.start[1].bytes, (std::vector<std::uint8_t>{0x01, 0x02}));
    ASSERT_EQ(recording.spans.size(), 4u);
    // The lines before the first interrupt: the start's.
    const RecordedSpan& prelude = recording.spans[0];
    EXPECT_FALSE(prelude.interruptRan);
    EXPECT_EQ(prelude.running, std::optional<std::uint8_t>{0});
    ASSERT_EQ(prelude.past.size(), 1u);
    EXPECT_TRUE(prelude.past[0].bySheet);
    EXPECT_EQ(prelude.past[0].bytes[0], 0xC0);
    ASSERT_EQ(prelude.calls.size(), 1u);
    EXPECT_EQ(recording.calls[0].call.command, 0x00);
    EXPECT_EQ(recording.calls[0].call.slot, 0xD7);
    // The opening's return: the loop's first wait reached with no body, the opening's own `resume` running none.
    const RecordedSpan& opening = recording.spans[1];
    EXPECT_EQ(opening.frame, 5u);
    EXPECT_FALSE(opening.bodyRuns);
    ASSERT_TRUE(opening.step.has_value());
    EXPECT_EQ(recording.calls[1].kind, CallKind::TheLoopsWait);
    // The next interrupt's run: its lines name the frame after the tick's, and the loop's wait's return runs the body.
    const RecordedSpan& first = recording.spans[2];
    EXPECT_TRUE(first.interruptRan);
    EXPECT_EQ(first.frame, 6u);
    EXPECT_EQ(first.clocks, 1);
    ASSERT_EQ(first.records.size(), 1u);
    EXPECT_EQ(first.records[0].place, 0);
    EXPECT_EQ(first.records[0].bytes[1], 0x1D);
    EXPECT_EQ(first.lookSlots, (std::vector<std::uint8_t>{1}));
    EXPECT_EQ(first.below, std::optional<std::uint8_t>{0x1D});
    EXPECT_EQ(first.belowWriter, "clock");
    EXPECT_EQ(first.menuWindow, std::optional<std::uint8_t>{0x01});
    EXPECT_EQ(first.resumed, (std::vector<std::uint8_t>{0x01}));
    EXPECT_TRUE(first.bodyRuns);
    ASSERT_TRUE(first.step.has_value());
    EXPECT_EQ(first.step->frame, 6u);
    ASSERT_EQ(first.step->wrote.size(), 1u);
    EXPECT_EQ(first.step->wrote[0].at, 0x00B0u);
    EXPECT_EQ(first.step->wrote[0].bytes, (std::vector<std::uint8_t>{0, 0}));
    EXPECT_EQ(first.step->handed[0].bytes, (std::vector<std::uint8_t>{0x2A}));
    EXPECT_EQ(first.step->carried[0].at, 0x00B9u);
    ASSERT_EQ(first.calls.size(), 2u);
    EXPECT_EQ(recording.calls[first.calls[0]].call.command, 0x0B);
    EXPECT_EQ(recording.calls[first.calls[0]].call.slot, 0x02);
    EXPECT_EQ(recording.calls[first.calls[0]].kind, CallKind::Other);
    EXPECT_EQ(recording.calls[first.calls[1]].kind, CallKind::TheLoopsWait);
    // The last: a script call with its script, a stop, a sheet load, a read and the return.
    const RecordedSpan& second = recording.spans[3];
    EXPECT_EQ(second.frame, 7u);
    EXPECT_EQ(second.timeStop, std::optional<std::uint8_t>{1});
    EXPECT_TRUE(second.sheetLoaded);
    EXPECT_FALSE(second.bodyRuns);
    ASSERT_EQ(second.calls.size(), 1u);
    const trace::RecordedCall& script = recording.calls[second.calls[0]];
    EXPECT_EQ(script.call.command, 0x04);
    ASSERT_TRUE(script.script.has_value());
    EXPECT_EQ(script.script->queue, (std::vector<std::uint8_t>{0x02, 0x27, 0x00, 0x00, 0xFF}));
    EXPECT_EQ(script.script->params, (std::vector<std::uint8_t>{0x00, 0x02}));
    EXPECT_TRUE(script.script->numerals.empty());
    ASSERT_EQ(second.reads.size(), 1u);
    EXPECT_EQ(second.reads[0].cell, 0x7E2BAEu);
    EXPECT_EQ(second.reads[0].writer, "graphics");
    EXPECT_TRUE(second.battleReturned);
    ASSERT_EQ(recording.written.size(), 1u);
    EXPECT_EQ(recording.written[0].frame, 8u);
    EXPECT_EQ(recording.written[0].at, 0x7E361Eu);
    EXPECT_EQ(recording.returnedOn, std::optional<std::uint64_t>{9});
    ASSERT_EQ(recording.end.size(), 1u);
}

// A wrap-up wait's return resumes the battle program's own code only on the last of its run.
TEST(RecordingParse, AWrapUpWaitsReturnRunsTheBodyOnlyAfterTheLast) {
    const Recording recording = parse(
        "battle entered 0\n"
        "tick 10\n"
        "resume 11 04\n"
        "wrapup 11\n"
        "call 11 01 00 FF804100FF 000000000000000000000000 00 00\n"
        "tick 11\n"
        "clock 12\n"
        "resume 12 01\n"
        "wrapup 12\n"
        "call 12 01 00 FF804100FF 000000000000000000000000 00 00\n"
        "tick 12\n"
        "clock 13\n"
        "resume 13 01\n"
        "call 13 0A 00 FF804100FF 000000000000000000000000 00 00\n"
        "tick 13\n"
        "clock 14\n"
        "clock 14\n"
        "resume 14 00\n");
    ASSERT_EQ(recording.spans.size(), 5u);
    EXPECT_TRUE(recording.spans[1].bodyRuns) << "a script's return";
    EXPECT_EQ(recording.spans[1].wrapUpWaits, 1);
    EXPECT_EQ(recording.calls[0].kind, CallKind::AWrapUpWait);
    EXPECT_FALSE(recording.spans[2].bodyRuns) << "a wrap-up wait's return with another wait after it";
    EXPECT_TRUE(recording.spans[3].bodyRuns) << "the last wrap-up wait's return";
    EXPECT_FALSE(recording.spans[4].bodyRuns) << "the opening's return";
    EXPECT_EQ(recording.spans[4].clocks, 2);
}

TEST(RecordingParse, ALineTheLogDoesNotWriteFailsNamingIt) {
    EXPECT_THROW(parse("battle entered 0\nfoo 1\n"), std::runtime_error);
    EXPECT_THROW(parse("battle entered 0\ntick 1\nwrote 2 $00B0 00\n"), std::runtime_error) << "a run with no step";
    EXPECT_THROW(parse("battle entered 0\ntick 1\ncall 2 01 00 FF804100FF 000000000000000000000000 00 00\n"),
                 std::runtime_error)
        << "a frame wait with no wait reached";
    EXPECT_THROW(parse("battle entered 0\ntick 1\ncall 2 0B 00 FF804100FF 000000000000000000000000 00\n"),
                 std::runtime_error)
        << "a call line short a word";
    EXPECT_THROW(parse("battle entered 0\ntick 1\nscript 2 02270000FF 0002 \n"), std::runtime_error)
        << "a script with no call";
    EXPECT_THROW(parse("battle entered 0\ntick 1\nstep 2\nwrote 2 $00B0 000\n"), std::runtime_error) << "an odd run";
    EXPECT_THROW(parse("tick 1\n"), std::runtime_error) << "no entry";
}

// ─── a player's record ──────────────────────────────────────────────────────────────────────────

TEST(PlayerRecord, TheEightBytesReadBackAsTheAction) {
    const std::array<std::uint8_t, 8> bytes{0x01, 0x02, 0x1E, 0x05, 0x00, 0x1F, 0x00, 0x03};
    const std::optional<battle::PlayerAction> action = cartridge::playerRecordOf(bytes);
    ASSERT_TRUE(action.has_value());
    EXPECT_EQ(action->character, battle::BattlerSlot::character(1));
    EXPECT_EQ(action->command, BattleCommandId::MAGIC);
    EXPECT_EQ(action->attack, static_cast<AttackId>(0x1E));
    EXPECT_EQ(action->targets.characters.bits, 0x05);
    EXPECT_EQ(action->targets.monsters.bits, 0x00);
    EXPECT_EQ(action->secondAttack, static_cast<AttackId>(0x1F));
    EXPECT_EQ(action->secondTargets.monsters.bits, 0x03);
}

TEST(PlayerRecord, APlaceHoldingNoRecordReadsAsNoneAndAStraySlotThrows) {
    EXPECT_FALSE(cartridge::playerRecordOf(std::array<std::uint8_t, 8>{0xFF, 0x1D, 0, 0, 0x08, 0xFF, 0, 0}).has_value());
    EXPECT_THROW((void)cartridge::playerRecordOf(std::array<std::uint8_t, 8>{0x07, 0, 0, 0, 0, 0, 0, 0}),
                 std::invalid_argument);
}

// ─── the port's side of a replay ────────────────────────────────────────────────────────────────

TEST(MonsterNames, TheSixteenBytesReadBackAsTheLinesAndWriteOutAgain) {
    // Two guards and a Lobo: names $0019 and $0000, two and one alive, the other two lines empty ($FFFF, none alive).
    const std::array<std::uint8_t, cartridge::cells::kMonsterNameDataBytes> bytes{
        0x19, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00};
    const battle::MonsterNameLines lines = cartridge::monsterNameLinesOf(bytes);
    EXPECT_EQ(lines[0], (battle::MonsterNameLine{.name = static_cast<MonsterId>(0x19), .alive = 2}));
    EXPECT_EQ(lines[1], (battle::MonsterNameLine{.name = static_cast<MonsterId>(0), .alive = 1}));
    EXPECT_EQ(lines[2], (battle::MonsterNameLine{.name = std::nullopt, .alive = 0}));
    EXPECT_EQ(lines[3], (battle::MonsterNameLine{.name = std::nullopt, .alive = 0}));
    EXPECT_EQ(cartridge::monsterNameBytesOf(lines), bytes);
    EXPECT_EQ(cartridge::monsterNameBytesOf(battle::kMonsterNamesDrawnAtPowerOn),
              (std::array<std::uint8_t, cartridge::cells::kMonsterNameDataBytes>{}))
        << "the power-on zeros are four lines of name 0 with none alive";
}

TEST(RecordingReplay, AToolsWriteLandsOnTheFieldItMeans) {
    battle::BattleState state;
    trace::applyToolWrite(state, trace::readCellWrite("100", "$7E:3BFC", "0100"));
    EXPECT_EQ(state.at(battle::BattlerSlot::fromIndex(4)).hp, 1);
    trace::applyToolWrite(state, trace::readCellWrite("100", "$7E:3C02", "01000200"));
    EXPECT_EQ(state.at(battle::BattlerSlot::fromIndex(7)).hp, 1);
    EXPECT_EQ(state.at(battle::BattlerSlot::fromIndex(8)).hp, 2);
    trace::applyToolWrite(state, trace::readCellWrite("162", "$7E:361E", "FFFF"));
    EXPECT_EQ(state.topActionSlot.targets.characters.bits, 0xFF);
    EXPECT_EQ(state.topActionSlot.targets.monsters.bits, 0xFF);
    EXPECT_THROW(trace::applyToolWrite(state, trace::readCellWrite("10", "$7E:1608", "63")), std::runtime_error);
    EXPECT_THROW(trace::applyToolWrite(state, trace::readCellWrite("10", "$7E:3BF5", "0100")), std::runtime_error)
        << "half a word";
}

TEST(RecordingReplay, TheBytesPastTheRecordsReadInTheLogsOrder) {
    std::array<std::uint8_t, 44> bytes{};
    bytes[0] = 0xC0;
    bytes[1] = 0x01;
    bytes[2] = static_cast<std::uint8_t>(ItemId::MITHRILKNIFE);
    bytes[3 + 1] = 0x09;  // the record's graphics byte
    bytes[40] = 0xAA;
    bytes[43] = 0x55;
    const battle::PastTheRecords past = trace::pastTheRecordsOf(bytes);
    EXPECT_EQ(past.maxHpHighByteBelowTheFirst, 0xC0);
    EXPECT_EQ(past.maxMpHighByteBelowTheFirst, 0x01);
    EXPECT_EQ(past.weaponBelowTheFirst, ItemId::MITHRILKNIFE);
    EXPECT_EQ(static_cast<int>(past.recordForNoRecord.graphics), 0x09);
    EXPECT_EQ(past.upperPlanesOfTheEquipmentRows[0], 0xAA);
    EXPECT_EQ(past.upperPlanesOfTheEquipmentRows[3], 0x55);
}

TEST(RecordingReplay, TheCellsAreTheStartsWithEveryRunSinceApplied) {
    std::vector<trace::CellRun> start{{.at = 0x7E0000, .bytes = std::vector<std::uint8_t>(0x4000, 0x11)}};
    trace::RecordedCells cells{start};
    EXPECT_EQ(cells.cells()[0x2F41], 0x11);
    const std::vector<trace::CellRun> wrote{{.at = 0x2F41, .bytes = {0x01, 0x02}}};
    cells.apply(wrote);
    EXPECT_EQ(cells.cells()[0x2F41], 0x01);
    EXPECT_EQ(cells.cells()[0x2F42], 0x02);
    cells.apply(trace::readCellWrite("162", "$7E:361E", "0000"));
    EXPECT_EQ(cells.cells()[0x361E], 0x00);
    cells.apply(trace::readCellWrite("1", "$7F:15FF", "00"));
    EXPECT_EQ(cells.cells()[0x15FF], 0x11) << "a write past the battle's cells changes nothing here";
    EXPECT_THROW(trace::RecordedCells{std::vector<trace::CellRun>{}}, std::invalid_argument);
}

TEST(RecordingReplay, TheHandedCellsThePortTakesAreTheMenusAndTheCountdowns) {
    battle::BattleState state;
    // A Tonic's record written into the inventory's third place, the second shield hand, two flags and the countdown.
    const std::vector<trace::CellRun> handed{
        {.at = 0x2686 + 2 * 5, .bytes = {0xE8, 0x00, 0x00, 0x04, 0xFF}},
        {.at = 0x2B9A + 5, .bytes = {0xFF, 0x80, 0x00, 0x00, 0x00}},
        {.at = 0x2F30, .bytes = {0x00, 0x01}},
        {.at = 0x1DD1, .bytes = {0x20}},
    };
    trace::BattleCells cells{};
    for (const trace::CellRun& run : handed) {
        std::copy(run.bytes.begin(), run.bytes.end(), cells.begin() + run.at);
    }
    trace::takeHandedCells(state, handed, cells);
    EXPECT_EQ(state.inventory.items[2].item, static_cast<ItemId>(0xE8));
    EXPECT_EQ(state.inventory.items[2].quantity, 4);
    EXPECT_EQ(state.inventory.shieldHands[1].item, ItemId::EMPTY);
    EXPECT_EQ(state.equipmentChangeFlags[1], 1);
    EXPECT_TRUE(state.eventTimerExpired);
    // A trade that changed one byte of the record hands that byte alone; the record is read whole off the cells.
    cells[0x2686 + 2 * 5 + 3] = 0x03;
    const std::vector<trace::CellRun> part{{.at = 0x2686 + 2 * 5 + 3, .bytes = {0x03}}};
    trace::takeHandedCells(state, part, cells);
    EXPECT_EQ(state.inventory.items[2].item, static_cast<ItemId>(0xE8));
    EXPECT_EQ(state.inventory.items[2].quantity, 3);
}

TEST(RecordingReplay, TheGraphicsSideCellsTheReplayModels) {
    EXPECT_TRUE(trace::graphicsSideCellModeled(0x7E000E));
    EXPECT_TRUE(trace::graphicsSideCellModeled(0x7E15DB));
    EXPECT_TRUE(trace::graphicsSideCellModeled(0x7E2BAE));
    EXPECT_TRUE(trace::graphicsSideCellModeled(0x7E2F33));
    EXPECT_TRUE(trace::graphicsSideCellModeled(0x7E2F51));
    EXPECT_TRUE(trace::graphicsSideCellModeled(0x7E2689));
    EXPECT_FALSE(trace::graphicsSideCellModeled(0x7E0010));
    EXPECT_FALSE(trace::graphicsSideCellModeled(0x7E2D6E));
}

// ─── the recordings ─────────────────────────────────────────────────────────────────────────────

TEST(RecordingReplay, TheReadsALandedRecordHoldsLeaveTheGate) {
    // Place 1's record, landed on frame 242: slot 1, MagiTek (1D), attack 0, the monsters' byte 08.
    const trace::RecordedRecord landed{.frame = 242, .place = 1, .bytes = {0x01, 0x1D, 0x00, 0x00, 0x08, 0xFF, 0x00, 0x00}};
    std::vector<trace::UnwrittenRead> reads{
        {.at = 0x7E2BB7, .value = 0x1D},  // the command byte, as the record holds it
        {.at = 0x7E2BB6, .value = 0x01},  // the slot byte, as it landed
        {.at = 0x7E2BB6, .value = 0xFF},  // the slot byte polled before the record landed: the gate's
        {.at = 0x7E2BBA, .value = 0x09},  // the monsters' targets, another byte: the gate's
        {.at = 0x7E2BAF, .value = 0x1D},  // place 0's command byte: no record landed there
        {.at = 0x7E3A6A, .value = 0x08},  // the ring's position
    };
    trace::takeReadsHeldByTheLandedRecords(reads, std::span<const trace::RecordedRecord>(&landed, 1));
    ASSERT_EQ(reads.size(), 4u);
    EXPECT_EQ(reads[0].at, 0x7E2BB6u);
    EXPECT_EQ(reads[0].value, 0xFF);
    EXPECT_EQ(reads[1].at, 0x7E2BBAu);
    EXPECT_EQ(reads[2].at, 0x7E2BAFu);
    EXPECT_EQ(reads[3].at, 0x7E3A6Au);
}

class BattleRecordingsTest : public ::testing::Test {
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

    static Recording recording(const char* name) {
        const fs::path file = fs::path{OSTINATO_BATTLE_RECORDINGS} / (std::string{name} + ".log");
        std::ifstream log{file};
        if (!log) {
            throw std::runtime_error("the recording could not be read: " + file.string());
        }
        return trace::readRecording(log);
    }

    // The recording replayed through the port with no difference; what the replay reports, for the test's own
    // assertions. The look refreshes beyond the harness model's, the interrupt runs that called the clock twice
    // and the loop steps whose byte below the records a menu window's close or a fallen monster's fade left are
    // recorded with the test.
    static trace::RecordingCheck replayed(const char* name) {
        const Recording recorded = recording(name);
        trace::RecordingCheck check;
        withStartedOracle(image(), [&](trace::DamageOracle& oracle) {
            oracle.useText(content().text);
            oracle.useMonsterSprites(content().monsterSprites);
            check = oracle.replayRecording(recorded);
        });
        EXPECT_EQ(check.differences, "") << name;
        EXPECT_TRUE(check.readsNotModeled.empty())
            << name << ": the battle program read " << check.readsNotModeled.size()
            << " graphics-side cells the replay does not model, the first $" << std::hex << check.readsNotModeled.front();
        ::testing::Test::RecordProperty(std::string{name} + " steps", static_cast<int>(check.steps));
        ::testing::Test::RecordProperty(std::string{name} + " ticks", static_cast<int>(check.ticks));
        ::testing::Test::RecordProperty(std::string{name} + " looks beyond the model",
                                        check.looks - check.looksTheModelRefreshes);
        ::testing::Test::RecordProperty(std::string{name} + " runs with two clocks", check.runsWithTwoClocks);
        ::testing::Test::RecordProperty(std::string{name} + " below at a window's close", check.belowAtAWindowsClose);
        ::testing::Test::RecordProperty(std::string{name} + " below after a fade", check.belowAfterAFade);
        return check;
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
};

std::vector<std::uint8_t>* BattleRecordingsTest::image_ = nullptr;
assets::IngestedContent* BattleRecordingsTest::content_ = nullptr;

// Whether a script among the requests holds a command of kind T.
template <typename T>
bool aScriptHolds(const std::vector<battle::BattleRequest>& requests) {
    return std::any_of(requests.begin(), requests.end(), [](const battle::BattleRequest& request) {
        const auto* script = std::get_if<battle::RunBattleScript>(&request);
        return script != nullptr && std::any_of(script->commands.begin(), script->commands.end(),
                                                [](const battle::BattleScriptCommand& command) {
                                                    return std::holds_alternative<T>(command);
                                                });
    });
}

TEST_F(BattleRecordingsTest, TheFirstFightWonReplaysToItsWriteBack) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const trace::RecordingCheck check = replayed("first-fight-won");
    ASSERT_TRUE(check.result.has_value());
    EXPECT_TRUE(std::holds_alternative<battle::BattleWon>(check.result->outcome));
    EXPECT_EQ(check.steps, 117u);
}

TEST_F(BattleRecordingsTest, TheLossToTheMagitekArmorReplaysWithTheDefeatSwitchSet) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const trace::RecordingCheck check = replayed("lost-to-magitek-armor");
    ASSERT_TRUE(check.result.has_value());
    EXPECT_TRUE(std::holds_alternative<battle::BattleLost>(check.result->outcome));
    EXPECT_TRUE(check.result->switches.isSet(game::kPartyDefeatedSwitch));
}

TEST_F(BattleRecordingsTest, TheGuardsActBeforeThePartyAndTheFightReplays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const Recording recorded = recording("guards-act-first");
    // The first script played is a monster's attack, before any record of the player's lands.
    const auto firstScript = std::find_if(recorded.calls.begin(), recorded.calls.end(),
                                          [](const trace::RecordedCall& call) { return call.script.has_value(); });
    ASSERT_NE(firstScript, recorded.calls.end());
    std::optional<std::uint64_t> firstRecord;
    for (const RecordedSpan& span : recorded.spans) {
        if (!span.records.empty() && !firstRecord) {
            firstRecord = span.records.front().frame;
        }
    }
    ASSERT_TRUE(firstRecord.has_value());
    EXPECT_LT(firstScript->frame, *firstRecord);
    const trace::RecordingCheck check = replayed("guards-act-first");
    ASSERT_TRUE(check.result.has_value());
    EXPECT_TRUE(std::holds_alternative<battle::BattleWon>(check.result->outcome));
}

// The Officer's formation: the recording holds no monster dialog (none of its scripts carries the dialog command), and
// the battle event it plays is the celebration's event 1.
TEST_F(BattleRecordingsTest, TheOfficersFightReplaysToItsCelebration) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const Recording recorded = recording("officer-and-birthday-suit");
    for (const trace::RecordedCall& call : recorded.calls) {
        if (call.script) {
            for (std::size_t at = 0; at + 1 < call.script->queue.size(); at += 4) {
                EXPECT_NE(call.script->queue[at], 0x10) << "a monster dialog in the recording";
            }
        }
    }
    const trace::RecordingCheck check = replayed("officer-and-birthday-suit");
    EXPECT_TRUE(aScriptHolds<battle::BattleEventPlays>(check.requests)) << "the celebration's event 1";
    EXPECT_FALSE(aScriptHolds<battle::MonsterDialogShown>(check.requests));
    ASSERT_TRUE(check.result.has_value());
    EXPECT_TRUE(std::holds_alternative<battle::BattleWon>(check.result->outcome));
}

TEST_F(BattleRecordingsTest, CureAndATonicChosenThroughTheMenuAreTakenInAndTheFightReplays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const Recording recorded = recording("cure-and-tonic");
    bool magic = false;
    bool item = false;
    for (const RecordedSpan& span : recorded.spans) {
        for (const trace::RecordedRecord& record : span.records) {
            magic = magic || record.bytes[1] == static_cast<std::uint8_t>(BattleCommandId::MAGIC);
            item = item || record.bytes[1] == static_cast<std::uint8_t>(BattleCommandId::ITEM);
        }
    }
    EXPECT_TRUE(magic);
    EXPECT_TRUE(item);
    const trace::RecordingCheck check = replayed("cure-and-tonic");
    ASSERT_TRUE(check.result.has_value());
}

TEST_F(BattleRecordingsTest, ThePincerStartsAsOneAndReplays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const Recording recorded = recording("pincer");
    const trace::RecordedCells cells{recorded.start};
    // $201F is the battle type as the start left it: a pincer; $2EAC-$2EAD the monsters on each side.
    const RecordedSpan& firstStep = *std::find_if(recorded.spans.begin(), recorded.spans.end(),
                                                  [](const RecordedSpan& span) { return span.step.has_value(); });
    trace::RecordedCells atTheFirstStep{recorded.start};
    atTheFirstStep.apply(firstStep.step->wrote);
    atTheFirstStep.apply(firstStep.step->handed);
    EXPECT_EQ(atTheFirstStep.cells()[0x201F], static_cast<std::uint8_t>(battle::BattleType::Pincer));
    EXPECT_EQ(atTheFirstStep.cells()[0x2EAC], 0x39);
    EXPECT_EQ(atTheFirstStep.cells()[0x2EAD], 0x06);
    const trace::RecordingCheck check = replayed("pincer");
    ASSERT_TRUE(check.result.has_value());
}

TEST_F(BattleRecordingsTest, TheFinalBattlesFirstStageScrollsIntoTheSecondAndReplays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const Recording recorded = recording("final-battle-first-stage");
    EXPECT_TRUE(recorded.end.empty()) << "the recording stops in the second stage";
    const trace::RecordingCheck check = replayed("final-battle-first-stage");
    EXPECT_TRUE(std::any_of(check.requests.begin(), check.requests.end(), [](const battle::BattleRequest& request) {
        return std::holds_alternative<battle::ScrollFinalBattleBackground>(request);
    }));
    EXPECT_EQ(check.steps, 112u) << "the second stage's first steps among them";
    EXPECT_FALSE(check.result.has_value());
}

// The side attack's Jump answered while the opening message holds the top slot, on both of the stance's writes.
class SideAttackJumpTest : public BattleRecordingsTest, public ::testing::WithParamInterface<const char*> {};

TEST_P(SideAttackJumpTest, TheStanceCarriesTheWrittenTargetsAndTheFightReplays) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const Recording recorded = recording(GetParam());
    ASSERT_EQ(recorded.written.size(), 1u);
    EXPECT_EQ(recorded.written[0].at, 0x7E361Eu);
    const std::uint8_t byte = std::string_view{GetParam()}.ends_with("0000") ? 0x00 : 0xFF;
    EXPECT_EQ(recorded.written[0].bytes, (std::vector<std::uint8_t>{byte, byte}));
    const trace::RecordingCheck check = replayed(GetParam());
    ASSERT_TRUE(check.result.has_value());
    EXPECT_TRUE(std::holds_alternative<battle::BattleWon>(check.result->outcome));
}

INSTANTIATE_TEST_SUITE_P(BothWrites, SideAttackJumpTest,
                         ::testing::Values("side-attack-jump-0000", "side-attack-jump-ffff"));

}  // namespace
}  // namespace ostinato::test
