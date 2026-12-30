// Whole battles on the oracle (tools/damage-trace/README.md § The battle whole): the frame model's
// opening as the recorded fights measured it, and a script's frames; the battle program driven a loop
// step at a time adds up to the same battle called once; the first fight runs to its end the same on
// both sides; the cells the carried-read gate passes by a rule of its own, and what an empty party slot's
// equipment refresh writes at a later final-battle stage, reach nothing, each proved by a battle run twice
// with the cells written two ways; an empty party slot's hands, which the start reads from bank $7F; eight
// battles read against the listing at the step each is about; a state with its list of actions out of order
// written into a machine; a loop step entered with the registers of the graphics call made last before it, and the
// frame interrupt's frame laid at its wait with them; a Jump's ready stance, read on a drawn battle as aimed at the action pool's top
// slot's targets and not the Jump's own; a drawn battle's story countdown running out in time for its end to
// play out before the frame cap, and the check naming the port's outcome frame at the cap; the aim at Shadow
// seated with no record giving the battle what his leaving needs; a formation change leaving the places a scripted
// setup stood the party on; and 100 drawn battles are the port's to their ends.
//
// Every test that asks the cartridge on the engine's machine, and the aim's, skips in a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h).

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/action_queue.h"
#include "battle/attack.h"
#include "battle/battle_end.h"
#include "battle/battle_requests.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/past_a_table.h"
#include "battle/commands.h"
#include "battle/first_slot_sheet_tiles.h"
#include "battle/items_obtained.h"
#include "battle/party_looks.h"
#include "battle/party_setup.h"
#include "battle/past_the_records.h"
#include "cartridge/battle.h"
#include "cartridge/calls.h"
#include "cartridge/cell_writer.h"
#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/frame/field_stack.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/machine.h"
#include "cartridge/read/script.h"
#include "cartridge/routines.h"
#include "data/battle_gfx_tables.h"
#include "data/formations.h"
#include "data/item_properties.h"
#include "data/monster_items.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/status/effects.h"
#include "game/character_record.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/formation_id.h"
#include "machine/machine_state.h"
#include "oracle/battle/measured_start.h"
#include "oracle/damage_oracle.h"
#include "ostinato/item_id.h"
#include "ostinato/max_boost.h"
#include "ostinato/monster_id.h"
#include "ostinato/status_id.h"
#include "retropp/guest_escape.h"
#include "retropp/memory_region.h"
#include "retropp/snes.h"
#include "retropp/vm.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/presentation_model.h"
#include "scenarios/battle/start.h"
#include "scenarios/battle/start_draw.h"
#include "scenarios/battle/whole_battle.h"
#include "scenarios/damage/damage.h"
#include "items_obtained_test_support.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

namespace fs = std::filesystem;
using trace::DamageOracle;

// The battle program's entry, as the field's jump to it lands (battle/battle_main.asm:39-40).
constexpr std::uint32_t kBattleEntry = 0xC20000;
// How far past first-fight.inputs's last line a run looks for its battle.
constexpr std::uint64_t kRunOutFrames = 600;
// A battle short enough for one bound call: the opening, then the steps up to this many frames, when the
// cartridge's own event 4 ends it.
constexpr std::uint64_t kShortBattleFrames = 120;
constexpr std::uint64_t kModelSeed = 1;
// The battles DrawnBattlesAreThePorts draws.
constexpr int kDrawnBattles = 100;

class BattleWholeOracleTest : public ::testing::Test {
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
        delete firstFight_;
        firstFight_ = nullptr;
    }

    static std::span<const std::uint8_t> image() { return assets::stripCopierHeader(*image_); }
    static const assets::IngestedContent& content() { return *content_; }
    static assets::HiRomImage cartridge() { return assets::HiRomImage{image()}; }

    // The machine on the tick before the first fight in Narshe's battle program is entered, played from
    // power-on by first-fight.inputs.
    static const std::vector<std::uint8_t>& firstFight() {
        if (firstFight_ == nullptr) {
            std::ifstream inputs{fs::path{OSTINATO_DAMAGE_TRACE_RECORDINGS} / "../../../tools/damage-trace/inputs/first-fight.inputs"};
            if (!inputs) {
                throw std::runtime_error("first-fight.inputs could not be read");
            }
            const std::vector<trace::InputStep> script = trace::readInputScript(inputs);
            const std::uint64_t lastFrame = script.back().frame + kRunOutFrames;
            firstFight_ = new std::vector<std::uint8_t>{};
            trace::runOnLoop([&] {
                retropp::Vm::SNES machine{retropp::VmConfig{}};
                machine.hostRom(image());
                bool entered = false;
                machine.registerEscapes(retropp::escapes(retropp::GuestEscape{
                    .key = "battle entry", .at = kBattleEntry, .handler = [&](retropp::Vm&, std::uint32_t) { entered = true; }}));
                machine.run(retropp::Vm::Advance::OnTick);
                std::vector<std::uint8_t> kept;
                for (std::uint64_t frame = 0; !entered && frame <= lastFrame; ++frame) {
                    machine.buttons(retropp::snes::Ports{.one = trace::buttonsAt(script, frame), .two = std::nullopt});
                    machine.advanceTick();
                    if (!entered) {
                        kept = machine.state();
                    }
                }
                machine.stop();
                if (!entered) {
                    throw std::runtime_error("first-fight.inputs reached no battle");
                }
                *firstFight_ = std::move(kept);
            });
        }
        return *firstFight_;
    }

    // The first fight's start, read off the machine as the field leaves it the tick before.
    static trace::StartScenario firstFightScenario() {
        trace::StartScenario scenario;
        trace::runOnLoop([&] {
            DamageOracle oracle{image()};
            oracle.start();
            if (!oracle.machine().restore(firstFight())) {
                throw std::runtime_error("the first fight's state did not restore");
            }
            scenario = oracle.readStartScenario();
        });
        return scenario;
    }

    static void ready(DamageOracle& oracle) {
        oracle.start();
        oracle.useText(content().text);
        oracle.useMonsterSprites(content().monsterSprites);
    }

    static std::vector<std::uint8_t>* image_;
    static assets::IngestedContent* content_;
    static std::vector<std::uint8_t>* firstFight_;
};

std::vector<std::uint8_t>* BattleWholeOracleTest::image_ = nullptr;
assets::IngestedContent* BattleWholeOracleTest::content_ = nullptr;
std::vector<std::uint8_t>* BattleWholeOracleTest::firstFight_ = nullptr;

// The stack's pages, where a battle called a step at a time holds the call made for the step: page $01
// for a battle called on a machine fresh from its reset code, page $15 for one the field calls.
constexpr std::size_t kPageSize = 0x100;
constexpr std::size_t kResetStackPage = 0x0100;
constexpr std::size_t kFieldStackPage = 0x1500;

bool onTheStack(std::size_t cell) {
    const std::size_t page = cell & ~(kPageSize - 1);
    return page == kResetStackPage || page == kFieldStackPage;
}

// Every cell off the stack's pages where two battles' cells part, one per line.
std::string differingCells(const trace::BattleCells& a, const trace::BattleCells& b) {
    std::string lines;
    for (std::size_t cell = 0; cell < a.size(); ++cell) {
        if (!onTheStack(cell) && a[cell] != b[cell]) {
            char text[48];
            std::snprintf(text, sizeof text, "$7E:%04zX %02X / %02X\n", cell, a[cell], b[cell]);
            lines += text;
        }
    }
    return lines;
}

std::vector<std::uint8_t> commandsOf(const std::vector<trace::GraphicsCall>& calls) {
    std::vector<std::uint8_t> commands;
    for (const trace::GraphicsCall& call : calls) {
        commands.push_back(call.command);
    }
    return commands;
}

// The opening as the seven recorded fights measured it: 75 runs of the interrupt's body, 38 of them up to
// and with the first clock call's, then 36 clock calls in all, two waits taking two frames each.
TEST(BattleWholeModelTest, TheMeasuredOpeningIsTheRecordedFightsOpening) {
    const trace::PresentationModel model = trace::measuredPresentationModel(kModelSeed);
    const std::vector<trace::Frame> frames = model.openingFrames();
    ASSERT_EQ(frames.size(), 75u);
    EXPECT_EQ(std::count_if(frames.begin(), frames.end(), [](trace::Frame frame) { return frame.clockCalled; }), 36);
    EXPECT_TRUE(std::none_of(frames.begin(), frames.begin() + 37, [](trace::Frame frame) { return frame.clockCalled; }));
    EXPECT_TRUE(frames[37].clockCalled) << "the 38th frame is the first clock call's";
    EXPECT_TRUE(frames.back().clockCalled);
}

constexpr trace::ScriptTime kScriptTimes[]{trace::ScriptTime::Running, trace::ScriptTime::Stopped,
                                           trace::ScriptTime::StoppedThenRunning};
constexpr std::size_t kTail = static_cast<std::size_t>(battle::kScriptTailFrames);

// A script's frames depend on the seed and its place only: with time running or stopped throughout, its own
// 0 to 8 and the tail's four.
TEST(BattleWholeModelTest, AScriptsFramesComeFromItsPlace) {
    const trace::PresentationModel model = trace::measuredPresentationModel(kModelSeed);
    for (std::size_t index = 0; index < 50; ++index) {
        for (const trace::ScriptTime time : kScriptTimes) {
            EXPECT_EQ(model.scriptFrames(index, time), model.scriptFrames(index, time));
        }
        const std::vector<trace::Frame> running = model.scriptFrames(index, trace::ScriptTime::Running);
        EXPECT_GE(running.size(), kTail);
        EXPECT_LE(running.size(), static_cast<std::size_t>(trace::kLongestScript));
        EXPECT_EQ(model.scriptFrames(index, trace::ScriptTime::Stopped).size(), running.size());
    }
}

// Every script's last four frames are whole frames of the graphics program, each with the clock and a look
// refresh, and none of its own refreshes a look (btlgfx_main.asm:22413-22418, BtlGfx_01 :392-409).
TEST(PresentationModel, AScriptsFramesEndInTheTailWithTheClockAndALookRefresh) {
    const trace::PresentationModel model = trace::measuredPresentationModel(kModelSeed);
    constexpr trace::Frame kTailFrame{.clockCalled = true, .refreshesALook = true};
    for (std::size_t index = 0; index < 50; ++index) {
        for (const trace::ScriptTime time : kScriptTimes) {
            const std::vector<trace::Frame> frames = model.scriptFrames(index, time);
            ASSERT_GE(frames.size(), kTail);
            const auto tail = frames.end() - static_cast<std::ptrdiff_t>(kTail);
            EXPECT_TRUE(std::all_of(tail, frames.end(), [&](trace::Frame frame) { return frame == kTailFrame; }))
                << index;
            EXPECT_TRUE(std::none_of(frames.begin(), tail, [](trace::Frame frame) { return frame.refreshesALook; }))
                << index;
        }
    }
}

// A script playing a battle event keeps the clock off its own frames (GfxCmd_0f :38208-38237) and the tail
// calls it again; any other script calls it on every frame.
TEST(PresentationModel, AScriptThatStopsTimeKeepsTheClockOffItsOwnFramesAndOnItsTail) {
    const trace::PresentationModel model = trace::measuredPresentationModel(kModelSeed);
    std::size_t ownFrames = 0;
    for (std::size_t index = 0; index < 50; ++index) {
        const std::vector<trace::Frame> stopped = model.scriptFrames(index, trace::ScriptTime::Stopped);
        ASSERT_GE(stopped.size(), kTail);
        const auto tail = stopped.end() - static_cast<std::ptrdiff_t>(kTail);
        EXPECT_TRUE(std::none_of(stopped.begin(), tail, [](trace::Frame frame) { return frame.clockCalled; })) << index;
        EXPECT_TRUE(std::all_of(tail, stopped.end(), [](trace::Frame frame) { return frame.clockCalled; })) << index;
        ownFrames += stopped.size() - kTail;
        const std::vector<trace::Frame> running = model.scriptFrames(index, trace::ScriptTime::Running);
        EXPECT_TRUE(std::all_of(running.begin(), running.end(), [](trace::Frame frame) { return frame.clockCalled; }))
            << index;
    }
    EXPECT_GT(ownFrames, 0u) << "some script draws frames of its own";
}

// The script after the final battle's scroll: frames with time stopped until the scroll has played (BtlGfx_0c
// :135 to _c19275 :22104), then the monsters' exit and entry with it running, then the tail. Each count is
// drawn 0 to 8, and over 200 places every one of them comes up.
TEST(PresentationModel, TheScrollsScriptHasStoppedFramesThenRunningOnesThenTheTail) {
    const trace::PresentationModel model = trace::measuredPresentationModel(kModelSeed);
    constexpr std::size_t kCounts = static_cast<std::size_t>(trace::kScriptOwnFramesAtMost) + 1;
    std::array<bool, kCounts> stoppedSeen{};
    std::array<bool, kCounts> runningSeen{};
    for (std::size_t index = 0; index < 200; ++index) {
        const std::vector<trace::Frame> frames = model.scriptFrames(index, trace::ScriptTime::StoppedThenRunning);
        ASSERT_GE(frames.size(), kTail);
        const auto tail = frames.end() - static_cast<std::ptrdiff_t>(kTail);
        const auto running = std::find_if(frames.begin(), tail, [](trace::Frame frame) { return frame.clockCalled; });
        const auto stopped = static_cast<std::size_t>(running - frames.begin());
        const auto runningCount = static_cast<std::size_t>(tail - running);
        EXPECT_TRUE(std::all_of(running, tail, [](trace::Frame frame) { return frame.clockCalled; })) << index;
        ASSERT_LT(stopped, kCounts);
        ASSERT_LT(runningCount, kCounts);
        stoppedSeen[stopped] = true;
        runningSeen[runningCount] = true;
    }
    EXPECT_TRUE(std::all_of(stoppedSeen.begin(), stoppedSeen.end(), [](bool seen) { return seen; }));
    EXPECT_TRUE(std::all_of(runningSeen.begin(), runningSeen.end(), [](bool seen) { return seen; }));
}

// A script read from the cartridge's queue stops battle time when it plays a battle event other than
// Gau's and Wrexsoul's (GfxCmd_0f btlgfx_main.asm:38203-38216). A formation change's script ($12) does
// not: its waits call the clock unless the final battle's scroll command came before it, which the queue
// does not hold.
TEST(BattleWholeModelTest, AQueueStopsTimeForABattleEventAndNotForAFormationChange) {
    // The queue's commands (four bytes each, $FF after the last): a battle event (Cmd_23 :13023) and
    // the events that leave time running.
    constexpr std::uint8_t kBattleEventCommand = 0x0F;
    constexpr std::uint8_t kEndOfQueue = 0xFF;
    constexpr std::uint8_t kGauEvent = 0x1B;
    constexpr std::uint8_t kWrexsoulEvent = 0x1F;
    constexpr std::uint8_t kAnyOtherEvent = 0x05;
    const std::uint8_t change = trace::kFinalBattleScrollCommand;

    EXPECT_FALSE(trace::scriptStopsTime(std::vector<std::uint8_t>{change, 0x00, 0x00, 0x00, kEndOfQueue}));
    EXPECT_FALSE(trace::scriptStopsTime(std::vector<std::uint8_t>{change, 0x80, 0x00, 0x00, kEndOfQueue}))
        << "the restart's bit in the first byte stops nothing";
    EXPECT_TRUE(trace::scriptStopsTime(std::vector<std::uint8_t>{kBattleEventCommand, kAnyOtherEvent, 0x00, 0x00,
                                                                 kEndOfQueue}));
    EXPECT_FALSE(trace::scriptStopsTime(std::vector<std::uint8_t>{kBattleEventCommand, kGauEvent, 0x00, 0x00,
                                                                  kEndOfQueue}));
    EXPECT_FALSE(trace::scriptStopsTime(std::vector<std::uint8_t>{kBattleEventCommand, kWrexsoulEvent, 0x00, 0x00,
                                                                  kEndOfQueue}));
    EXPECT_TRUE(trace::scriptStopsTime(std::vector<std::uint8_t>{change, 0x00, 0x00, 0x00, kBattleEventCommand,
                                                                 kAnyOtherEvent, 0x00, 0x00, kEndOfQueue}))
        << "an event after a formation change in the same queue";
}

// The first fight, from its written scenario, driven a loop step at a time and called once as the field
// calls it: the same graphics calls in the same order, the same steps' cells, and the same cells at the
// end; every step left the stack as it found it.
TEST_F(BattleWholeOracleTest, TheStepsAddUpToTheBattleCalledOnce) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const trace::BattleScenario scenario{.start = firstFightScenario(),
                                         .model = trace::measuredPresentationModel(kModelSeed),
                                         .frameCap = kShortBattleFrames};
    trace::runOnLoop([&] {
        DamageOracle stepped{image()};
        ready(stepped);
        const trace::WholeBattleResult steps = stepped.wholeBattle(scenario);
        DamageOracle once{image()};
        ready(once);
        const trace::WholeBattleResult whole = once.wholeBattleInOneCall(scenario);
        ASSERT_TRUE(whole.ended) << "the battle did not fit one bound call";
        EXPECT_TRUE(steps.ended);
        EXPECT_TRUE(steps.timedOut);
        EXPECT_EQ(steps.stackPointers.size(), 1u);
        EXPECT_EQ(commandsOf(steps.calls), commandsOf(whole.calls));
        ASSERT_EQ(steps.steps.size(), whole.steps.size());
        for (std::size_t step = 0; step < steps.steps.size(); ++step) {
            EXPECT_EQ(differingCells(steps.steps[step].cells, whole.steps[step].cells), "") << "step " << step;
            EXPECT_EQ(steps.steps[step].frame, whole.steps[step].frame) << "step " << step;
        }
        EXPECT_EQ(differingCells(steps.endCells, whole.endCells), "") << "at the end";
    });
}

// The first fight in Narshe, from its written scenario with the measured opening, run to its end on both
// sides: every loop step's state, its requests and the frame it is reached on, both gates, and what the
// game keeps.
TEST_F(BattleWholeOracleTest, TheFirstFightIsThePorts) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const trace::BattleScenario scenario{.start = firstFightScenario(),
                                         .model = trace::measuredPresentationModel(kModelSeed)};
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = oracle.checkBattle(scenario);
        EXPECT_EQ(check.differences, "");
        EXPECT_TRUE(check.cartridge.ended);
        EXPECT_EQ(check.cartridge.course, cartridge::HandedCourse::Ended);
        EXPECT_FALSE(check.cartridge.timedOut);
    });
}

// The last three places of the items obtained are other programs' between battles
// (docs/contracts/battle_rewards.md § D.8): a battle that touches none of them hands back every bit it was
// handed. The sweep's first drawn battle, handed places no item's record could fill — flags bits no record
// sets ($07) and a fifth byte's high four ($F0).
TEST_F(BattleWholeOracleTest, ATailNoRecordCouldFillIsHandedBackAsItCame) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const battle::ItemsObtainedTail handed{kNoRecordSaysThis, battle::kEmptyItemRecord, kNoRecordSaysThis};
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        trace::BattleScenario scenario =
            trace::drawBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                      oracle.cartridge());
        scenario.start.start.itemsObtainedTail = handed;
        const trace::BattleCheck check = oracle.checkBattle(scenario);
        EXPECT_EQ(check.differences, "") << trace::describe(scenario);
        EXPECT_EQ(check.cartridge.itemsObtainedTail, handed);
        ASSERT_TRUE(check.port.result.has_value());
        EXPECT_EQ(check.port.result->itemsObtainedTail, handed);
    });
}

// The cells the proofs below write, and the two ways each is written.
constexpr std::uint32_t kAttackThirdFlags = 0x7E11A4;
constexpr std::uint32_t kScriptFourthByte = 0x7E00B7;
constexpr std::uint32_t kTargetsBeingMade = 0x7E00B8;

// The step at whose frame wait a proof writes its cell: the one before the first step whose state holds
// battle event `event` among the actions that jump the line, so the write is in place through the step
// that queues it. Nothing when no step does.
std::optional<std::size_t> stepBeforeTheEventIsQueued(const trace::PortBattle& port, std::uint8_t event) {
    for (std::size_t step = 1; step < port.steps.size(); ++step) {
        const auto& queued = port.steps[step].immediateActions;
        if (std::any_of(queued.begin(), queued.end(), [event](const battle::Action& action) {
                const auto* played = std::get_if<battle::BattleEventAction>(&action);
                return played != nullptr && played->event == event;
            })) {
            return step - 1;
        }
    }
    return std::nullopt;
}

// A battle aimed at `aim`, then run twice on the cartridge with `at` written as `first` and then as
// `second` at the frame wait of the step before battle event `event` is queued: both runs agree with the
// port to the battle's end, so nothing the battle reads depends on what the cell held.
void expectTheCellReachesNothing(DamageOracle& oracle, const assets::IngestedContent& content, trace::BattleAim aim,
                                 std::uint8_t event, std::uint32_t at, const std::vector<std::uint8_t>& first,
                                 const std::vector<std::uint8_t>& second) {
    std::mt19937 rng{trace::kSweepSeed};
    const trace::AimedBattle drawn =
        trace::drawAimedBattleScenario(rng, content.text, content.monsterSprites, *content.noDanceBackground,
                                       oracle.cartridge(), aim);
    ASSERT_TRUE(drawn.reached) << "no battle of " << trace::kAimTries << " drawn reached " << trace::aimName(aim);
    const trace::PortBattle port = trace::portBattle(drawn.scenario, content.text, content.monsterSprites, content.characterSheets);
    const std::optional<std::size_t> step = stepBeforeTheEventIsQueued(port, event);
    ASSERT_TRUE(step.has_value()) << "the port's battle queues no event " << int{event};
    for (const std::vector<std::uint8_t>& bytes : {first, second}) {
        trace::BattleScenario written = drawn.scenario;
        written.cartridgeWrites = {trace::StepCellWrite{.step = *step, .at = at, .bytes = bytes}};
        const trace::BattleCheck check = oracle.checkBattle(written);
        EXPECT_EQ(check.differences, "") << trace::describe(written) << ", written " << int{bytes.front()} << " at step "
                                         << *step;
        EXPECT_TRUE(check.cartridge.ended);
    }
}

// Terra casting while battle switch 65 calls for her event: the event is queued and then `tsb $11a4` sets
// the undodgeable bit in whatever the last record left (Cmd_02 battle/battle_main.asm:3660-3672); the
// spell's own record replaces the byte before anything reads it (InitCmdTarget :4150-4152, LoadMagicProp
// :6858-6868). The byte written 0 and 255 at that step changes nothing.
TEST_F(BattleWholeOracleTest, WhatTerrasMagicFindsInTheAttacksThirdFlagsReachesNothing) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        expectTheCellReachesNothing(oracle, content(), trace::BattleAim::TerrasMagicEvent,
                                    battle::kBattleEventTerraMagicScene, kAttackThirdFlags, {0x00}, {0xFF});
    });
}

// A script command's fourth byte ($B7) is set only by the attacks that have one, and every other attack's
// command carries the last one's into the graphics program's block (_c235d4 :8566-8569; ExecCmd does not
// reset it, :3096-3109). Terra's Magic sets none: the byte written 0 and 255 at that step changes nothing
// the battle program reads.
TEST_F(BattleWholeOracleTest, AScriptCommandsCarriedFourthByteReachesNothing) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        expectTheCellReachesNothing(oracle, content(), trace::BattleAim::TerrasMagicEvent,
                                    battle::kBattleEventTerraMagicScene, kScriptFourthByte, {0x00}, {0xFF});
    });
}

// Gau's event is made with the targets being made ($B8-$B9) as a step before left them (GauAppears
// :12010-12017 to _48c4 :12003-12006), and CreateAction copies them into the action's slot (:12960-12961).
// The port holds the word (BattleState::targetsBeingMade) and the event's action carries what it stored, and the
// comparison reads both at every wait: the pair written 65,535 on the cartridge's side alone at that step parts
// the two at the next wait, in the word and in the event's slot.
TEST_F(BattleWholeOracleTest, TheTargetsGausEventCopiesAreCompared) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        const trace::AimedBattle drawn =
            trace::drawAimedBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                           oracle.cartridge(), trace::BattleAim::GauTurnsUp);
        ASSERT_TRUE(drawn.reached);
        const trace::PortBattle port =
            trace::portBattle(drawn.scenario, content().text, content().monsterSprites, content().characterSheets);
        const std::optional<std::size_t> step = stepBeforeTheEventIsQueued(port, battle::kGauJoinsEvent);
        ASSERT_TRUE(step.has_value()) << "the port's battle queues no event " << int{battle::kGauJoinsEvent};
        EXPECT_EQ(oracle.checkBattle(drawn.scenario).differences, "") << trace::describe(drawn.scenario);
        trace::BattleScenario written = drawn.scenario;
        written.cartridgeWrites = {trace::StepCellWrite{.step = *step, .at = kTargetsBeingMade, .bytes = {0xFF, 0xFF}}};
        const std::string differences = oracle.checkBattle(written).differences;
        EXPECT_NE(differences.find("$7E:00B8 port"), std::string::npos) << differences;
        EXPECT_NE(differences.find("$7E:361E port"), std::string::npos) << differences;
    });
}

// A morph is laid on a won battle's first seated member: the meter `counter`, run down by kMorphSpeed on
// every time update, from a supply of kMorphSupply (MorphLaid, scenarios/battle/whole_battle.h).
constexpr std::uint16_t kMorphSpeed = 0x0100;
constexpr std::uint8_t kMorphSupply = 200;

// A drawn battle and its number among the sweep's draws, counted from 0.
struct DrawnBattle {
    int number = 0;
    trace::BattleScenario scenario;
};

// The first of the sweep's 100 drawn battles that the port wins away from the colosseum and that `suits`
// takes, or nothing when none of them is. With no `suits`, the first won battle.
std::optional<DrawnBattle> aWonBattle(
    const assets::IngestedContent& content, const assets::HiRomImage& cartridge,
    const std::function<bool(const trace::BattleScenario&)>& suits = [](const trace::BattleScenario&) { return true; }) {
    std::mt19937 rng{trace::kSweepSeed};
    for (int drawn = 0; drawn < 100; ++drawn) {
        const trace::BattleScenario scenario = trace::drawBattleScenario(rng, content.text, content.monsterSprites,
                                                                         *content.noDanceBackground, cartridge);
        const trace::PortBattle port = trace::portBattle(scenario, content.text, content.monsterSprites, content.characterSheets);
        if (port.result && std::holds_alternative<battle::BattleWon>(port.result->outcome) && !port.steps.empty() &&
            !port.steps.front().colosseum && suits(scenario)) {
            return DrawnBattle{.number = drawn, .scenario = scenario};
        }
    }
    return std::nullopt;
}

trace::BattleScenario morphed(trace::BattleScenario scenario, std::uint16_t counter,
                              const assets::IngestedContent& content) {
    const trace::PortBattle port = trace::portBattle(scenario, content.text, content.monsterSprites, content.characterSheets);
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        if (port.steps.front().at(slot).actor) {
            scenario.firstStep.morph = trace::MorphLaid{.member = slot, .counter = counter, .speed = kMorphSpeed};
            scenario.start.cells.party.morphSupply = kMorphSupply;
            return scenario;
        }
    }
    throw std::runtime_error("the battle seats no party member");
}

// `won` laid with the least meter still running as the wrap-up's wait begins, so that it runs out at the
// wait's first time update, or nothing when no meter of 1 to 255 time updates lasts that long. The search
// runs the port's battle for each meter. A time update comes no sooner than two frames after the last
// (UpdateBattleTime :2675-2681), so no meter it tries lasts to a wait that begins much past 510 frames of
// battle time.
std::optional<trace::BattleScenario> morphedToRunOutInTheWait(const trace::BattleScenario& won,
                                                              const assets::IngestedContent& content) {
    for (std::uint16_t updates = 1; updates < 0x100; ++updates) {
        trace::BattleScenario tried = morphed(won, static_cast<std::uint16_t>(updates * kMorphSpeed), content);
        const trace::PortBattle port = trace::portBattle(tried, content.text, content.monsterSprites, content.characterSheets);
        if (port.wrapUpWaitFrom && *port.wrapUpWaitFrom < port.morphed.size() && port.morphed[*port.wrapUpWaitFrom]) {
            return tried;
        }
    }
    return std::nullopt;
}

// The wrap-up keeps the Morph supply as the meter stands (_c24903 :12064, SaveMorphCounter :1762-1771) and
// then waits 32 frames with battle time running (:12076-12080, BtlGfx_01 btlgfx_main.asm:392-409); a meter
// that runs out in them saves the supply again by a meter of nothing (DecMorphCounter :2815-2829). The
// battle is the first of the sweep's draws that the port wins away from the colosseum and that a meter of
// the search lasts to the wait in, laid with the least such meter.
TEST_F(BattleWholeOracleTest, AMorphRunningOutInTheWrapUpsWaitLeavesTheSupplyAtNothing) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::optional<trace::BattleScenario> scenario;
    const std::optional<DrawnBattle> won =
        aWonBattle(content(), cartridge(), [&](const trace::BattleScenario& drawn) {
            scenario = morphedToRunOutInTheWait(drawn, content());
            return scenario.has_value();
        });
    ASSERT_TRUE(won.has_value()) << "none of the 100 drawn battles is won away from the colosseum with a wrap-up "
                                    "wait that a meter of 1 to 255 time updates lasts to";
    RecordProperty("draw", won->number);
    RecordProperty("meter", scenario->firstStep.morph->counter);
    const trace::PortBattle port = trace::portBattle(*scenario, content().text, content().monsterSprites, content().characterSheets);
    ASSERT_TRUE(port.wrapUpWaitFrom.has_value());
    const std::uint64_t waitEnd = *port.wrapUpWaitFrom + battle::kWrapUpWaitFrames;
    ASSERT_LT(waitEnd, port.morphed.size());
    EXPECT_FALSE(port.morphed[waitEnd]) << "the meter outlasted the wait";
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = oracle.checkBattle(*scenario);
        EXPECT_EQ(check.differences, "") << trace::describe(*scenario);
        EXPECT_EQ(check.cartridge.kept.cells.party.morphSupply, 0);
        ASSERT_TRUE(check.port.result.has_value());
        EXPECT_EQ(check.port.result->party.morphSupply, 0);
    });
}

// A morph's meter running out makes a Revert among the morphed battler's counterattacks with the targets
// being made ($B8-$B9) as the step left them (DecMorphCounter :2827-2829, CreateRetalAction to CreateAction's
// copy :12960-12961); the port's Revert takes the word as it stands (morph.cpp), and the comparison reads every
// slot at every wait, the top slot's bytes after the Revert ran and freed it among them. The pair written 65,535
// on the cartridge's side alone at the step the Revert is made in parts the two there.
TEST_F(BattleWholeOracleTest, TheTargetsAMorphsRevertCopiesAreCompared) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::optional<DrawnBattle> won = aWonBattle(content(), cartridge());
    ASSERT_TRUE(won.has_value()) << "none of the 100 drawn battles is won away from the colosseum";
    const trace::BattleScenario scenario = morphed(won->scenario, 4 * kMorphSpeed, content());
    const trace::PortBattle port = trace::portBattle(scenario, content().text, content().monsterSprites, content().characterSheets);
    // The Revert is made and runs inside one loop step: the step before the first one that holds no morph.
    std::optional<std::size_t> step;
    for (std::size_t at = 1; at < port.steps.size() && !step; ++at) {
        if (port.steps[at - 1].morphedBattler && !port.steps[at].morphedBattler) {
            step = at - 1;
        }
    }
    ASSERT_TRUE(step.has_value()) << "the port's battle runs the meter out in no step";
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        EXPECT_EQ(oracle.checkBattle(scenario).differences, "") << trace::describe(scenario);
        trace::BattleScenario written = scenario;
        written.cartridgeWrites = {trace::StepCellWrite{.step = *step, .at = kTargetsBeingMade, .bytes = {0xFF, 0xFF}}};
        const std::string differences = oracle.checkBattle(written).differences;
        EXPECT_NE(differences.find("$7E:361E port"), std::string::npos) << differences << " at step " << *step;
    });
}

// A battle of the sweep's draws aimed at a final stage scrolled on whose next stage seats nobody in a party
// slot: the port's first step of that stage, the slots empty there, and whether the first step's refresh
// ends on one of them. The refresh's last slot leaves its own sums in $11A0-$11DE (UpdateEquip :2301-2348):
// a seated member's, or an empty slot's, summed from the bytes below the first character record.
struct EmptySlotAtALaterStage {
    trace::BattleScenario scenario;
    std::size_t firstStep = 0;
    std::vector<int> empty;
    bool refreshEndsOnAnEmptySlot = false;
};

// Which of those battles a proof takes: those whose first step's refresh ends on a seated member, or every
// one whose first step's refresh takes an empty slot, wherever it ends.
enum class RefreshEnds { OnASeatedMember, AnyWay };

// How many of the sweep's draws a case looks through for the battle it takes.
constexpr int kDrawsLookedThrough = 400;

// The sweep's 100 battles (DrawnBattlesAreThePorts), or `draws` of its draws.
std::vector<EmptySlotAtALaterStage> battlesWithAnEmptySlotAtALaterStage(const assets::IngestedContent& content,
                                                                        const assets::HiRomImage& cartridge,
                                                                        RefreshEnds ends = RefreshEnds::OnASeatedMember,
                                                                        int draws = kDrawnBattles) {
    std::vector<EmptySlotAtALaterStage> found;
    std::mt19937 rng{trace::kSweepSeed};
    for (int drawn = 0; drawn < draws; ++drawn) {
        const trace::AimedBattle battle = trace::drawBattle(rng, content.text, content.monsterSprites,
                                                            *content.noDanceBackground, cartridge);
        if (battle.aim != trace::BattleAim::FinalStageScrolledOn || !battle.reached) {
            continue;
        }
        const trace::PortBattle port = trace::portBattle(battle.scenario, content.text, content.monsterSprites, content.characterSheets);
        for (std::size_t step = 0; step < port.steps.size(); ++step) {
            const battle::BattleState& state = port.steps[step];
            if (state.formation == state.startingFormation) {
                continue;
            }
            EmptySlotAtALaterStage later{.scenario = battle.scenario, .firstStep = step, .empty = {}};
            for (int position = 0; position < battle::kPartySlots; ++position) {
                if (!state.at(battle::BattlerSlot::character(position)).actor) {
                    later.empty.push_back(position);
                }
            }
            // The last slot the refresh takes is the lowest whose flag is set (UpdateCharProp :5597-5631).
            std::optional<int> last;
            for (int position = battle::kPartySlots - 1; position >= 0; --position) {
                if (state.equipmentChangeFlags[static_cast<std::size_t>(position)] != 0) {
                    last = position;
                }
            }
            later.refreshEndsOnAnEmptySlot = last && !state.at(battle::BattlerSlot::character(*last)).actor;
            const bool refreshesAnEmptySlot = std::any_of(later.empty.begin(), later.empty.end(), [&](int position) {
                return state.equipmentChangeFlags[static_cast<std::size_t>(position)] != 0;
            });
            const bool taken = ends == RefreshEnds::AnyWay ? refreshesAnEmptySlot
                                                           : last && !later.refreshEndsOnAnEmptySlot;
            if (!later.empty.empty() && taken && step + 1 < port.steps.size()) {
                found.push_back(std::move(later));
            }
            break;
        }
    }
    return found;
}

// The cells UpdateEquipBattle writes a party slot's stats into, at twice the slot (:6752-6764, :6810): the
// vigor, the speed, the stamina, the magic power, and the defense and magic defense.
constexpr std::uint32_t kSlotVigor = 0x7E3B2C;
constexpr std::uint32_t kSlotSpeed = 0x7E3B19;
constexpr std::uint32_t kSlotStamina = 0x7E3B40;
constexpr std::uint32_t kSlotMagicPower = 0x7E3B41;
constexpr std::uint32_t kSlotDefense = 0x7E3BB8;
constexpr std::uint32_t kSlotMagicDefense = 0x7E3BB9;
constexpr std::uint32_t kGenjiGloveBytes = 0x7E2E6E;
constexpr std::uint32_t kPartyCommandMenus = 0x7E202E;
constexpr std::uint32_t kCommandMenuBytes = 12;
// The start's fill (InitBattle :6061-6067).
constexpr std::uint8_t kFillByte = 0xFF;
// The last attack's attacker stat and level, and the byte whose bit 0 is its physical flag, which a refresh
// leaves as its slot's sums (UpdateEquip :2301-2339, CalcEquipEffect :2611-2641).
constexpr std::uint32_t kLastAttackStat = 0x7E11AE;
constexpr std::uint32_t kLastAttackLevel = 0x7E11AF;
constexpr std::uint32_t kAttackFirstFlags = 0x7E11A2;
constexpr std::uint8_t kPhysicalHitBit = 0x01;

constexpr std::uint32_t kPartyWeaponHands = 0x7E2B86;
constexpr std::uint32_t kPartyShieldHands = 0x7E2B9A;
constexpr std::uint32_t kHandRecordBytes = 5;

// --- an empty slot's refresh at a later final stage --------------------------------------------------------
//
// At a final-battle stage after the first an empty slot's flag stands at the fill's $FF, and the stage's first
// loop step refreshes it (UpdateCharProp :5597-5631): it stores the slot's hands and first status byte through
// the fill's record offset, into the record past the records (:5610-5620), and refreshes through the slot's
// record index, none, from the record below the first, which the loop's frame holds (UpdateEquip :2295-2362).
// Each case runs every battle of the sweep's draws whose first step at a later stage refreshes an empty slot,
// on both sides to its end, and reads what the listing says the refresh leaves at the step after it, in the
// port's state and in the cartridge's cells — three ways.

// Each such battle checked whole, with `read` given the check, the step the refresh runs at and the empty
// slots it refreshes, the lowest last (:5597, :5629-5630). With `endingOnAnEmptySlot`, only the battles whose
// refresh ends on one, which the sweep's 100 battles may not hold: kDrawsLookedThrough of its draws are looked
// through for them.
void forEachRefreshOfAnEmptySlot(
    DamageOracle& oracle, const assets::IngestedContent& content,
    const std::function<void(const trace::BattleCheck&, std::size_t, const std::vector<int>&)>& read,
    bool endingOnAnEmptySlot = false) {
    const std::vector<EmptySlotAtALaterStage> battles = battlesWithAnEmptySlotAtALaterStage(
        content, oracle.cartridge(), RefreshEnds::AnyWay, endingOnAnEmptySlot ? kDrawsLookedThrough : kDrawnBattles);
    int refreshes = 0;
    for (const EmptySlotAtALaterStage& battle : battles) {
        if (endingOnAnEmptySlot && !battle.refreshEndsOnAnEmptySlot) {
            continue;
        }
        const trace::BattleCheck check = oracle.checkBattle(battle.scenario);
        EXPECT_EQ(check.differences, "") << trace::describe(battle.scenario);
        EXPECT_TRUE(check.cartridge.ended);
        ASSERT_LT(battle.firstStep + 1, check.port.steps.size());
        ASSERT_LT(battle.firstStep + 1, check.cartridge.steps.size());
        const battle::BattleState& before = check.port.steps[battle.firstStep];
        std::vector<int> refreshed;
        for (const int position : battle.empty) {
            if (before.equipmentChangeFlags[static_cast<std::size_t>(position)] != 0) {
                refreshed.push_back(position);
            }
        }
        std::sort(refreshed.begin(), refreshed.end());
        read(check, battle.firstStep, refreshed);
        ++refreshes;
    }
    EXPECT_GT(refreshes, 0) << "no battle of " << (endingOnAnEmptySlot ? kDrawsLookedThrough : kDrawnBattles)
                            << " the sweep draws refreshes an empty slot at a later final stage"
                            << (endingOnAnEmptySlot ? ", ending on it" : "");
}

// The record below the first as a loop step's refresh reads it: the bytes the loop's frame holds there
// (battle::recordBelowTheFirstAtALoopStep(), each measured on the real machine) and its weapon past the records.
game::CharacterRecord recordBelowTheFirstAtALoopStep(const battle::BattleState& state) {
    const battle::RecordBelowTheFirst below =
        battle::recordBelowTheFirstAtALoopStep(state.actorLeftBelowTheRecords, state.partyZLevel, state.version);
    game::CharacterRecord record = battle::zeroedRecord();
    record.actor = static_cast<CharacterPropId>(below.actor);
    record.vigor = below.vigor;
    record.speed = below.speed;
    record.stamina = below.stamina;
    record.magicPower = below.magicPower;
    record.status.bytes[0] = below.status1;
    record.weapon = state.pastTheRecords.weaponBelowTheFirst;
    record.shield = below.shield;
    record.helmet = below.helmet;
    record.armor = below.armor;
    record.relic1 = below.relic1;
    record.relic2 = below.relic2;
    return record;
}

// The record below the first's sums, as UpdateEquip works them out for the actor it reads.
battle::DerivedStats sumsBelowTheFirst(const battle::BattleState& state) {
    const game::CharacterRecord below = recordBelowTheFirstAtALoopStep(state);
    return battle::deriveEquipment(below, state.characterProperties[static_cast<std::size_t>(below.actor)]);
}

// A cell of the cartridge's step, at twice the slot from `at`.
std::uint8_t slotCell(const trace::CartridgeStep& step, std::uint32_t at, int position) {
    return step.cells[at + 2u * static_cast<std::uint32_t>(position) - cartridge::cells::kWorkRam];
}

std::uint8_t cellOf(const trace::CartridgeStep& step, std::uint32_t at) { return step.cells[at - cartridge::cells::kWorkRam]; }

// The slot's stats are the record below the first's sums: the vigor doubled up to 255, the speed, the stamina,
// the magic power, the defense and the magic defense (UpdateEquipBattle :6752-6764, :6810).
TEST_F(BattleWholeOracleTest, AnEmptySlotsRefreshGivesItTheRecordBelowTheFirstsSums) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        forEachRefreshOfAnEmptySlot(oracle, content(), [](const trace::BattleCheck& check, std::size_t step,
                                                          const std::vector<int>& refreshed) {
            const battle::DerivedStats sums = sumsBelowTheFirst(check.port.steps[step]);
            const auto vigor = static_cast<std::uint8_t>(std::min(0xFF, 2 * sums.vigor));
            for (const int position : refreshed) {
                SCOPED_TRACE(position);
                const battle::Battler& port = check.port.steps[step + 1].at(battle::BattlerSlot::character(position));
                const trace::CartridgeStep& cartridge = check.cartridge.steps[step + 1];
                EXPECT_EQ(port.vigor, vigor);
                EXPECT_EQ(slotCell(cartridge, kSlotVigor, position), vigor);
                EXPECT_EQ(port.speed, sums.speed);
                EXPECT_EQ(slotCell(cartridge, kSlotSpeed, position), sums.speed);
                EXPECT_EQ(port.stamina, sums.stamina);
                EXPECT_EQ(slotCell(cartridge, kSlotStamina, position), sums.stamina);
                EXPECT_EQ(port.magicPower, sums.magicPower);
                EXPECT_EQ(slotCell(cartridge, kSlotMagicPower, position), sums.magicPower);
                EXPECT_EQ(port.defense, sums.defense);
                EXPECT_EQ(slotCell(cartridge, kSlotDefense, position), sums.defense);
                EXPECT_EQ(port.magicDefense, sums.magicDefense);
                EXPECT_EQ(slotCell(cartridge, kSlotMagicDefense, position), sums.magicDefense);
            }
        });
    });
}

// The slot's four command rows are the start's fill before the refresh and after it: UpdateCmdList skips a row
// whose command byte has bit 7 and rotates the carry it set back into the row's second byte (:13581-13584,
// :13610-13611). Its Genji Glove byte is the fill's $FF before, and after it the Genji Glove bit of the record
// below the first's relic effects, none for items $15 and $01 (UpdateEquipBattle :6749-6751).
TEST_F(BattleWholeOracleTest, AnEmptySlotsRefreshLeavesItsRowsTheFillsAndWritesItsGenjiGloveByte) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        forEachRefreshOfAnEmptySlot(oracle, content(), [](const trace::BattleCheck& check, std::size_t step,
                                                          const std::vector<int>& refreshed) {
            for (const int position : refreshed) {
                SCOPED_TRACE(position);
                const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
                for (const std::size_t at : {step, step + 1}) {
                    for (const battle::MenuCommand& row : check.port.steps[at].at(slot).commands) {
                        EXPECT_EQ(row.command, BattleCommandId::NONE) << "step " << at;
                        EXPECT_FALSE(row.usable) << "step " << at;
                        EXPECT_EQ(row.targeting.bits, kFillByte) << "step " << at;
                    }
                    const std::uint32_t menu = kPartyCommandMenus + static_cast<std::uint32_t>(position) * kCommandMenuBytes;
                    for (std::uint32_t cell = menu; cell < menu + kCommandMenuBytes; ++cell) {
                        EXPECT_EQ(cellOf(check.cartridge.steps[at], cell), kFillByte) << "step " << at;
                    }
                }
                const std::uint32_t genjiGlove = kGenjiGloveBytes + static_cast<std::uint32_t>(position);
                EXPECT_TRUE(check.port.steps[step].at(slot).mayHoldTwoWeapons);
                EXPECT_EQ(cellOf(check.cartridge.steps[step], genjiGlove), kFillByte);
                EXPECT_FALSE(check.port.steps[step + 1].at(slot).mayHoldTwoWeapons);
                EXPECT_EQ(cellOf(check.cartridge.steps[step + 1], genjiGlove), 0x00);
            }
        });
    });
}

// The refresh stores each empty slot's weapon hand and shield hand items and its first status byte through the
// fill's record offset $FFFF, into the record past the records ($7F:161E, $7F:161F, $7F:1613, :5610-5620): the
// lowest empty slot's, which is refreshed last.
TEST_F(BattleWholeOracleTest, AnEmptySlotsRefreshStoresItsHandsAndStatusInTheRecordPastTheRecords) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        forEachRefreshOfAnEmptySlot(oracle, content(), [](const trace::BattleCheck& check, std::size_t step,
                                                          const std::vector<int>& refreshed) {
            ASSERT_FALSE(refreshed.empty());
            const auto last = static_cast<std::size_t>(refreshed.front());
            const battle::BattleState& before = check.port.steps[step];
            const ItemId weapon = before.inventory.weaponHands[last].item;
            const ItemId shield = before.inventory.shieldHands[last].item;
            const std::uint8_t status = before.at(battle::BattlerSlot::character(refreshed.front())).status.bytes[0];
            for (const game::CharacterRecord& stored : {check.port.steps[step + 1].pastTheRecords.recordForNoRecord,
                                                        check.cartridge.steps[step + 1].pastTheRecords.recordForNoRecord}) {
                EXPECT_EQ(stored.weapon, weapon);
                EXPECT_EQ(stored.shield, shield);
                EXPECT_EQ(stored.status.bytes[0], status);
            }
            const trace::CartridgeStep& cartridge = check.cartridge.steps[step];
            EXPECT_EQ(cellOf(cartridge, kPartyWeaponHands + static_cast<std::uint32_t>(last) * kHandRecordBytes),
                      static_cast<std::uint8_t>(weapon));
            EXPECT_EQ(cellOf(cartridge, kPartyShieldHands + static_cast<std::uint32_t>(last) * kHandRecordBytes),
                      static_cast<std::uint8_t>(shield));
        });
    });
}

// The high bytes CheckHPBoost puts over a maximum's top two bits (:2456-2472): $80 for +50%, $40 for +25%,
// $C0 for +12.5%, 0 for none.
std::uint8_t boostBits(MaxBoost boost) {
    switch (boost) {
    case MaxBoost::Plus50Percent:
        return 0x80;
    case MaxBoost::Plus25Percent:
        return 0x40;
    case MaxBoost::Plus12Point5Percent:
        return 0xC0;
    case MaxBoost::None:
        break;
    }
    return 0x00;
}

// The refresh rewrites the record below the first's maxima's high bytes, which its sixteen-bit index carries into
// bank $7F ($7F:15E7, $7F:15EB): the low six bits kept and the top two the boost its relics give (:2349-2362).
TEST_F(BattleWholeOracleTest, AnEmptySlotsRefreshWritesTheBoostsBelowTheFirstInBank7F) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        forEachRefreshOfAnEmptySlot(oracle, content(), [](const trace::BattleCheck& check, std::size_t step,
                                                          const std::vector<int>&) {
            constexpr std::uint8_t kKeptBits = 0x3F;
            const battle::BattleState& before = check.port.steps[step];
            const battle::DerivedStats sums = sumsBelowTheFirst(before);
            const auto hp = static_cast<std::uint8_t>((before.pastTheRecords.maxHpHighByteBelowTheFirst & kKeptBits) |
                                                      boostBits(sums.hpBoost));
            const auto mp = static_cast<std::uint8_t>((before.pastTheRecords.maxMpHighByteBelowTheFirst & kKeptBits) |
                                                      boostBits(sums.mpBoost));
            for (const battle::PastTheRecords& after : {check.port.steps[step + 1].pastTheRecords,
                                                        check.cartridge.steps[step + 1].pastTheRecords}) {
                EXPECT_EQ(after.maxHpHighByteBelowTheFirst, hp);
                EXPECT_EQ(after.maxMpHighByteBelowTheFirst, mp);
            }
        });
    });
}

// A refresh that ends on an empty slot leaves that slot's sums in the block it sums into: the record below the
// first's shield hand's hit rate as the last attack's level, its weapon hand's as the last attack's stat (an item
// of the weapon type gives its hit rate, anything else nothing, CalcEquipEffect :2546-2573, :2611-2641), and its
// stamina's bit 0 as the last attack's physical flag (UpdateEquip :2334-2339).
TEST_F(BattleWholeOracleTest, ARefreshEndingOnAnEmptySlotLeavesItsSumsAsTheLastAttack) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        forEachRefreshOfAnEmptySlot(
            oracle, content(),
            [](const trace::BattleCheck& check, std::size_t step, const std::vector<int>&) {
                const game::CharacterRecord below = recordBelowTheFirstAtALoopStep(check.port.steps[step]);
                const auto handsHitRate = [](ItemId item) {
                    const ItemProperties& properties = getItemProperties(item);
                    return properties.typeAndUsage.type() == ItemType::WEAPON ? properties.hitRateOrDefense
                                                                               : std::uint8_t{0};
                };
                const std::uint8_t level = handsHitRate(below.shield);
                const std::uint8_t stat = handsHitRate(below.weapon);
                const bool physical = (sumsBelowTheFirst(check.port.steps[step]).stamina & kPhysicalHitBit) != 0;
                const battle::BattleState& port = check.port.steps[step + 1];
                const trace::CartridgeStep& cartridge = check.cartridge.steps[step + 1];
                EXPECT_EQ(port.lastAttackLevel, level);
                EXPECT_EQ(cellOf(cartridge, kLastAttackLevel), level);
                EXPECT_EQ(port.lastAttackStat, stat);
                EXPECT_EQ(cellOf(cartridge, kLastAttackStat), stat);
                EXPECT_EQ(port.lastAttackPhysical, physical);
                EXPECT_EQ((cellOf(cartridge, kAttackFirstFlags) & kPhysicalHitBit) != 0, physical);
            },
            true);
    });
}

// The last record's targeting, which a record made for no item carries (LoadItemProp :13987-14000).
constexpr std::uint32_t kLastRecordTargeting = 0x7E2E74;

// A colosseum match won by a fighter holding nothing in either hand, the three other slots empty and nothing
// in the inventory, for no prize: the first such battle the sweep's draws make, when the port wins it with the
// fighter's hands and the inventory emptied and the prize taken away.
std::optional<DrawnBattle> anEmptyHandedColosseumWin(const assets::IngestedContent& content,
                                                     const assets::HiRomImage& cartridge) {
    std::mt19937 rng{trace::kSweepSeed};
    for (int drawn = 0; drawn < kDrawsLookedThrough; ++drawn) {
        trace::BattleScenario scenario = trace::drawBattleScenario(rng, content.text, content.monsterSprites,
                                                                   *content.noDanceBackground, cartridge);
        if (!scenario.start.start.colosseum) {
            continue;
        }
        scenario.start.start.colosseum->prize = ItemId::EMPTY;
        game::Party& party = scenario.start.cells.party;
        for (game::CharacterRecord& record : party.characters) {
            if (record.actor == scenario.start.start.colosseum->fighter) {
                record.weapon = ItemId::EMPTY;
                record.shield = ItemId::EMPTY;
            }
        }
        party.inventory.fill(game::InventorySlot{});
        const trace::PortBattle port = trace::portBattle(scenario, content.text, content.monsterSprites, content.characterSheets);
        if (port.result && std::holds_alternative<battle::BattleWon>(port.result->outcome)) {
            return DrawnBattle{.number = drawn, .scenario = scenario};
        }
    }
    return std::nullopt;
}

// InitInventory makes an empty party slot's hands through its record offset, the fill's $FFFF, from the record
// past the party's records (:13918-13934). With nothing held and nothing in the inventory, the last record made
// for an item is the weapon hand of the empty slot nearest the fighter, and every record made for no item after
// it carries its targeting, the record for a prize of nothing among them (WinBattle :15300-15306). The record
// past the records holds a Mithril Knife here; the port, the item's own targeting and the cartridge agree on the
// targeting the start leaves, and the match, won, agrees whole.
TEST_F(BattleWholeOracleTest, AColosseumWinForNoPrizeCarriesTheEmptySlotsHandsTargeting) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::optional<DrawnBattle> won = anEmptyHandedColosseumWin(content(), cartridge());
    ASSERT_TRUE(won.has_value()) << "none of " << kDrawsLookedThrough
                                 << " drawn battles is a colosseum match the port wins with nothing held";
    RecordProperty("draw", won->number);
    game::CharacterRecord& past = won->scenario.start.start.pastTheRecords.recordForNoRecord;
    past.weapon = ItemId::MITHRILKNIFE;
    past.shield = ItemId::EMPTY;
    const std::uint8_t knife = getItemProperties(ItemId::MITHRILKNIFE).targeting.bits;
    const trace::PortBattle port = trace::portBattle(won->scenario, content().text, content().monsterSprites, content().characterSheets);
    ASSERT_TRUE(port.closed.has_value());
    ASSERT_FALSE(port.steps.empty());
    ASSERT_TRUE(port.steps.front().inventory.lastRecordTargeting.has_value());
    EXPECT_EQ(port.steps.front().inventory.lastRecordTargeting->bits, knife);
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = oracle.checkBattle(won->scenario);
        EXPECT_EQ(check.differences, "") << trace::describe(won->scenario);
        EXPECT_TRUE(check.cartridge.ended);
        ASSERT_FALSE(check.cartridge.steps.empty());
        EXPECT_EQ(check.cartridge.steps.front().cells[kLastRecordTargeting - cartridge::cells::kWorkRam], knife);
    });
}

// An empty party slot's two hand records are made from the shield and weapon of the record past the party's
// records (InitInventory :13918-13934, through the fill's $FFFF record offset). The first of the sweep's draws
// away from the final battle that seats nobody in a slot, with a Mithril Knife and a Buckler there: the port's
// records, the items' own and the cartridge's agree at the first step, and the battle agrees whole to its end.
TEST_F(BattleWholeOracleTest, AnEmptySlotsHandRecordsAreTheRecordPastTheRecordsItems) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        std::optional<trace::BattleScenario> taken;
        std::optional<int> empty;
        for (int drawn = 0; drawn < kDrawsLookedThrough && !taken; ++drawn) {
            const trace::BattleScenario scenario =
                trace::drawBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                          oracle.cartridge());
            const trace::PortBattle port = trace::portBattle(scenario, content().text, content().monsterSprites, content().characterSheets);
            if (port.steps.empty() || port.steps.front().finalBattleChain) {
                continue;
            }
            for (int position = 0; position < battle::kPartySlots && !empty; ++position) {
                if (!port.steps.front().at(battle::BattlerSlot::character(position)).actor) {
                    empty = position;
                    taken = scenario;
                    RecordProperty("draw", drawn);
                }
            }
        }
        ASSERT_TRUE(taken.has_value()) << "no drawn battle away from the final battle seats nobody in a slot";
        trace::BattleScenario written = *taken;
        game::CharacterRecord& past = written.start.start.pastTheRecords.recordForNoRecord;
        past.weapon = ItemId::MITHRILKNIFE;
        past.shield = ItemId::BUCKLER;
        const trace::PortBattle port = trace::portBattle(written, content().text, content().monsterSprites, content().characterSheets);
        ASSERT_FALSE(port.steps.empty());
        const auto position = static_cast<std::size_t>(*empty);
        EXPECT_EQ(port.steps.front().inventory.weaponHands[position].item, ItemId::MITHRILKNIFE);
        EXPECT_EQ(port.steps.front().inventory.shieldHands[position].item, ItemId::BUCKLER);
        const trace::BattleCheck check = oracle.checkBattle(written);
        EXPECT_EQ(check.differences, "") << trace::describe(written);
        EXPECT_TRUE(check.cartridge.ended);
        ASSERT_FALSE(check.cartridge.steps.empty());
        const auto place = static_cast<std::uint32_t>(*empty) * kHandRecordBytes;
        const trace::BattleCells& first = check.cartridge.steps.front().cells;
        EXPECT_EQ(first[kPartyWeaponHands + place - cartridge::cells::kWorkRam], static_cast<std::uint8_t>(ItemId::MITHRILKNIFE));
        EXPECT_EQ(first[kPartyShieldHands + place - cartridge::cells::kWorkRam], static_cast<std::uint8_t>(ItemId::BUCKLER));
    });
}

// --- whole battles by hand --------------------------------------------------------------------------
//
// Each case below takes the first of the sweep's draws whose port battle reaches what it is about, runs it
// on both sides to its end, and reads what the listing says it holds at the step it happens: on the
// cartridge's cells and in the port's state.

namespace cells = cartridge::cells;

// The sweep's draw `draw`, counted from 0.
trace::BattleScenario theDraw(int draw, const assets::IngestedContent& content, const assets::HiRomImage& cartridge) {
    std::mt19937 rng{trace::kSweepSeed};
    trace::BattleScenario scenario;
    for (int drawn = 0; drawn <= draw; ++drawn) {
        scenario = trace::drawBattleScenario(rng, content.text, content.monsterSprites, *content.noDanceBackground,
                                             cartridge);
    }
    return scenario;
}

// The sweep's seed's battle aimed at `aim` numbered `aimed`, counted from 0: each drawn by drawAimedBattleScenario()
// from the one generator in turn. Fails the case when that battle missed its aim.
trace::BattleScenario theAimedDraw(trace::BattleAim aim, int aimed, const assets::IngestedContent& content,
                                   const assets::HiRomImage& cartridge) {
    std::mt19937 rng{trace::kSweepSeed};
    trace::AimedBattle drawn;
    for (int count = 0; count <= aimed; ++count) {
        drawn = trace::drawAimedBattleScenario(rng, content.text, content.monsterSprites, *content.noDanceBackground,
                                               cartridge, aim);
    }
    EXPECT_TRUE(drawn.reached) << "the battle aimed at " << trace::aimName(aim) << " numbered " << aimed << " missed it";
    return drawn.scenario;
}

std::uint8_t cellAt(const trace::CartridgeStep& step, std::uint32_t cell) { return step.cells[cell - cartridge::cells::kWorkRam]; }

std::uint16_t wordAt(const trace::CartridgeStep& step, std::uint32_t cell) {
    return static_cast<std::uint16_t>(cellAt(step, cell) | cellAt(step, cell + 1) << 8);
}

// A battler's cells are a word apart (battler index × 2).
std::uint32_t battlerCell(std::uint32_t table, battle::BattlerSlot slot) {
    return table + 2u * static_cast<std::uint32_t>(slot.index());
}

// A battler's bit in a battler mask's word: a party slot's in the low byte, a monster slot's in the high.
std::uint16_t battlerBit(battle::BattlerSlot slot) {
    return static_cast<std::uint16_t>(slot.isCharacter() ? 1u << slot.index() : 0x100u << (slot.index() - battle::kPartySlots));
}

// An action slot of the battle's one list: $FF, none.
constexpr std::uint8_t kNoActionSlot = 0xFF;
// The command and attack an action slot holds, a word a slot (CreateAction :12944-12964).
std::uint8_t commandIn(const trace::CartridgeStep& step, std::uint8_t slot) {
    return cellAt(step, cartridge::cells::kActionCommand + 2u * slot);
}
std::uint8_t attackIn(const trace::CartridgeStep& step, std::uint8_t slot) {
    return cellAt(step, cartridge::cells::kActionCommand + 2u * slot + 1);
}
// $3AA0,x bit 5: the battler's action is queued (SetFlag0 :2744-2748).
constexpr std::uint8_t kActionQueuedBit = 0x20;
// The command an AI's turn is queued with (:504), and a battle event's (:12005).
constexpr std::uint8_t kAiTurnCommand = 0x1F;
constexpr std::uint8_t kBattleEventCommand = 0x23;
// CheckBattleEnd's flag for a battle the field's countdown ended (:11900-11903): bit 5 of battle switch
// byte $3EBC, from $1DD1's bit 5.
constexpr std::uint32_t kBattleEndSwitches = 0x7E3EBC;
constexpr std::uint8_t kTimerExpiredBit = 0x20;
// The sweep's draws each case below takes, found by running the port over the draws in order.
constexpr int kMonsterTurnDraw = 2;
constexpr int kCounterattackDraw = 0;
constexpr int kBerserkDraw = 0;
constexpr int kCondemnedDraw = 323;
constexpr int kFledDraw = 312;
constexpr int kCountdownDraw = 2;
constexpr int kGauDraw = 3;
constexpr int kFinalStageDraw = 7;
// No plain draw lays a morph whose meter runs out: the case takes the sweep's seed's battles aimed at one, counted
// from 0 (theAimedDraw()).
constexpr int kMorphTimerRevertAimedDraw = 102;
constexpr int kEscapeJobDraw = 1;

// A battle the port and the cartridge run alike to its end.
trace::BattleCheck checkedWhole(DamageOracle& oracle, const trace::BattleScenario& scenario) {
    trace::BattleCheck check = oracle.checkBattle(scenario);
    EXPECT_EQ(check.differences, "") << trace::describe(scenario);
    EXPECT_TRUE(check.cartridge.ended);
    EXPECT_EQ(check.cartridge.steps.size(), check.port.steps.size());
    return check;
}

// The first step whose port state `holds`, or nothing.
std::optional<std::size_t> firstStepWhere(const trace::PortBattle& port,
                                          const std::function<bool(const battle::BattleState&)>& holds) {
    for (std::size_t step = 0; step < port.steps.size(); ++step) {
        if (holds(port.steps[step])) {
            return step;
        }
    }
    return std::nullopt;
}

// A monster's turn: its gauge full, the AI's turn is made its first action and queued (:504, :2741-2748):
// at the first step a monster's action waits, $3AA0,x bit 5 is set and its first action ($32CC,x) is an
// AI's turn, command $1F.
TEST_F(BattleWholeOracleTest, AMonstersTurnIsQueuedAsItsAisTurn) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = checkedWhole(oracle, theDraw(kMonsterTurnDraw, content(), oracle.cartridge()));
        std::optional<battle::BattlerSlot> monster;
        const std::optional<std::size_t> step = firstStepWhere(check.port, [&](const battle::BattleState& state) {
            for (int position = 0; position < battle::kMonsterSlots && !monster; ++position) {
                if (state.at(battle::BattlerSlot::monster(position)).actionQueued) {
                    monster = battle::BattlerSlot::monster(position);
                }
            }
            return monster.has_value();
        });
        ASSERT_TRUE(step.has_value()) << "no monster's action is queued in draw " << kMonsterTurnDraw;
        ASSERT_LT(*step, check.cartridge.steps.size());
        const trace::CartridgeStep& theirs = check.cartridge.steps[*step];
        const battle::Battler& ours = check.port.steps[*step].at(*monster);
        EXPECT_NE(cellAt(theirs, battlerCell(cartridge::cells::kOnTheField, *monster)) & kActionQueuedBit, 0);
        const std::uint8_t first = cellAt(theirs, battlerCell(cartridge::cells::kFirstAction, *monster));
        ASSERT_NE(first, kNoActionSlot);
        EXPECT_EQ(commandIn(theirs, first), kAiTurnCommand);
        ASSERT_FALSE(ours.actions.empty());
        EXPECT_TRUE(std::holds_alternative<battle::AiTurn>(ours.actions.front()));
    });
}

// A counterattack runs with $B1 bit 0 set (ExecRetal :12411-12414): at the first step the port holds one
// running, the cartridge's $B1 has the bit.
TEST_F(BattleWholeOracleTest, ACounterattackRunsWithItsFlagSet) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check =
            checkedWhole(oracle, theDraw(kCounterattackDraw, content(), oracle.cartridge()));
        const std::optional<std::size_t> step =
            firstStepWhere(check.port, [](const battle::BattleState& state) { return state.counterattackRunning; });
        ASSERT_TRUE(step.has_value()) << "no counterattack runs in draw " << kCounterattackDraw;
        ASSERT_LT(*step, check.cartridge.steps.size());
        EXPECT_NE(cellAt(check.cartridge.steps[*step], cartridge::cells::kRunningCell) & cartridge::cells::kCounterattackBit, 0);
        ASSERT_GT(*step, 0u);
        EXPECT_EQ(cellAt(check.cartridge.steps[*step - 1], cartridge::cells::kRunningCell) & cartridge::cells::kCounterattackBit, 0);
        EXPECT_FALSE(check.port.steps[*step - 1].counterattackRunning);
    });
}

// The commands a Berserk member may take (BerserkCmdTbl :757-760): Fight, Capture, Rage, Jump and Magitek;
// ChooseCmd clears every other (:697-706).
bool aBerserkCommand(std::uint8_t command) {
    using enum BattleCommandId;
    for (const BattleCommandId allowed : {FIGHT, CAPTURE, RAGE, JUMP, MAGITEK}) {
        if (command == static_cast<std::uint8_t>(allowed)) {
            return true;
        }
    }
    return false;
}

// A Berserk member chooses only among BerserkCmdTbl's commands: at every step where its first action waits,
// that action's command is one of them, on both sides.
TEST_F(BattleWholeOracleTest, ABerserkMembersActionsAreBerserkCommands) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleScenario scenario = theDraw(kBerserkDraw, content(), oracle.cartridge());
        const trace::BattleCheck check = checkedWhole(oracle, scenario);
        std::optional<battle::BattlerSlot> berserk;
        for (int position = 0; position < battle::kPartySlots && !berserk; ++position) {
            if (scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)].has(StatusId::BERSERK)) {
                berserk = battle::BattlerSlot::character(position);
            }
        }
        ASSERT_TRUE(berserk.has_value()) << "draw " << kBerserkDraw << " lays Berserk on no member";
        int chosen = 0;
        for (std::size_t step = 0; step < std::min(check.port.steps.size(), check.cartridge.steps.size()); ++step) {
            const battle::Battler& ours = check.port.steps[step].at(*berserk);
            const std::uint8_t first = cellAt(check.cartridge.steps[step], battlerCell(cartridge::cells::kFirstAction, *berserk));
            if (ours.actions.empty() || first == kNoActionSlot) {
                continue;
            }
            const auto* command = std::get_if<battle::CommandAction>(&ours.actions.front());
            ASSERT_NE(command, nullptr) << "step " << step;
            EXPECT_TRUE(aBerserkCommand(static_cast<std::uint8_t>(command->command))) << "step " << step;
            EXPECT_TRUE(aBerserkCommand(commandIn(check.cartridge.steps[step], first))) << "step " << step;
            ++chosen;
        }
        EXPECT_GT(chosen, 0) << "the Berserk member's action never waits at a step";
    });
}

// Whether a request is a script that shows `spell`.
bool showsSpell(const battle::BattleRequest& request, AttackId spell) {
    const auto* script = std::get_if<battle::RunBattleScript>(&request);
    return script != nullptr &&
           std::any_of(script->commands.begin(), script->commands.end(), [spell](const battle::BattleScriptCommand& command) {
               const auto* animation = std::get_if<battle::AttackAnimation>(&command);
               return animation != nullptr && animation->attack == spell;
           });
}

// A condemned count runs down by one on each of the battler's status timer turns while it is 2 or more, and
// on reaching 1 Doom is made an interrupting action with no caster (:14867-14874, CondemnDeath
// :15059-15062), which runs before the next step. At the last step the port's count stands at 2 the
// cartridge's $3B05,x is 2; at the next both are below 2; and the port's battle shows Doom after it.
TEST_F(BattleWholeOracleTest, ACondemnedCountRunningOutCastsDoom) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = checkedWhole(oracle, theDraw(kCondemnedDraw, content(), oracle.cartridge()));
        std::optional<battle::BattlerSlot> condemned;
        std::optional<std::size_t> step;
        for (std::size_t at = 1; at < check.port.steps.size() && !step; ++at) {
            for (std::size_t index = 0; index < check.port.steps[at].battlers.size(); ++index) {
                if (check.port.steps[at - 1].battlers[index].condemnedNumber == 2 &&
                    check.port.steps[at].battlers[index].condemnedNumber < 2) {
                    condemned = battle::BattlerSlot::fromIndex(static_cast<int>(index));
                    step = at;
                }
            }
        }
        ASSERT_TRUE(step.has_value()) << "no condemned count runs out in draw " << kCondemnedDraw;
        ASSERT_LT(*step, check.cartridge.steps.size());
        RecordProperty("step", static_cast<int>(*step));
        RecordProperty("battler", condemned->index());
        const std::uint32_t count = battlerCell(cartridge::cells::kCondemnedNumber, *condemned);
        EXPECT_EQ(cellAt(check.cartridge.steps[*step - 1], count), 2);
        EXPECT_LT(cellAt(check.cartridge.steps[*step], count), 2);
        EXPECT_EQ(cellAt(check.cartridge.steps[*step], count), check.port.steps[*step].at(*condemned).condemnedNumber);
        const auto from = check.port.requests.begin() + static_cast<std::ptrdiff_t>(check.port.stepRequests[*step - 1]);
        EXPECT_TRUE(std::any_of(from, check.port.requests.end(),
                                [](const battle::BattleRequest& request) { return showsSpell(request, AttackId::DOOM); }))
            << "the port shows no Doom after the count runs out";
    });
}

// The run buttons held until a member's escape succeeds: the escape marks the member in $3A38
// (:15137-15142), and the battle ends as the party has run. At the first step a member has escaped, the
// cartridge's $3A38 holds that member's bit; the port's battle ends with the party fled.
TEST_F(BattleWholeOracleTest, AFledBattleMarksTheMemberWhoEscaped) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleScenario scenario = theDraw(kFledDraw, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.model.runButtonsHeldFrom.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, scenario);
        const std::optional<std::size_t> step = firstStepWhere(
            check.port, [](const battle::BattleState& state) { return !state.partyJustEscaped.empty(); });
        ASSERT_TRUE(step.has_value()) << "no member escapes in draw " << kFledDraw;
        ASSERT_LT(*step, check.cartridge.steps.size());
        std::uint8_t escaped = 0;
        for (int position = 0; position < battle::kPartySlots; ++position) {
            if (check.port.steps[*step].partyJustEscaped.has(battle::BattlerSlot::character(position))) {
                escaped = static_cast<std::uint8_t>(escaped | battlerBit(battle::BattlerSlot::character(position)));
            }
        }
        EXPECT_EQ(cellAt(check.cartridge.steps[*step], cartridge::cells::kPartyJustEscaped), escaped);
        ASSERT_TRUE(check.port.result.has_value());
        const auto* ended = std::get_if<battle::BattleEnded>(&check.port.result->outcome);
        ASSERT_NE(ended, nullptr);
        EXPECT_EQ(ended->reason, battle::BattleEndReason::RanOutOfTime);
    });
}

// A morph's meter running out makes a Revert knowing only its command (DecMorphCounter :2827-2828), so its
// slot stores the attack byte the battle last made (CreateAction :12958-12959): in the sweep's seed's battle
// aimed at a morph timer's Revert numbered kMorphTimerRevertAimedDraw, the step whose meter runs out finds 6 the
// attack byte last made. The Revert's script asks for its animation with that byte ("animation 4 6"), and the
// battle agrees with the port to its end with every slot's attack byte and $3A7A-$3A7B compared.
TEST_F(BattleWholeOracleTest, AMorphTimersRevertCarriesTheAttackLastMade) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check =
            checkedWhole(oracle, theAimedDraw(trace::BattleAim::MorphTimerRevert, kMorphTimerRevertAimedDraw, content(),
                                              oracle.cartridge()));
        std::optional<std::size_t> step;
        for (std::size_t at = 0; at + 1 < check.port.steps.size() && !step; ++at) {
            const battle::BattleState& state = check.port.steps[at];
            if (state.morphedBattler && state.morphCounter < state.morphCounterSpeed &&
                !check.port.steps[at + 1].morphedBattler) {
                step = at;
            }
        }
        ASSERT_TRUE(step.has_value()) << "no morph's meter runs out in the battle aimed at it numbered "
                                      << kMorphTimerRevertAimedDraw;
        RecordProperty("step", static_cast<int>(*step));
        EXPECT_EQ(check.port.steps[*step].attackBeingMade, 6);
        EXPECT_EQ(cellAt(check.cartridge.steps[*step], cartridge::cells::kAttackBeingMade), 6);
        // The Revert the step after's run shows.
        const auto from = check.port.requests.begin() + static_cast<std::ptrdiff_t>(check.port.stepRequests[*step]);
        const auto to = *step + 1 < check.port.stepRequests.size()
                            ? check.port.requests.begin() + static_cast<std::ptrdiff_t>(check.port.stepRequests[*step + 1])
                            : check.port.requests.end();
        bool shown = false;
        for (auto request = from; request != to; ++request) {
            const auto* script = std::get_if<battle::RunBattleScript>(&*request);
            for (const battle::BattleScriptCommand& command : script ? script->commands : std::vector<battle::BattleScriptCommand>{}) {
                const auto* animation = std::get_if<battle::AttackAnimation>(&command);
                const auto* what = animation ? std::get_if<BattleCommandId>(&animation->what) : nullptr;
                if (what != nullptr && *what == BattleCommandId::REVERT) {
                    shown = true;
                    EXPECT_EQ(static_cast<std::uint8_t>(animation->attack), 6);
                }
            }
        }
        EXPECT_TRUE(shown) << "the port shows no Revert after the meter runs out";
    });
}

// The battle's own escape job makes the party's escape with its table offset in X (DecCounters :14886-14891,
// GlobalCounter_05 :15067-15076), and CreateImmediateAction stores it as the escape's attack byte (:12886):
// in the sweep's draw 1 the first slot written with the escape's command holds attack $0A, at step 2 on the
// cartridge, and the battle agrees with the port to its end with every slot's attack byte compared.
TEST_F(BattleWholeOracleTest, AnEscapeTheJobMakesStoresTheJobsOffset) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = checkedWhole(oracle, theDraw(kEscapeJobDraw, content(), oracle.cartridge()));
        std::optional<std::size_t> step;
        std::uint8_t slot = 0;
        for (std::size_t at = 1; at < check.cartridge.steps.size() && !step; ++at) {
            for (std::uint32_t s = 0; s < cartridge::cells::kActionSlots && !step; ++s) {
                const auto here = static_cast<std::uint8_t>(s);
                if (commandIn(check.cartridge.steps[at], here) == static_cast<std::uint8_t>(battle::kPartyEscapeCommand) &&
                    (commandIn(check.cartridge.steps[at - 1], here) != commandIn(check.cartridge.steps[at], here) ||
                     attackIn(check.cartridge.steps[at - 1], here) != attackIn(check.cartridge.steps[at], here))) {
                    step = at;
                    slot = here;
                }
            }
        }
        ASSERT_TRUE(step.has_value()) << "no escape is made in draw " << kEscapeJobDraw;
        RecordProperty("step", static_cast<int>(*step));
        RecordProperty("slot", int{slot});
        EXPECT_EQ(*step, 2u);
        EXPECT_EQ(attackIn(check.cartridge.steps[*step], slot), battle::kEscapeJobOffset);
        ASSERT_LT(*step, check.port.steps.size());
        EXPECT_EQ(check.port.steps[*step].attackBeingMade, cellAt(check.cartridge.steps[*step], cartridge::cells::kAttackBeingMade));
    });
}

// A battle the field's countdown has run out on ends at its first end check (CheckBattleEnd :11900-11904):
// the cartridge keeps the flag in battle switch byte $3EBC, bit 5, as the battle closes, and the port's
// battle ends with the timer expired.
TEST_F(BattleWholeOracleTest, ATimedOutEventBattleEndsOnTheCountdown) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = checkedWhole(oracle, theDraw(kCountdownDraw, content(), oracle.cartridge()));
        EXPECT_NE(check.cartridge.endCells[kBattleEndSwitches - cartridge::cells::kWorkRam] & kTimerExpiredBit, 0);
        ASSERT_TRUE(check.port.result.has_value());
        const auto* ended = std::get_if<battle::BattleEnded>(&check.port.result->outcome);
        ASSERT_NE(ended, nullptr);
        EXPECT_EQ(ended->reason, battle::BattleEndReason::TimerExpired);
    });
}

// Gau turning up on the Veldt (GauAppears :12010-12017): his bit in the battlers to join ($2F4E) and among
// the characters acting as enemies ($3A40), $3A46 bit 2, and battle event $1B made an interrupting action,
// command $23 with the event as its attack (:12003-12006).
TEST_F(BattleWholeOracleTest, GauTurningUpQueuesHisEvent) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = checkedWhole(oracle, theDraw(kGauDraw, content(), oracle.cartridge()));
        const std::optional<std::size_t> step =
            firstStepWhere(check.port, [](const battle::BattleState& state) { return state.gauJoining; });
        ASSERT_TRUE(step.has_value()) << "Gau does not turn up in draw " << kGauDraw;
        ASSERT_LT(*step, check.cartridge.steps.size());
        const trace::CartridgeStep& theirs = check.cartridge.steps[*step];
        const battle::BattleState& ours = check.port.steps[*step];
        std::uint16_t gau = 0;
        for (int position = 0; position < battle::kPartySlots; ++position) {
            if (ours.joiningAfterAction.has(battle::BattlerSlot::character(position))) {
                gau = battlerBit(battle::BattlerSlot::character(position));
            }
        }
        ASSERT_NE(gau, 0) << "the port joins no party slot";
        EXPECT_EQ(wordAt(theirs, cartridge::cells::kJoining) & gau, gau);
        EXPECT_EQ(wordAt(theirs, cartridge::cells::kEnemyCharacters) & gau, gau);
        EXPECT_NE(cellAt(theirs, cartridge::cells::kAimFlags) & cartridge::cells::kGauJoiningBit, 0);
        const std::uint8_t first = cellAt(theirs, cartridge::cells::kFirstImmediateAction);
        ASSERT_NE(first, kNoActionSlot);
        EXPECT_EQ(commandIn(theirs, first), kBattleEventCommand);
        EXPECT_EQ(attackIn(theirs, first), battle::kGauJoinsEvent);
        ASSERT_FALSE(ours.immediateActions.empty());
        const auto* event = std::get_if<battle::BattleEventAction>(&ours.immediateActions.front());
        ASSERT_NE(event, nullptr);
        EXPECT_EQ(event->event, battle::kGauJoinsEvent);
    });
}

// A stage of the final battle won and the next begun: the start runs again, seeding the random numbers
// with four times the play clock's low byte (InitBattle :6088-6090), and the background scrolls by
// $3EE1 (:6180-6193). At the next stage's first step, both sides hold its formation and the scroll, and
// every step after agrees.
TEST_F(BattleWholeOracleTest, AFinalStageScrollsOnToTheNext) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleCheck check = checkedWhole(oracle, theDraw(kFinalStageDraw, content(), oracle.cartridge()));
        const std::optional<std::size_t> step = firstStepWhere(
            check.port, [](const battle::BattleState& state) { return state.formation != state.startingFormation; });
        ASSERT_TRUE(step.has_value()) << "no next stage begins in draw " << kFinalStageDraw;
        ASSERT_LT(*step, check.cartridge.steps.size());
        const trace::CartridgeStep& theirs = check.cartridge.steps[*step];
        const battle::BattleState& ours = check.port.steps[*step];
        EXPECT_EQ(wordAt(theirs, cartridge::cells::kFormationCell), static_cast<std::uint16_t>(ours.formation));
        ASSERT_TRUE(ours.finalBattleScroll.has_value());
        EXPECT_EQ(cellAt(theirs, cartridge::cells::kFinalBattleScroll), *ours.finalBattleScroll);
        const bool scrolled = std::any_of(check.port.requests.begin(), check.port.requests.end(), [](const battle::BattleRequest& r) {
            return std::holds_alternative<battle::ScrollFinalBattleBackground>(r);
        });
        EXPECT_TRUE(scrolled);
    });
}

// The slots of the battle's one list in use, highest first: a slot whose next slot is not free
// (AddToQueue :12815-12826).
std::vector<std::uint8_t> slotsInUse(const trace::BattleCells& cells) {
    std::vector<std::uint8_t> used;
    for (std::uint32_t slot = cartridge::cells::kActionSlots; slot-- > 0;) {
        if (cells[cartridge::cells::kActionNext - cartridge::cells::kWorkRam + slot] != cartridge::cells::kFreeSlot) {
            used.push_back(static_cast<std::uint8_t>(slot));
        }
    }
    return used;
}

// Whether `used`, highest first, is the block a machine written from an empty list takes: 127 and down.
bool fromTheTopDown(const std::vector<std::uint8_t>& used) {
    for (std::size_t k = 0; k < used.size(); ++k) {
        if (used[k] != cartridge::cells::kActionSlots - 1 - k) {
            return false;
        }
    }
    return true;
}

// Whether `used`, highest first, is what the writer lays into a machine: slot 127 for the action holding the
// top place when `topHeld`, and the rest a block from 126 down.
bool writtenFromTheTop(const std::vector<std::uint8_t>& used, bool topHeld) {
    std::uint32_t expected = cartridge::cells::kActionSlots - (topHeld ? 1 : 2);
    for (std::size_t k = 0; k < used.size(); ++k, --expected) {
        if (used[k] != expected) {
            return false;
        }
    }
    return true;
}

// The battle's list as a battle leaves it mid-way, with slots freed between slots in use, written into a
// machine: the writer puts the action holding the top place in slot 127 and the rest from 126 down, a free
// slot 127 keeps the targets the port says it last held, and the machine's cells read back as the state
// written. The state is the first of the sweep's drawn battles' steps whose cartridge list is not the block
// from 127 down and holds two actions or more.
TEST_F(BattleWholeOracleTest, AStateWithItsListOutOfOrderWrittenIntoAMachineReadsBackTheSame) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        std::optional<battle::BattleState> taken;
        for (int drawn = 0; drawn < 10 && !taken; ++drawn) {
            const trace::BattleScenario scenario =
                trace::drawBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                          oracle.cartridge());
            const trace::BattleCheck check = oracle.checkBattle(scenario);
            ASSERT_EQ(check.differences, "") << "draw " << drawn;
            const std::size_t steps = std::min(check.port.steps.size(), check.cartridge.steps.size());
            for (std::size_t step = 0; step < steps && !taken; ++step) {
                const std::vector<std::uint8_t> used = slotsInUse(check.cartridge.steps[step].cells);
                if (used.size() >= 2 && !fromTheTopDown(used)) {
                    taken = check.port.steps[step];
                    RecordProperty("draw", drawn);
                    RecordProperty("step", static_cast<int>(step));
                    RecordProperty("slots in use", static_cast<int>(used.size()));
                }
            }
        }
        ASSERT_TRUE(taken.has_value()) << "no step of ten drawn battles leaves its list out of order";

        DamageOracle written{image()};
        ready(written);
        written.writeBattleState(*taken);
        const std::vector<std::uint8_t> read =
            written.machine().read(retropp::MemoryRegion{.at = cartridge::cells::kWorkRam, .size = sizeof(trace::BattleCells)});
        trace::BattleCells cells{};
        std::copy(read.begin(), read.end(), cells.begin());
        const std::vector<std::uint8_t> used = slotsInUse(cells);
        const bool topHeld = taken->topActionSlot.holder.has_value();
        RecordProperty("top place held", topHeld ? 1 : 0);
        EXPECT_GE(used.size(), 2u);
        EXPECT_TRUE(writtenFromTheTop(used, topHeld));
        if (!topHeld) {
            const std::uint32_t top = cartridge::cells::kActionTargets - cartridge::cells::kWorkRam + 2u * (cartridge::cells::kActionSlots - 1);
            EXPECT_EQ(cells[top], taken->topActionSlot.targets.characters.bits);
            EXPECT_EQ(cells[top + 1], taken->topActionSlot.targets.monsters.bits);
        }
        EXPECT_EQ(written.compareBattleState(*taken, cells), "");
    });
}

// Whether each Chain Saw the port's battle worked killed, in the order they were worked.
std::vector<bool> chainSawKills(const trace::PortBattle& port) {
    std::vector<bool> kills;
    for (const battle::BattleRequest& request : port.requests) {
        const auto* script = std::get_if<battle::RunBattleScript>(&request);
        if (script == nullptr) {
            continue;
        }
        for (const battle::BattleScriptCommand& command : script->commands) {
            const auto* animation = std::get_if<battle::AttackAnimation>(&command);
            const auto* what = animation != nullptr ? std::get_if<BattleCommandId>(&animation->what) : nullptr;
            if (what != nullptr && *what == BattleCommandId::TOOLS && animation->item == ItemId::CHAIN_SAW) {
                kills.push_back(animation->chainSawKill);
            }
        }
    }
    return kills;
}

// A draw of the sweep's whose Chain Saw kills otherwise with the byte above the random numbers' position at
// 1 than at 0.
constexpr int kChainSawDraw = 0;

// The Chain Saw's roll reads the RNG table at the position plus 256 × the byte above it (Rand :12378-12384,
// called with the index registers sixteen bits wide from ToolsEffect_03 :7127, CalcItemEffect :7015-7091).
// Draw kChainSawDraw of the sweep's, whose Chain Saw rolls where the table and the 256 bytes past it differ
// in their low two bits, started with the byte at 1: the cartridge and the port agree to the battle's end.
TEST_F(BattleWholeOracleTest, AChainSawsRollWithTheByteAboveThePositionAtOneReadsPastTheTable) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        trace::BattleScenario pastTheTable;
        for (int draw = 0; draw <= kChainSawDraw; ++draw) {
            pastTheTable = trace::drawBattleScenario(rng, content().text, content().monsterSprites,
                                                     *content().noDanceBackground, oracle.cartridge());
        }
        trace::BattleScenario inTheTable = pastTheTable;
        trace::setByteAboveRngPosition(pastTheTable.start, oracle.cartridge(), 1);
        trace::setByteAboveRngPosition(inTheTable.start, oracle.cartridge(), 0);
        const std::vector<bool> kills = chainSawKills(trace::portBattle(pastTheTable, content().text, content().monsterSprites, content().characterSheets));
        ASSERT_FALSE(kills.empty()) << "draw " << kChainSawDraw << " works no Chain Saw";
        EXPECT_NE(kills, chainSawKills(trace::portBattle(inTheTable, content().text, content().monsterSprites, content().characterSheets)))
            << "draw " << kChainSawDraw << "'s Chain Saw kills alike with the byte at 1 and at 0";
        const trace::BattleCheck check = oracle.checkBattle(pastTheTable);
        EXPECT_EQ(check.differences, "") << trace::describe(pastTheTable);
        EXPECT_TRUE(check.cartridge.ended);
    });
}

// The action pool's top slot, the first AddToQueue hands out (:12815-12826).
constexpr std::uint8_t kTopActionSlot = cartridge::cells::kActionSlots - 1;

// Where an action slot keeps its targets: the party's byte, then the monsters'.
constexpr std::uint32_t actionTargets(std::uint8_t slot) { return cartridge::cells::kActionTargets + 2u * slot; }

// The sweep's draw whose Jump ready stance aims at another action's targets.
constexpr int kJumpStanceDraw = 487;

// A Jump ready stance the cartridge played: the jumper, the loop step at whose frame wait it was still to
// come, and the targets it carries, as the word the block holds them in (the party's byte, then the monsters').
struct JumpStance {
    battle::BattlerSlot actor = battle::BattlerSlot::character(0);
    std::size_t stepBefore = 0;
    std::uint16_t targets = 0;
};

// Every Jump ready stance of the cartridge's scripts that a loop step's frame wait comes before, in order.
std::vector<JumpStance> jumpStances(const trace::WholeBattleResult& battle) {
    std::vector<JumpStance> stances;
    for (const auto& [call, script] : battle.scripts) {
        for (const trace::ScriptCommandRead& read : script) {
            const auto* stance = read.command ? std::get_if<battle::ReadyStance>(&*read.command) : nullptr;
            if (stance == nullptr || stance->command != BattleCommandId::JUMP || battle.steps.empty() ||
                battle.steps.front().firstCall >= call) {
                continue;
            }
            std::size_t before = 0;
            while (before + 1 < battle.steps.size() && battle.steps[before + 1].firstCall < call) {
                ++before;
            }
            stances.push_back(JumpStance{
                .actor = stance->actor,
                .stepBefore = before,
                .targets = static_cast<std::uint16_t>(stance->targets.characters.bits | stance->targets.monsters.bits << 8)});
        }
    }
    return stances;
}

// A Jump's ready stance aims at the targets of the action pool's top slot, whatever action holds or last held
// it, and not at the Jump's own (_gaugefull :5743-5789: UpdateCharGfxBuf :15256-15276 leaves Y at $FE for
// :5779's read of $3520,y), and the command comparison leaves those targets out (docs/Bugs.md). On the sweep's
// draw 487 the top slot is read at the frame wait of the step before the stance's, its link, command, attack and
// targets recorded, and the Jump's own targets at the step after, from the jumper's first action. The stance
// carries the top slot's targets, they are not the Jump's own, and the battle agrees with the port to its end.
TEST_F(BattleWholeOracleTest, AJumpsReadyStanceAimsAtTheTopSlotsTargets) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleScenario drawn = theDraw(kJumpStanceDraw, content(), oracle.cartridge());
        const trace::BattleCheck check = oracle.checkBattle(drawn);
        EXPECT_EQ(check.differences, "") << trace::describe(drawn);
        const std::vector<JumpStance> stances = jumpStances(check.cartridge);
        ASSERT_FALSE(stances.empty()) << "draw " << kJumpStanceDraw << " plays no Jump ready stance";
        const JumpStance& stance = stances.front();
        ASSERT_LT(stance.stepBefore + 1, check.cartridge.steps.size()) << "no loop step follows the stance";
        const trace::CartridgeStep& before = check.cartridge.steps[stance.stepBefore];
        const trace::CartridgeStep& after = check.cartridge.steps[stance.stepBefore + 1];
        RecordProperty("the draw's step before the stance", static_cast<int>(stance.stepBefore));
        RecordProperty("the draw's top slot's link", int{cellAt(before, cartridge::cells::kActionNext + kTopActionSlot)});
        RecordProperty("the draw's top slot's command", int{commandIn(before, kTopActionSlot)});
        RecordProperty("the draw's top slot's attack", int{attackIn(before, kTopActionSlot)});
        RecordProperty("the draw's top slot's targets", int{wordAt(before, actionTargets(kTopActionSlot))});

        const std::uint8_t jump = cellAt(after, battlerCell(cartridge::cells::kFirstAction, stance.actor));
        ASSERT_EQ(commandIn(after, jump), static_cast<std::uint8_t>(BattleCommandId::JUMP))
            << "the jumper's first action, slot " << int{jump} << ", is not its Jump";
        RecordProperty("the draw's Jump's slot", int{jump});
        RecordProperty("the draw's Jump's targets", int{wordAt(after, actionTargets(jump))});

        EXPECT_EQ(stance.targets, wordAt(before, actionTargets(kTopActionSlot)));
        EXPECT_NE(stance.targets, wordAt(after, actionTargets(jump)));
    });
}

// The sweep's draw whose spell with no caster (command $26) stores its spell a byte wide over the high byte of the
// targets being made as the step before left it (ReraiseEffect :1222-1225, NearFatalEffect :1630-1653, CreateAction
// :12960-12961). The port holds that byte (BattleState::targetsBeingMade), and the comparison takes both bytes of
// the slot's targets. It runs to its end with the cartridge and the port alike.
constexpr std::array<int, 1> kCarriedHighByteDraws = {31};
constexpr std::uint8_t kSpellWithNoCasterCommand = 0x26;

TEST_F(BattleWholeOracleTest, ASpellWithNoCastersCarriedHighByteIsCompared) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        for (const int draw : kCarriedHighByteDraws) {
            const trace::BattleScenario drawn = theDraw(draw, content(), oracle.cartridge());
            const trace::BattleCheck check = oracle.checkBattle(drawn);
            EXPECT_EQ(check.differences, "") << "draw " << draw << ": " << trace::describe(drawn);
            EXPECT_TRUE(check.cartridge.ended) << "draw " << draw;
            bool stored = false;
            for (const trace::CartridgeStep& step : check.cartridge.steps) {
                for (std::uint8_t slot = 0; slot < cartridge::cells::kActionSlots; ++slot) {
                    stored = stored || (cellAt(step, cartridge::cells::kActionNext + slot) != cartridge::cells::kFreeSlot &&
                                        commandIn(step, slot) == kSpellWithNoCasterCommand);
                }
            }
            EXPECT_TRUE(stored) << "draw " << draw << " holds no spell with no caster at a step";
        }
    });
}

// Drawn battles with no player (trace::drawBattleScenario()), each the port's to its end, and between them
// every row of the reach table taken: each part a member plays, and each way a battle ends. A row the draws
// leave at zero is drawn for (trace::aimFor()), and the battle the aim reaches it with checked and counted.
// Shadow seated by a scripted setup with no record and walking off after a win (ShadowLeaves :11990-11996): he leaves
// the party through his record index (RemoveChar) and his esper is given up through his record offset, the fill's
// $FFFF, so the record past the records' esper becomes $FF — three ways, the battle the port's to its end.
TEST_F(BattleWholeOracleTest, ShadowWithNoRecordWalkingOffGivesUpTheRecordPastTheRecordsEsper) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        const trace::AimedBattle drawn =
            trace::drawAimedBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                           oracle.cartridge(), trace::BattleAim::ShadowWithNoRecordWalksOff);
        ASSERT_TRUE(drawn.reached) << "no battle of " << trace::kAimTries << " aimed at it reached it";
        const trace::BattleCheck check = checkedWhole(oracle, drawn.scenario);
        ASSERT_TRUE(check.port.result);
        EXPECT_TRUE(check.port.result->shadowLeftParty);
        EXPECT_EQ(check.port.result->pastTheRecords.recordForNoRecord.esper, EquippedEsper::none());
        EXPECT_EQ(check.cartridge.kept.pastTheRecords.recordForNoRecord.esper, EquippedEsper::none());
        EXPECT_NE(drawn.scenario.start.start.pastTheRecords.recordForNoRecord.esper, EquippedEsper::none());
        // How the graphics program shows the party, compared at every step through to his leaving: the HUD's lines,
        // the slots shown in the party and the cast's places, as the opening's scene setup left them.
        ASSERT_EQ(check.cartridge.steps.size(), check.port.steps.size());
        for (std::size_t step = 0; step < check.port.steps.size(); ++step) {
            EXPECT_EQ(trace::differences(trace::shownPartyOf(check.port.steps[step]), check.cartridge.steps[step].shownParty),
                      "")
                << "step " << step;
        }
    });
}

// --- the party's looks ------------------------------------------------------------------------------
//
// Each case draws a battle aimed at one look (trace::BattleAim), runs it on both sides to its end with the
// party's looks compared at every step beside the battle's cells, and reads what the listing says of the
// look at the step it shows: in the port's looks, in the graphics program's cells and, for the first party
// slot, in the bytes past the party's records, which are three tiles of that slot's sheet.

const battle::BattlerSlot kFirstPartySlot = battle::BattlerSlot::character(0);

// The bytes past the party's records as a load of `graphics`' sheet leaves them (LoadCharGfx
// btlgfx_main.asm:8540-8562): the sheet's tile 67 and two tiles of zeros.
battle::PastTheRecords leftByALoadOf(const CharacterBattleSheets& sheets, CharacterGfxId graphics) {
    return battle::pastTheRecordsIn(battle::sheetTilesTheBattleWrites(sheets, graphics));
}

// The first step from `from` on whose port looks `hold`, or nothing.
std::optional<std::size_t> firstLooksWhere(const trace::PortBattle& port, std::size_t from,
                                           const std::function<bool(const battle::PartyLooks&)>& hold) {
    for (std::size_t step = from; step < port.looks.size(); ++step) {
        if (hold(port.looks[step])) {
            return step;
        }
    }
    return std::nullopt;
}

// A battle aimed at `aim`, drawn from the sweep's seed until the port's battle over it reaches the aim.
std::optional<trace::BattleScenario> aimedAt(trace::BattleAim aim, const assets::IngestedContent& content,
                                             const assets::HiRomImage& cartridge) {
    std::mt19937 rng{trace::kSweepSeed};
    const trace::AimedBattle drawn = trace::drawAimedBattleScenario(rng, content.text, content.monsterSprites,
                                                                    *content.noDanceBackground, cartridge, aim);
    if (!drawn.reached) {
        ADD_FAILURE() << "no battle of " << trace::kAimTries << " aimed at " << trace::aimName(aim) << " reached it";
        return std::nullopt;
    }
    return drawn.scenario;
}

// A member who starts a battle in Clear — the record's first status byte, set with the start's statuses and
// copied for the graphics program by the start's checks (battle_main.asm:6640-6641, :6128-6129) — has the
// look taken by the opening's first refresh (InitCharGfx btlgfx_main.asm:8492-8501, _c12f79 :6745-6762). The
// first slot's sheet is redrawn in place (_c13106 :6920-6933), so at the first loop step the bytes past the
// records are its three tiles redrawn — three ways.
TEST_F(BattleWholeOracleTest, AFirstMemberInClearHasItsSheetRedrawnAtTheOpening) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::FirstMemberInClearAtTheOpening, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        ASSERT_FALSE(check.port.steps.empty());
        const battle::PartyMemberLook& look = check.port.looks.front().members[0];
        ASSERT_TRUE(look.sheetLoaded.has_value());
        EXPECT_TRUE(look.clearLook);
        EXPECT_TRUE(check.cartridge.steps.front().looks.members[0].clearLook);
        battle::FirstSlotSheetTiles tiles =
            battle::sheetTilesTheBattleWrites(trace::characterSheetsOf(oracle.cartridge()), *look.sheetLoaded);
        battle::clearLookRewrite(tiles);
        const battle::PastTheRecords redrawn = battle::pastTheRecordsIn(tiles);
        EXPECT_EQ(check.port.steps.front().pastTheRecords, redrawn);
        EXPECT_EQ(check.cartridge.steps.front().pastTheRecords, redrawn);
    });
}

// The first step at which the port's first slot holds `sheet`'s graphics loaded, and the first after it at
// which it holds the member's own again.
struct SheetAndBack {
    std::size_t loaded = 0;
    std::size_t back = 0;
    CharacterGfxId own{};
};
std::optional<SheetAndBack> sheetAndBack(const trace::PortBattle& port, CharacterGfxId sheet) {
    const std::optional<std::size_t> loaded = firstLooksWhere(
        port, 0, [&](const battle::PartyLooks& looks) { return looks.members[0].sheetLoaded == sheet; });
    if (!loaded) {
        return std::nullopt;
    }
    for (std::size_t step = *loaded; step < port.looks.size(); ++step) {
        const std::optional<CharacterGfxId>& own = port.steps[step].at(kFirstPartySlot).graphics;
        if (own && port.looks[step].members[0].sheetLoaded == own) {
            return SheetAndBack{.loaded = *loaded, .back = step, .own = *own};
        }
    }
    return std::nullopt;
}

// A status set outside an action — here a morph laid at the first step — is copied for the graphics program at
// the next action's end (UpdateCharGfxBuf battle_main.asm:15269-15272, from AfterAction1 :1116), and the first
// slot's next refresh then loads Esper Terra's sheet (_c12f79 btlgfx_main.asm:6713-6722). When the meter runs
// out, the Revert's own end copies the statuses again and the refresh loads the member's own sheet (:6737-6744).
// At the first step each sheet is loaded, the bytes past the records are that sheet's — three ways.
TEST_F(BattleWholeOracleTest, AMorphedFirstMembersSheetIsEsperTerrasFromAnActionsEndAndItsOwnAgainAfterTheRevert) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::FirstMembersSheetEsperTerrasAndBack, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const trace::PortBattle& port = check.port;
        const std::optional<SheetAndBack> steps = sheetAndBack(port, CharacterGfxId::ESPER_TERRA);
        ASSERT_TRUE(steps.has_value());
        // Laid at the first step, the morph stands in the member's statuses and not yet in the copy.
        EXPECT_TRUE(port.steps.front().at(kFirstPartySlot).status.has(StatusId::MORPH));
        EXPECT_FALSE(port.steps.front().statusesForThePresentation[0].has(StatusId::MORPH));
        EXPECT_NE(port.looks.front().members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
        EXPECT_TRUE(port.steps[steps->loaded].statusesForThePresentation[0].has(StatusId::MORPH));
        EXPECT_EQ(check.cartridge.steps[steps->loaded].looks.members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
        EXPECT_EQ(check.cartridge.steps[steps->back].looks.members[0].sheetLoaded, steps->own);
        const CharacterBattleSheets sheets = trace::characterSheetsOf(oracle.cartridge());
        if (!port.looks[steps->loaded].members[0].clearLook) {
            const battle::PastTheRecords espers = leftByALoadOf(sheets, CharacterGfxId::ESPER_TERRA);
            EXPECT_EQ(port.steps[steps->loaded].pastTheRecords, espers);
            EXPECT_EQ(check.cartridge.steps[steps->loaded].pastTheRecords, espers);
        }
        if (!port.looks[steps->back].members[0].clearLook) {
            const battle::PastTheRecords own = leftByALoadOf(sheets, steps->own);
            EXPECT_EQ(port.steps[steps->back].pastTheRecords, own);
            EXPECT_EQ(check.cartridge.steps[steps->back].pastTheRecords, own);
        }
    });
}

// An imp is drawn from the imp's sheet (_c12f79 btlgfx_main.asm:6725-6734); the Imp spell cast on an imp cures
// them, and after that action's end the refresh loads the member's own sheet (:6737-6744) — three ways.
TEST_F(BattleWholeOracleTest, AnImpInTheFirstSlotIsDrawnFromTheImpsSheetUntilItIsCured) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::FirstMembersSheetTheImpsAndBack, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const trace::PortBattle& port = check.port;
        const std::optional<SheetAndBack> steps = sheetAndBack(port, CharacterGfxId::IMP);
        ASSERT_TRUE(steps.has_value());
        EXPECT_TRUE(port.steps[steps->loaded].statusesForThePresentation[0].has(StatusId::IMP));
        EXPECT_FALSE(port.steps[steps->back].statusesForThePresentation[0].has(StatusId::IMP));
        EXPECT_EQ(check.cartridge.steps[steps->loaded].looks.members[0].sheetLoaded, CharacterGfxId::IMP);
        EXPECT_EQ(check.cartridge.steps[steps->back].looks.members[0].sheetLoaded, steps->own);
        const CharacterBattleSheets sheets = trace::characterSheetsOf(oracle.cartridge());
        if (!port.looks[steps->back].members[0].clearLook) {
            const battle::PastTheRecords own = leftByALoadOf(sheets, steps->own);
            EXPECT_EQ(port.steps[steps->back].pastTheRecords, own);
            EXPECT_EQ(check.cartridge.steps[steps->back].pastTheRecords, own);
        }
    });
}

// One vanish fade runs at a time: a member in Clear whose look is not yet taken waits while another's fade is
// under way (_c12f79 btlgfx_main.asm:6751-6755), and takes it on a turn of its own once that fade has counted
// out (UpdateCharPal :6454-6459) — three ways, the second member's look being the graphics program's own cells.
TEST_F(BattleWholeOracleTest, ASecondMembersClearLookWaitsForTheFirstsFade) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::SecondMembersClearWaits, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const trace::PortBattle& port = check.port;
        ASSERT_FALSE(port.looks.empty());
        // The opening gives the first slot the look and starts its fade; the second is told of Clear and waits.
        const battle::PartyLooks& opened = port.looks.front();
        ASSERT_TRUE(opened.members[0].clearLook);
        ASSERT_TRUE(opened.vanishFading);
        std::optional<std::size_t> second;
        for (std::size_t slot = 1; slot < opened.members.size() && !second; ++slot) {
            if (port.steps.front().statusesForThePresentation[slot].has(StatusId::INVISIBLE)) {
                second = slot;
            }
        }
        ASSERT_TRUE(second.has_value());
        EXPECT_FALSE(opened.members[*second].clearLook);
        EXPECT_FALSE(check.cartridge.steps.front().looks.members[*second].clearLook);
        EXPECT_TRUE(check.cartridge.steps.front().looks.vanishFading);
        const std::optional<std::size_t> taken = firstLooksWhere(
            port, 0, [&](const battle::PartyLooks& looks) { return looks.members[*second].clearLook; });
        ASSERT_TRUE(taken.has_value());
        EXPECT_EQ(port.looks[*taken].members[0].vanishFadeLeft, 0) << "the first's fade has counted out";
        EXPECT_TRUE(check.cartridge.steps[*taken].looks.members[*second].clearLook);
        EXPECT_EQ(check.cartridge.steps[*taken].looks.members[*second].vanishFadeLeft,
                  port.looks[*taken].members[*second].vanishFadeLeft);
    });
}

// A character a scripted setup seats in the first party slot with no record has no graphics, and the opening
// loads no sheet for them (LoadCharGfx btlgfx_main.asm:8512-8514): the bytes past the records stay what the
// field left. Morphed, they are drawn from Esper Terra's sheet (_c12f79 :6713-6722), whose load lays its three
// tiles over those bytes — three ways.
TEST_F(BattleWholeOracleTest, AFirstSeatNoRecordHoldsHasEsperTerrasSheetLaidOverTheFieldsBytesUnderMorph) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::NoRecordFirstSeatUnderMorph, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const trace::PortBattle& port = check.port;
        ASSERT_FALSE(port.steps.empty());
        const battle::Battler& seat = port.steps.front().at(kFirstPartySlot);
        ASSERT_TRUE(seat.actor.has_value());
        ASSERT_FALSE(seat.record.has_value());
        EXPECT_EQ(seat.graphics, std::nullopt);
        const std::optional<std::size_t> loaded = firstLooksWhere(port, 0, [](const battle::PartyLooks& looks) {
            return looks.members[0].sheetLoaded == CharacterGfxId::ESPER_TERRA;
        });
        ASSERT_TRUE(loaded.has_value());
        EXPECT_EQ(check.cartridge.steps[*loaded].looks.members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
        const battle::PastTheRecords espers =
            leftByALoadOf(trace::characterSheetsOf(oracle.cartridge()), CharacterGfxId::ESPER_TERRA);
        // A seat the start itself morphs has the sheet from the opening. One morphed later has it from an
        // action's end on: until then the bytes are the field's, or the imp's sheet's for a seat whose record
        // makes it an imp, and not Esper Terra's.
        if (*loaded > 0) {
            EXPECT_EQ(check.cartridge.steps.front().looks.members[0].sheetLoaded,
                      port.looks.front().members[0].sheetLoaded);
            EXPECT_NE(port.steps.front().pastTheRecords, espers);
        }
        if (!port.looks[*loaded].members[0].clearLook) {
            EXPECT_EQ(port.steps[*loaded].pastTheRecords, espers);
            EXPECT_EQ(check.cartridge.steps[*loaded].pastTheRecords, espers);
        }
    });
}

// A seat no record holds beside a first party member with graphics: the opening's load of the first member's
// sheet lays that sheet's three tiles over the bytes past the records (InitCharGfxMain btlgfx_main.asm:8236-8257),
// the record such a seat is read and written through. At the first loop step the bytes are the sheet's, and at
// a win's end the seat's HP and MP are written back into them (UpdateSRAM battle_main.asm:12107-12119) — three
// ways.
TEST_F(BattleWholeOracleTest, ASeatNoRecordHoldsIsWrittenBackIntoTheFirstMembersSheetAtAWin) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const CharacterBattleSheets sheets = trace::characterSheetsOf(oracle.cartridge());
        // The aim's draws, to the first whose first party slot is a member with graphics beside the seat.
        std::mt19937 rng{trace::kSweepSeed};
        std::optional<trace::BattleScenario> scenario;
        std::optional<battle::BattlerSlot> seat;
        for (int tried = 0; tried < trace::kAimTries && !scenario; ++tried) {
            const trace::AimedBattle drawn =
                trace::drawAimedBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                               oracle.cartridge(), trace::BattleAim::WinWithASeatNoRecordHolds);
            if (!drawn.reached) {
                continue;
            }
            const battle::BattleState started =
                trace::portStart(drawn.scenario.start, content().text, content().monsterSprites);
            if (!started.at(kFirstPartySlot).graphics) {
                continue;
            }
            for (int position = 1; position < battle::kPartySlots && !seat; ++position) {
                const battle::Battler& member = started.at(battle::BattlerSlot::character(position));
                if (member.actor && !member.record) {
                    seat = battle::BattlerSlot::character(position);
                }
            }
            if (seat) {
                scenario = drawn.scenario;
            }
        }
        ASSERT_TRUE(scenario.has_value()) << "no aimed battle seats a member with graphics first beside the seat";
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const trace::PortBattle& port = check.port;
        ASSERT_FALSE(port.steps.empty());
        const std::optional<CharacterGfxId>& loaded = port.looks.front().members[0].sheetLoaded;
        ASSERT_TRUE(loaded.has_value());
        if (!port.looks.front().members[0].clearLook) {
            const battle::PastTheRecords sheet = leftByALoadOf(sheets, *loaded);
            EXPECT_EQ(port.steps.front().pastTheRecords, sheet);
            EXPECT_EQ(check.cartridge.steps.front().pastTheRecords, sheet);
            EXPECT_NE(scenario->start.start.pastTheRecords, sheet);
        }
        ASSERT_TRUE(port.result.has_value());
        ASSERT_TRUE(port.closed.has_value());
        ASSERT_TRUE(std::holds_alternative<battle::BattleWon>(port.result->outcome));
        const battle::Battler& closed = port.closed->at(*seat);
        EXPECT_EQ(port.result->pastTheRecords.recordForNoRecord.hp, closed.hp);
        EXPECT_EQ(port.result->pastTheRecords.recordForNoRecord.mp, closed.mp);
        EXPECT_EQ(check.cartridge.kept.pastTheRecords.recordForNoRecord.hp, closed.hp);
        EXPECT_EQ(check.cartridge.kept.pastTheRecords.recordForNoRecord.mp, closed.mp);
    });
}

// A monster slot a script's formation change emptied keeps the Wound its last monster had and holds $FFFF as its
// index (Cmd_20 battle_main.asm:13219-13228), and the win's drop reads its item at four times that word, kept to
// sixteen bits, from the item table's second byte on (WinBattle :15482-15497): two bytes 64 KB past the table, a
// Thunderblade for a common drop and a Jewel Ring for a rare one on FF3 1.1 (U) — three ways, over the one battle
// drawn for the aim at a win with such a slot, which reaches it.
TEST_F(BattleWholeOracleTest, AFallenSlotAFormationChangeEmptiedDropsTheItemReadPastTheTable) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const MonsterItemsRun run = trace::monsterItemsRunOf(oracle.cartridge());
        const std::array<ItemId, 2> pastTheTable{droppedItem(run, battle::kNoMonsterIndex, false),
                                                 droppedItem(run, battle::kNoMonsterIndex, true)};
        std::mt19937 rng{trace::kSweepSeed};
        const trace::AimedBattle drawn = trace::drawAimedBattleScenario(
            rng, content().text, content().monsterSprites, *content().noDanceBackground, oracle.cartridge(),
            trace::BattleAim::WinWithAFallenSlotAFormationChangeEmptied);
        ASSERT_TRUE(drawn.reached) << "no battle of " << trace::kAimTries << " aimed at "
                                   << trace::aimName(drawn.aim) << " reached it";
        const trace::BattleCheck check = checkedWhole(oracle, drawn.scenario);
        const trace::PortBattle& port = check.port;
        // The port's win tells of getting one of the two, which the comparison has found the cartridge telling of
        // too, and the item is in the inventory both sides keep.
        const auto toldOf = [&](ItemId item) {
            return std::any_of(port.requests.begin(), port.requests.end(), [&](const battle::BattleRequest& request) {
                const auto* script = std::get_if<battle::RunBattleScript>(&request);
                return script != nullptr &&
                       std::any_of(script->commands.begin(), script->commands.end(),
                                   [&](const battle::BattleScriptCommand& command) {
                                       const auto* message = std::get_if<battle::BattleMessage>(&command);
                                       return message != nullptr &&
                                              (message->message == battle::kMessageGotItem ||
                                               message->message == battle::kMessageGotItems) &&
                                              message->firstNumber == static_cast<std::uint32_t>(item);
                                   });
            });
        };
        const auto dropped = std::find_if(pastTheTable.begin(), pastTheTable.end(), toldOf);
        ASSERT_NE(dropped, pastTheTable.end()) << "the port's win told of neither item past the table";
        ASSERT_TRUE(port.result.has_value());
        const auto held = [&](const auto& inventory) {
            return std::any_of(inventory.begin(), inventory.end(),
                               [&](const game::InventorySlot& slot) { return slot.item == *dropped; });
        };
        EXPECT_TRUE(held(port.result->party.inventory));
        EXPECT_TRUE(held(check.cartridge.kept.inventory));
    });
}

// A plain formation change runs no scene setup (GfxCmd_12 btlgfx_main.asm:22118-22167), while the battle program copies
// the new formation's setup bytes (Cmd_20 battle_main.asm:13206-13244, LoadBattleProp :7973-7977): when SrBehemoth's
// counterattack changes formation 452 to the undead SrBehemoth's, the slot Gau's return stood on its cast place keeps
// its place flag ($2EC7 + 32k) and its place ($7E:6246), on both sides, to the battle's end. The battle is the first of
// the sweep's seeds, counted on from it, whose battle aimed at a win with the fallen slot that change empties has
// Gau's return in force, placing a slot.
TEST_F(BattleWholeOracleTest, AFormationChangeKeepsTheScenesPlaces) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr unsigned kSeedsTried = 64;
    const auto anyPlaced = [](const battle::BattleState& state) {
        return std::any_of(state.castPlaces.begin(), state.castPlaces.end(),
                           [](const std::optional<battle::PartyPlace>& place) { return place.has_value(); });
    };
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::optional<trace::BattleScenario> gausReturn;
        for (unsigned seed = 0; seed < kSeedsTried && !gausReturn; ++seed) {
            std::mt19937 rng{trace::kSweepSeed + seed};
            const trace::AimedBattle drawn = trace::drawAimedBattleScenario(
                rng, content().text, content().monsterSprites, *content().noDanceBackground, oracle.cartridge(),
                trace::BattleAim::WinWithAFallenSlotAFormationChangeEmptied);
            if (!drawn.reached) {
                continue;
            }
            const battle::BattleState started =
                trace::portStart(drawn.scenario.start, content().text, content().monsterSprites);
            if (started.scriptedSetup == CharAiId::GAU_VELDT && anyPlaced(started)) {
                gausReturn = drawn.scenario;
            }
        }
        ASSERT_TRUE(gausReturn) << "no seed of " << kSeedsTried << " drew Gau's return into the aimed battle";
        const trace::BattleCheck check = checkedWhole(oracle, *gausReturn);
        const trace::PortBattle& port = check.port;
        ASSERT_FALSE(port.steps.empty());
        const std::optional<std::size_t> changed = firstStepWhere(
            port, [](const battle::BattleState& state) { return state.formation == FormationId::SRBEHEMOTH_UNDEAD; });
        ASSERT_TRUE(changed) << "the port's battle never changed the formation";
        EXPECT_NE(port.steps[*changed].scriptedSetup, CharAiId::GAU_VELDT);
        EXPECT_EQ(port.steps[*changed].castPlaces, port.steps.front().castPlaces);
        EXPECT_TRUE(anyPlaced(port.steps[*changed]));
        for (std::size_t slot = 0; slot < battle::kPartySlots; ++slot) {
            const std::uint32_t placedFlag = cartridge::cells::kPartyBlock + static_cast<std::uint32_t>(slot) * cartridge::cells::kPartyBlockBytes +
                                             cartridge::cells::kPartyBlockPlaced - cartridge::cells::kWorkRam;
            EXPECT_EQ(check.cartridge.steps[*changed].cells[placedFlag], port.steps.front().castPlaces[slot] ? 1 : 0)
                << "slot " << slot;
        }
    });
}

// The first step whose battle's background differs from the step before's: the step a dance changed it by.
std::optional<std::size_t> firstDancedStep(const trace::PortBattle& port) {
    for (std::size_t step = 1; step < port.steps.size(); ++step) {
        if (port.steps[step].background != port.steps[step - 1].background) {
            return step;
        }
    }
    return std::nullopt;
}

// A dance changing the battle's background while the background shown is one DanceNoChangeBGTbl does not keep moves the
// background shown to the dance's as its animation plays (CmdAnim_13 btlgfx_main.asm:27728-27738, land_nor_chg :27699)
// — three ways, over the battle drawn for the aim, which reaches it.
TEST_F(BattleWholeOracleTest, ADanceChangesTheBackgroundShown) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::DanceChangingTheBackgroundShown, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const std::optional<std::size_t> danced = firstDancedStep(check.port);
        ASSERT_TRUE(danced.has_value());
        ASSERT_LT(*danced, check.cartridge.steps.size());
        const BattleBackgroundId before = check.port.steps[*danced - 1].backgroundShown;
        ASSERT_FALSE(danceKeepsBackground(trace::danceKeptRunOf(oracle.cartridge()), before));
        const BattleBackgroundId background = check.port.steps[*danced].background;
        EXPECT_EQ(check.cartridge.steps[*danced - 1].shownParty.backgroundShown, static_cast<std::uint8_t>(before));
        EXPECT_EQ(check.port.steps[*danced].backgroundShown, background);
        EXPECT_EQ(check.cartridge.steps[*danced].shownParty.backgroundShown, static_cast<std::uint8_t>(background));
    });
}

// A dance changing the battle's background while the background shown is one DanceNoChangeBGTbl keeps leaves the
// background shown as it is (CmdAnim_13 btlgfx_main.asm:27730-27733), though the battle's own changes (Cmd_13
// battle_main.asm:3711-3725) — three ways, over the battle drawn for the aim, which reaches it.
TEST_F(BattleWholeOracleTest, ADanceOnABackgroundTheTableKeepsLeavesIt) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::DanceOnABackgroundTheTableKeeps, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const std::optional<std::size_t> danced = firstDancedStep(check.port);
        ASSERT_TRUE(danced.has_value());
        ASSERT_LT(*danced, check.cartridge.steps.size());
        const BattleBackgroundId kept = check.port.steps[*danced - 1].backgroundShown;
        ASSERT_TRUE(danceKeepsBackground(trace::danceKeptRunOf(oracle.cartridge()), kept));
        EXPECT_NE(check.port.steps[*danced].background, kept);
        EXPECT_EQ(check.port.steps[*danced].backgroundShown, kept);
        EXPECT_EQ(check.cartridge.steps[*danced].shownParty.backgroundShown, static_cast<std::uint8_t>(kept));
    });
}

// The battle program writes the battle's background at a dance alone, and the final battle's next stage runs its start
// again leaving it (Cmd_13 battle_main.asm:3711-3725; InitBattle writes no $11E2), while the graphics program steps the
// background shown to the next tier as the stage scrolls on (_c19275 btlgfx_main.asm:22044). At the first step of a
// later stage that a dance in the stage before reached, the battle's background is the dance's and the background
// shown the stage before's stepped by one — three ways, over the battle drawn for the aim, which reaches it.
TEST_F(BattleWholeOracleTest, AFinalStageKeepsADancedBackground) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::FinalStageAfterADanceChangedTheBattlesBackground, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const trace::PortBattle& port = check.port;
        const BattleBackgroundId started = scenario->start.start.background;
        std::optional<std::size_t> stage;
        for (std::size_t step = 1; step < port.steps.size() && !stage; ++step) {
            const battle::BattleState& before = port.steps[step - 1];
            const battle::BattleState& state = port.steps[step];
            if (state.formation != before.formation && state.formation != state.startingFormation &&
                before.background != started && state.background == before.background) {
                stage = step;
            }
        }
        ASSERT_TRUE(stage.has_value()) << "no later stage starts on a background a dance in the stage before changed";
        ASSERT_LT(*stage, check.cartridge.steps.size());
        const battle::BattleState& before = port.steps[*stage - 1];
        const auto stepped = static_cast<std::uint8_t>(static_cast<std::uint8_t>(before.backgroundShown) + 1);
        EXPECT_NE(port.steps[*stage].background, started);
        EXPECT_EQ(static_cast<std::uint8_t>(port.steps[*stage].backgroundShown), stepped);
        EXPECT_EQ(check.cartridge.steps[*stage].shownParty.backgroundShown, stepped);
    });
}

// The dance's animation reads DanceNoChangeBGTbl by the background shown, one byte (CmdAnim_13 btlgfx_main.asm:
// 27728-27738), so a final battle started on FINAL_BATTLE_3, FINAL_BATTLE_4 or TENTACLES shows 56 to 58 at a later
// stage (_c19275 :22044) and a dance there reads the bytes after the table, the waiting poses' $0B, $0B and $09, which
// keep the background shown. The first dance that changes the battle's background with the background shown past the
// table leaves it — three ways, over the battle drawn for the aim, which reaches it.
TEST_F(BattleWholeOracleTest, ADanceWithTheBackgroundShownPastTheTableReadsTheByteAfterIt) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::DanceWithTheBackgroundShownPastTheTable, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const trace::PortBattle& port = check.port;
        std::optional<std::size_t> danced;
        for (std::size_t step = 1; step < port.steps.size() && !danced; ++step) {
            if (port.steps[step].background != port.steps[step - 1].background &&
                static_cast<std::size_t>(port.steps[step - 1].backgroundShown) >= kDanceKeptBackgroundCount) {
                danced = step;
            }
        }
        ASSERT_TRUE(danced.has_value())
            << "no dance changed the battle's background with the background shown past the table";
        ASSERT_LT(*danced, check.cartridge.steps.size());
        const BattleBackgroundId past = port.steps[*danced - 1].backgroundShown;
        ASSERT_TRUE(danceKeepsBackground(trace::danceKeptRunOf(oracle.cartridge()), past));
        EXPECT_EQ(check.cartridge.steps[*danced - 1].shownParty.backgroundShown, static_cast<std::uint8_t>(past));
        EXPECT_EQ(port.steps[*danced].backgroundShown, past);
        EXPECT_EQ(check.cartridge.steps[*danced].shownParty.backgroundShown, static_cast<std::uint8_t>(past));
    });
}

// R. Polarity's animation walks every party member it was aimed at to the other row and toggles the row the picture
// shows each in, the party block's byte 23 (InitAnim btlgfx_main.asm:25747-25767, script 411's $80/$54 :30661-30673);
// its effect toggles the battle's row of each target it hit, $3AA1 bit 5 (TargetEffect_2b battle_main.asm:9280-9285).
// At the step the first R. Polarity lands, the party members aimed at have the picture's row turned and the ones hit the
// battle's — three ways, over the battle drawn for the aim, which reaches it.
TEST_F(BattleWholeOracleTest, ARPolarityWalksTheAimedPartyMembersToTheOtherRow) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const auto rPolarityIn = [](const battle::BattleRequest& request) -> std::optional<battle::AttackAnimation> {
        const auto* script = std::get_if<battle::RunBattleScript>(&request);
        if (script == nullptr) {
            return std::nullopt;
        }
        for (const battle::BattleScriptCommand& command : script->commands) {
            const auto* animation = std::get_if<battle::AttackAnimation>(&command);
            const auto* what = animation != nullptr ? std::get_if<BattleCommandId>(&animation->what) : nullptr;
            if (what != nullptr && *what != battle::kNothingShown && animation->attack == AttackId::R_POLARITY) {
                return *animation;
            }
        }
        return std::nullopt;
    };
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<trace::BattleScenario> scenario =
            aimedAt(trace::BattleAim::RPolarityWalksAPartyMember, content(), oracle.cartridge());
        ASSERT_TRUE(scenario.has_value());
        const trace::BattleCheck check = checkedWhole(oracle, *scenario);
        const trace::PortBattle& port = check.port;
        // The step whose state first shows an R. Polarity, made from the step before's frame wait on.
        std::optional<std::size_t> landed;
        std::optional<battle::AttackAnimation> cast;
        for (std::size_t step = 1; step < port.steps.size() && !landed; ++step) {
            for (std::size_t at = port.stepRequests[step - 1]; at < port.stepRequests[step] && !landed; ++at) {
                cast = rPolarityIn(port.requests[at]);
                if (cast) {
                    landed = step;
                }
            }
        }
        ASSERT_TRUE(landed.has_value()) << "no R. Polarity landed";
        ASSERT_LT(*landed, check.cartridge.steps.size());
        const trace::BattleCells& before = check.cartridge.steps[*landed - 1].cells;
        const trace::BattleCells& after = check.cartridge.steps[*landed].cells;
        int walked = 0;
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::BattlerSlot member = battle::BattlerSlot::character(position);
            const auto at = static_cast<std::size_t>(position);
            const battle::AttackAnimationParams& params = cast->params;
            const bool aimed = params.targets.has(member) && !params.reflectedOff.has(member) &&
                               params.blocks[at] != battle::BlockShown::Shield;
            const bool hit = params.targetsHit.has(member);
            walked += aimed ? 1 : 0;
            const std::size_t row = cartridge::cells::kPartyBlock + static_cast<std::uint32_t>(position) * cartridge::cells::kPartyBlockBytes +
                                    cartridge::cells::kPartyBlockRow - cartridge::cells::kWorkRam;
            const std::size_t stance = cartridge::cells::kStance + static_cast<std::uint32_t>(position) * 2 - cartridge::cells::kWorkRam;
            EXPECT_EQ(after[row] != before[row], aimed) << "slot " << position;
            EXPECT_EQ(port.steps[*landed].at(member).backRowShown != port.steps[*landed - 1].at(member).backRowShown, aimed)
                << "slot " << position;
            EXPECT_EQ(((after[stance] ^ before[stance]) & cartridge::cells::kBackRowBit) != 0, hit) << "slot " << position;
            EXPECT_EQ(port.steps[*landed].at(member).backRow != port.steps[*landed - 1].at(member).backRow, hit)
                << "slot " << position;
        }
        EXPECT_GT(walked, 0);
    });
}

// A later final-battle stage with the first party slot seated and another slot empty. The scroll's end loads the
// party's sheets (_c19275 btlgfx_main.asm:22093), which lays the first member's three tiles over the bytes past the
// records, and the stage's first loop step refreshes the empty slot into them: its hands and first status byte stored
// through the fill's record offset (UpdateCharProp battle_main.asm:5610-5620), and the record below the first's maxima's
// high bytes given its boosts (UpdateEquip :2349-2362). At the stage's first step the bytes are the sheet's; at the
// next they hold the slot's hands and status and the boosts — three ways. An empty slot stores item 0 twice and a
// status of 0, which every sheet already holds there; the boosts keep the low six bits of the sheet's bytes and
// replace the top two, so the battle is the first of the sweep's draws whose sheet holds a top bit there.
TEST_F(BattleWholeOracleTest, ALaterStagesEmptySlotIsRefreshedIntoTheFirstMembersSheet) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        constexpr std::uint8_t kKeptBits = 0x3F;
        const CharacterBattleSheets sheets = trace::characterSheetsOf(oracle.cartridge());
        // The boosts the refresh writes over the sheet's two bytes.
        const auto boosted = [](const battle::PastTheRecords& laid, const battle::BattleState& state) {
            const battle::DerivedStats sums = sumsBelowTheFirst(state);
            return std::array<std::uint8_t, 2>{
                static_cast<std::uint8_t>((laid.maxHpHighByteBelowTheFirst & kKeptBits) | boostBits(sums.hpBoost)),
                static_cast<std::uint8_t>((laid.maxMpHighByteBelowTheFirst & kKeptBits) | boostBits(sums.mpBoost))};
        };
        std::optional<EmptySlotAtALaterStage> taken;
        for (const EmptySlotAtALaterStage& battle :
             battlesWithAnEmptySlotAtALaterStage(content(), oracle.cartridge(), RefreshEnds::AnyWay, kDrawsLookedThrough)) {
            if (std::find(battle.empty.begin(), battle.empty.end(), 0) != battle.empty.end()) {
                continue;
            }
            const trace::PortBattle port =
                trace::portBattle(battle.scenario, content().text, content().monsterSprites, content().characterSheets);
            const battle::PartyMemberLook& look = port.looks[battle.firstStep].members[0];
            if (!look.sheetLoaded || look.clearLook) {
                continue;
            }
            const battle::PastTheRecords laid = leftByALoadOf(sheets, *look.sheetLoaded);
            const std::array<std::uint8_t, 2> after = boosted(laid, port.steps[battle.firstStep]);
            if (after[0] != laid.maxHpHighByteBelowTheFirst || after[1] != laid.maxMpHighByteBelowTheFirst) {
                taken = battle;
                break;
            }
        }
        ASSERT_TRUE(taken.has_value()) << "no battle of " << kDrawsLookedThrough
                                       << " draws refreshes an empty slot over a top bit of the first member's sheet";
        const std::size_t stage = taken->firstStep;
        const trace::BattleCheck check = checkedWhole(oracle, taken->scenario);
        const trace::PortBattle& port = check.port;
        ASSERT_LT(stage + 1, port.steps.size());
        ASSERT_LT(stage + 1, check.cartridge.steps.size());
        const battle::PastTheRecords sheet = leftByALoadOf(sheets, *port.looks[stage].members[0].sheetLoaded);
        EXPECT_EQ(port.steps[stage].pastTheRecords, sheet);
        EXPECT_EQ(check.cartridge.steps[stage].pastTheRecords, sheet);
        // The lowest empty slot whose flag is set is refreshed last (:5597, :5629-5630).
        std::optional<int> last;
        for (int position = battle::kPartySlots - 1; position >= 0; --position) {
            if (!port.steps[stage].at(battle::BattlerSlot::character(position)).actor &&
                port.steps[stage].equipmentChangeFlags[static_cast<std::size_t>(position)] != 0) {
                last = position;
            }
        }
        ASSERT_TRUE(last.has_value());
        const auto at = static_cast<std::size_t>(*last);
        const ItemId weapon = port.steps[stage].inventory.weaponHands[at].item;
        const ItemId shield = port.steps[stage].inventory.shieldHands[at].item;
        const std::uint8_t status = port.steps[stage].at(battle::BattlerSlot::character(*last)).status.bytes[0];
        const std::array<std::uint8_t, 2> boosts = boosted(sheet, port.steps[stage]);
        for (const battle::PastTheRecords& after :
             {port.steps[stage + 1].pastTheRecords, check.cartridge.steps[stage + 1].pastTheRecords}) {
            EXPECT_EQ(after.recordForNoRecord.weapon, weapon);
            EXPECT_EQ(after.recordForNoRecord.shield, shield);
            EXPECT_EQ(after.recordForNoRecord.status.bytes[0], status);
            EXPECT_EQ(after.maxHpHighByteBelowTheFirst, boosts[0]);
            EXPECT_EQ(after.maxMpHighByteBelowTheFirst, boosts[1]);
        }
    });
}

// The first battle aimed at a Morph carried into a later stage of the final battle, counted from 0 (theAimedDraw()).
constexpr int kCarriedMorphAimedDraw = 0;
// Byte 26 of tile 67 of Esper Terra's sheet, which lies at the weapon of the record below the first ($7F:15FA,
// PastTheRecords::weaponBelowTheFirst); Terra's and the imp's hold 0 there.
constexpr auto kEsperTerrasWeaponPastTheRecords = static_cast<ItemId>(0x30);

// A later final-battle stage with the first slot's member carried into it under Morph and a slot empty. The stage's
// script ends in four whole frames whose look steps load Esper Terra's sheet for the first slot (btlgfx_main.asm
// :22413-22418, _c12f79 :6713-6721) before the stage's first loop step refreshes the empty slot through the record
// below the first, whose weapon is that sheet's byte (UpdateEquip battle_main.asm:2342-2348). Three ways: the
// cartridge's step, the port's, and the sheet's bytes as the cartridge holds them.
TEST_F(BattleWholeOracleTest, ALaterStagesEmptySlotIsRefreshedWithTheWeaponACarriedMorphsSheetLeaves) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const CharacterBattleSheets sheets = trace::characterSheetsOf(oracle.cartridge());
        EXPECT_EQ(leftByALoadOf(sheets, CharacterGfxId::ESPER_TERRA).weaponBelowTheFirst,
                  kEsperTerrasWeaponPastTheRecords);
        const trace::BattleScenario scenario =
            theAimedDraw(trace::BattleAim::LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot,
                         kCarriedMorphAimedDraw, content(), oracle.cartridge());
        const trace::BattleCheck check = checkedWhole(oracle, scenario);
        const trace::PortBattle& port = check.port;
        const std::optional<std::size_t> stage = firstStepWhere(port, [](const battle::BattleState& state) {
            return state.finalBattleChain && state.formation != state.startingFormation;
        });
        ASSERT_TRUE(stage.has_value());
        ASSERT_LT(*stage, check.cartridge.steps.size());
        const battle::BattleState& first = port.steps[*stage];
        ASSERT_TRUE(first.at(battle::BattlerSlot::character(0)).status.has(StatusId::MORPH));
        EXPECT_EQ(port.looks[*stage].members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
        EXPECT_EQ(check.cartridge.steps[*stage].looks.members[0].sheetLoaded, CharacterGfxId::ESPER_TERRA);
        EXPECT_EQ(first.pastTheRecords.weaponBelowTheFirst, kEsperTerrasWeaponPastTheRecords);
        EXPECT_EQ(check.cartridge.steps[*stage].pastTheRecords.weaponBelowTheFirst, kEsperTerrasWeaponPastTheRecords);
        EXPECT_EQ(first.actorLeftBelowTheRecords, std::nullopt) << "the interrupt's byte, as the frame's work left none";
    });
}

// The first battle of the sweep's draws, looked through up to kDrawsLookedThrough, whose port battle has a step at
// which `holds` holds, with that step.
struct DrawnStep {
    trace::BattleScenario scenario;
    std::size_t step = 0;
};
std::optional<DrawnStep> firstDrawnStepWhere(
    const assets::IngestedContent& content, const assets::HiRomImage& cartridge,
    const std::function<bool(const trace::PortBattle&, std::size_t)>& holds) {
    std::mt19937 rng{trace::kSweepSeed};
    for (int draw = 0; draw < kDrawsLookedThrough; ++draw) {
        trace::BattleScenario scenario =
            trace::drawBattleScenario(rng, content.text, content.monsterSprites, *content.noDanceBackground, cartridge);
        const trace::PortBattle port = trace::portBattle(scenario, content.text, content.monsterSprites, content.characterSheets);
        for (std::size_t step = 0; step + 1 < port.steps.size(); ++step) {
            if (holds(port, step)) {
                return DrawnStep{.scenario = std::move(scenario), .step = step};
            }
        }
    }
    return std::nullopt;
}

// A machine's hooks that answer nothing: a cartridge::Battle laid on that machine is never run.
class NoMachineHooks final : public cartridge::MachineHooks {
public:
    std::uint16_t enterTheBattle(std::uint16_t stackPointer) override { return stackPointer; }
    void battleProgramBegan() override {}
    void loopResumed() override {}
    void reachedTheFrameWait() override {}
    std::uint16_t endTheStep(std::uint16_t stackPointer, bool) override { return stackPointer; }
    std::uint16_t leaveTheStep(std::uint16_t stackPointer) override { return stackPointer; }
    std::uint16_t graphicsCalled(const cartridge::GraphicsCall& call) override { return call.stackPointer; }
    void soundCalled(const cartridge::SoundCall&) override {}
    std::uint16_t resetVectorReached(std::uint16_t stackPointer) override { return stackPointer; }
};

class NoBattleHooks final : public cartridge::BattleHooks {
public:
    void atTheLoopsFrameWait(const cartridge::GraphicsCall&) override {}
    void afterTheLoopsFrame() override {}
    void scriptRead(const std::vector<cartridge::ScriptCommandRead>&) override {}
    void clockRuns(bool) override {}
};

// Every cell a lay writes, by its address, with nothing written to a machine.
class LaidCells final : public cartridge::CellWriter {
public:
    void write(std::uint32_t at, std::span<const std::uint8_t> bytes, cartridge::CellWrite) override {
        for (const std::uint8_t byte : bytes) {
            laid[at++] = byte;
        }
    }
    std::uint8_t read(std::uint32_t at) override { return laid.contains(at) ? laid.at(at) : 0; }
    void layPastTheBattlesCells(std::uint32_t at, std::span<const std::uint8_t> bytes) override {
        write(at, bytes, cartridge::CellWrite::State);
    }
    std::map<std::uint32_t, std::uint8_t> laid;
};

// The registers a step's entry carries, Y $FE in status $34: no step of the first fight is entered after them.
constexpr std::uint16_t kCarriedY = 0x00FE;
constexpr std::uint8_t kCarriedStatus = 0x34;

// The loop's calls a battle's steps were entered with that the registers test lays the frame for: the first after a
// call of kCarriedY in kCarriedStatus, and the first made with overflow set.
struct LoopsCallsFound {
    std::optional<cartridge::GraphicsCall> afterTheCarriedRegisters;
    std::optional<cartridge::GraphicsCall> inOverflow;
};

// Every step of `result` but the first entered with the registers of the call the battle program made last in the
// step before, the clock's calls inside a frame wait passed over: the loop's call made with its Y and its status,
// negative and zero clear, and ExecBtlGfx's `phy` and `php` holding them in the cells read at the wait. Returns the
// loop's calls of the first step entered after a call of kCarriedY in kCarriedStatus and of the first step whose
// loop's call was made with overflow set, where they are.
LoopsCallsFound loopsCallsAfterTheCarriedRegisters(const trace::WholeBattleResult& result) {
    constexpr std::uint8_t kNegativeAndZero = 0x82;
    // Above the stack pointer the graphics program is entered with: ExecBtlGfx's long call's return, then its `php`
    // and its `phy` (battle/battle_main.asm:16370-16383).
    constexpr std::uint16_t kPhpAboveTheCall = 4;
    constexpr std::uint16_t kPhyAboveTheCall = 5;
    LoopsCallsFound found;
    EXPECT_GT(result.steps.size(), 1u);
    for (std::size_t step = 1; step < result.steps.size(); ++step) {
        const trace::CartridgeStep& reached = result.steps[step];
        std::size_t last = reached.firstCall;
        do {
            EXPECT_GT(last, 0u) << "step " << step;
            if (last == 0) {
                return found;
            }
            --last;
        } while (result.callsMadeInsideAnAnswer.contains(last));
        const cartridge::GraphicsCall& before = result.calls[last];
        const cartridge::GraphicsCall& loops = result.calls[reached.firstCall];
        const auto carriedStatus = static_cast<std::uint8_t>(before.status & ~kNegativeAndZero);
        EXPECT_EQ(loops.y, before.y) << "step " << step;
        EXPECT_EQ(loops.status, carriedStatus) << "step " << step;
        EXPECT_EQ(reached.cells[loops.stackPointer + kPhyAboveTheCall], static_cast<std::uint8_t>(before.y & 0xFF))
            << "step " << step;
        EXPECT_EQ(reached.cells[loops.stackPointer + kPhpAboveTheCall], carriedStatus) << "step " << step;
        if (!found.afterTheCarriedRegisters && before.y == kCarriedY && before.status == kCarriedStatus) {
            found.afterTheCarriedRegisters = loops;
        }
        if (!found.inOverflow && (loops.status & cartridge::kOverflowBit) != 0) {
            found.inOverflow = loops;
        }
    }
    return found;
}

// A loop step is entered with the index registers and the status of the graphics call the battle program made last
// in the step before; a call the clock makes from inside a frame wait leaves them as they were, since ExecBtlGfx pulls
// them back (`plp; ply; plx`, battle/battle_main.asm:16426-16428). From the loop's head to its frame wait nothing
// writes Y and the last load is `lda #$01`, which leaves every status bit but negative and zero as it came (:62-73),
// so ExecBtlGfx's `phy` and `php` (:16371-16372) push that call's Y and its status with negative and zero clear. At
// the wait the frame interrupt's frame is laid with the loop's Y below the status it pushes, which carries the loop's
// call's overflow: entered after a call of Y $FE in status $34, Y's two bytes are $00FE and both statuses $24; a loop
// call made with overflow set has both statuses $64. The first fight holds calls the clock makes inside a wait and no
// loop call in overflow; the sweep's first drawn battle holds a step entered after Y $FE in status $34, and the
// sweep's draws a loop call made with overflow set.
TEST_F(BattleWholeOracleTest, ALoopStepIsEnteredWithTheRegistersOfTheCallMadeLastBeforeIt) {
    OSTINATO_SKIP_WHEN_BRIEF();
    // Below the wait's stack pointer: the two statuses (the CPU's push and BattleNMI's `php`) and Y's two bytes, the
    // high byte the nearer (btlgfx_main.asm:1630-1634).
    constexpr std::array<std::uint16_t, 2> kStatusesBelowTheWait{3, 4};
    constexpr std::uint16_t kYHighBelowTheWait = 9;
    constexpr std::uint16_t kYLowBelowTheWait = 10;
    const trace::BattleScenario firstFight{.start = firstFightScenario(),
                                           .model = trace::measuredPresentationModel(kModelSeed)};
    std::optional<cartridge::GraphicsCall> afterTheCarriedRegisters;
    std::optional<cartridge::GraphicsCall> inOverflow;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::WholeBattleResult result = oracle.wholeBattle(firstFight);
        EXPECT_FALSE(result.callsMadeInsideAnAnswer.empty()) << "the first fight's clock makes no call inside a wait";
        static_cast<void>(loopsCallsAfterTheCarriedRegisters(result));
    });
    std::mt19937 rng{trace::kSweepSeed};
    for (int draw = 0; draw < kDrawsLookedThrough && (!afterTheCarriedRegisters || !inOverflow); ++draw) {
        const trace::BattleScenario drawn = trace::drawBattleScenario(rng, content().text, content().monsterSprites,
                                                                      *content().noDanceBackground, cartridge());
        trace::runOnLoop([&] {
            DamageOracle oracle{image()};
            ready(oracle);
            const LoopsCallsFound found = loopsCallsAfterTheCarriedRegisters(oracle.wholeBattle(drawn));
            if (draw == 0) {
                afterTheCarriedRegisters = found.afterTheCarriedRegisters;
            }
            if (!inOverflow) {
                inOverflow = found.inOverflow;
            }
        });
    }
    ASSERT_TRUE(afterTheCarriedRegisters.has_value())
        << "no step of the sweep's first drawn battle is entered after a call of Y $FE in status $34";
    ASSERT_TRUE(inOverflow.has_value()) << "no loop call of the sweep's draws is made with overflow set";

    const auto layTheFrame = [&](const cartridge::GraphicsCall& loopsCall, std::uint8_t pushedStatus) {
        trace::runOnLoop([&] {
            NoMachineHooks machineHooks;
            cartridge::Machine machine{image(), machineHooks};
            LaidCells cells;
            cartridge::FieldStack stack{machine, cells, [](std::uint16_t) {}};
            NoBattleHooks battleHooks;
            cartridge::Battle battle{machine, cells, stack, battleHooks, trace::danceKeptRunOf(cartridge())};
            battle.layWhatTheInterruptLeavesAtTheWait(loopsCall, true);
            const auto wait =
                static_cast<std::uint16_t>(loopsCall.stackPointer - cartridge::routines::kGraphicsProgramBytesToTheWait);
            const auto below = [&](std::uint16_t offset) { return cartridge::cells::kWorkRam + wait - offset; };
            EXPECT_EQ(wait, cartridge::routines::kLoopsFrameWaitStackPointer);
            for (const std::uint16_t offset : kStatusesBelowTheWait) {
                ASSERT_TRUE(cells.laid.contains(below(offset))) << offset;
                EXPECT_EQ(cells.laid.at(below(offset)), pushedStatus) << offset;
            }
            ASSERT_TRUE(cells.laid.contains(below(kYHighBelowTheWait)));
            ASSERT_TRUE(cells.laid.contains(below(kYLowBelowTheWait)));
            EXPECT_EQ(cells.laid.at(below(kYHighBelowTheWait)), static_cast<std::uint8_t>(loopsCall.y >> 8));
            EXPECT_EQ(cells.laid.at(below(kYLowBelowTheWait)), static_cast<std::uint8_t>(loopsCall.y & 0xFF));
        });
    };
    EXPECT_EQ(afterTheCarriedRegisters->y, kCarriedY);
    layTheFrame(*afterTheCarriedRegisters, 0x24);
    layTheFrame(*inOverflow, 0x64);
}

// TerminateBattle's `plp; rtl` (battle/battle_main.asm:153-154) leave the call the machine was given only when the
// battle's close call was made at the loop's own depth, where the `rtl` pops ExecBattle's return: the close call made
// there arms TerminateBattle's return, one made deeper, by a battle program running nested, does not.
TEST(FieldStack, TheBattleClosesOnTheFieldsStackOnlyFromTheLoopsDepth) {
    constexpr auto kLoopsDepth =
        static_cast<std::uint16_t>(cartridge::kStackPointerAtTheBattlesEnd - cartridge::kCloseCallBytesToTheEnd);
    EXPECT_EQ(kLoopsDepth, cartridge::routines::kLoopsFrameWaitStackPointer +
                               cartridge::routines::kGraphicsProgramBytesToTheWait);
    EXPECT_TRUE(cartridge::theBattleEndsOnTheFieldsStack(kLoopsDepth));
    EXPECT_FALSE(cartridge::theBattleEndsOnTheFieldsStack(static_cast<std::uint16_t>(kLoopsDepth - 10)));
    EXPECT_FALSE(cartridge::theBattleEndsOnTheFieldsStack(static_cast<std::uint16_t>(kLoopsDepth + 1)));
    EXPECT_EQ(cartridge::kStackPointerAtTheBattlesEnd, 0x15F5);
}

// A graphics call parked at and resumed goes on at the call's own return: the cartridge's battle program driven a
// host frame at a time (cartridge::BattleRun, each call that spends frames parked at and resumed on the field's stack)
// over a drawn battle that keeps a run, shown from the first tick, holds the same cells at every loop frame wait as
// the oracle's battle program answered inside each call, makes the same calls, and closes the same way; a script's
// call ($04) among them.
TEST_F(BattleWholeOracleTest, ACallParkedAndResumedGoesOnAtItsOwnReturn) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        // The first fight, with Terra's last command row past the table so the battle keeps a run; no one picks it.
        trace::BattleScenario kept{.start = firstFightScenario(), .model = trace::measuredPresentationModel(kModelSeed)};
        kept.start.cells.party.characters[static_cast<std::size_t>(CharacterPropId::TERRA)].commands.back() =
            static_cast<BattleCommandId>(battle::kCommandTableRows);
        kept.shownFromTheCartridgeAtTheStart = true;
        const trace::BattleCheck check = oracle.checkBattle(kept);
        EXPECT_EQ(check.differences, "") << trace::describe(kept);
        EXPECT_TRUE(check.port.keptARun);
        EXPECT_TRUE(check.port.shownFromTheStart);
        EXPECT_TRUE(check.port.steps.empty());
        EXPECT_EQ(check.port.handedWaits.size(), check.cartridge.steps.size());
        EXPECT_GT(check.port.handedWaits.size(), 0u);
        EXPECT_EQ(check.port.handedCourse, cartridge::HandedCourse::Ended);
        EXPECT_FALSE(check.cartridge.scripts.empty());
    });
}

// Frames for a battle whose answers spend none.
class NoFrames final : public cartridge::FrameSource {
public:
    std::vector<cartridge::Frame> openingFrames() const override { return {}; }
    std::vector<cartridge::Frame> scriptFrames(std::size_t, cartridge::ScriptTime) const override { return {}; }
    std::vector<cartridge::Frame> celebrationMenuFrames() const override { return {}; }
    std::vector<cartridge::Frame> celebrationFanfareFrames() const override { return {}; }
    bool partyRuns(std::uint64_t, bool, bool, cartridge::Frame) const override { return false; }
    std::optional<std::uint64_t> countdownRunsOutAt() const override { return std::nullopt; }
    std::optional<std::uint16_t> facingsOn(std::uint64_t) const override { return std::nullopt; }
    std::vector<battle::PlayerAction> playerActionsFinishedOn(std::uint64_t) const override { return {}; }
    bool timeStoppedByMenuOn(std::uint64_t) const override { return false; }
    std::optional<cartridge::ItemMenuChange> itemMenuChangeOn(std::uint64_t) const override { return std::nullopt; }
};

// A run is Running from its beginning. The loop's frame wait at a stack pointer whose interrupt handler reaches the
// trampolines, or that lies outside work RAM, stalls it: the console crashes there on its next interrupt, and the wait
// is answered with nothing.
TEST_F(BattleWholeOracleTest, ALoopFrameWaitTheConsoleCrashesAtStallsTheBattle) {
    constexpr auto kCrashingWait = static_cast<std::uint16_t>(
        cartridge::kTrampolinesTop + cartridge::kInterruptHandlerReachBelowItsLanding +
        cartridge::kInterruptsDeepestLandingBelowTheLoopsWait);
    constexpr std::uint16_t kWaitInTheRegisterSpace = 0x2100;
    for (const std::uint16_t wait : {kCrashingWait, kWaitInTheRegisterSpace}) {
        trace::runOnLoop([&] {
            NoMachineHooks machineHooks;
            cartridge::Machine machine{image(), machineHooks};
            LaidCells cells;
            cartridge::FieldStack stack{machine, cells, [](std::uint16_t) {}};
            NoBattleHooks battleHooks;
            cartridge::Battle battle{machine, cells, stack, battleHooks, trace::danceKeptRunOf(cartridge())};
            const NoFrames frames;
            battle.begin(frames);
            EXPECT_EQ(battle.course(), cartridge::HandedCourse::Running);
            battle.reachedTheLoopsFrameWait();
            battle.answer(cartridge::GraphicsCall{
                .command = cartridge::graphics::kOneFrame,
                .stackPointer = static_cast<std::uint16_t>(wait + cartridge::routines::kGraphicsProgramBytesToTheWait)});
            EXPECT_EQ(battle.course(), cartridge::HandedCourse::Stalled) << wait;
            EXPECT_EQ(battle.framesRun(), 0u) << wait;
            EXPECT_TRUE(cells.laid.empty()) << wait;
            battle.end();
        });
    }
}

// A machine's hooks that end a battle's run in the console's reset when the reset vector's code is reached, returning
// by the call's own return; every other find answers nothing.
class ResetHooks final : public cartridge::MachineHooks {
public:
    std::uint16_t enterTheBattle(std::uint16_t stackPointer) override { return stackPointer; }
    void battleProgramBegan() override {}
    void loopResumed() override {}
    void reachedTheFrameWait() override {}
    std::uint16_t endTheStep(std::uint16_t stackPointer, bool) override { return stackPointer; }
    std::uint16_t leaveTheStep(std::uint16_t stackPointer) override { return stackPointer; }
    std::uint16_t graphicsCalled(const cartridge::GraphicsCall& call) override { return call.stackPointer; }
    void soundCalled(const cartridge::SoundCall&) override {}
    std::uint16_t resetVectorReached(std::uint16_t stackPointer) override {
        ++reached;
        if (battle != nullptr) {
            battle->endInAReset();
        }
        return stackPointer;
    }
    cartridge::Battle* battle = nullptr;
    int reached = 0;
};

// A run that reaches the reset vector's code (`JmpReset`, field/header.asm:16-22) ends there in the console's reset:
// its escape, armed, stands in for `sei` and hands the stack pointer to the hooks, and the run's course is Reset. A
// call made long at the reset vector returns through the escape's RTL from the stack pointer it was handed.
TEST_F(BattleWholeOracleTest, ARunThatReachesTheResetVectorEndsInAReset) {
    trace::runOnLoop([&] {
        ResetHooks machineHooks;
        cartridge::Machine machine{image(), machineHooks};
        machine.start();
        LaidCells cells;
        cartridge::FieldStack stack{machine, cells, [](std::uint16_t) {}};
        NoBattleHooks battleHooks;
        cartridge::Battle battle{machine, cells, stack, battleHooks, trace::danceKeptRunOf(cartridge())};
        machineHooks.battle = &battle;
        const NoFrames frames;
        battle.begin(frames);
        EXPECT_EQ(battle.course(), cartridge::HandedCourse::Running);
        auto resetVector = machine.vm().bindRoutine<void(std::uint8_t, std::uint8_t, std::uint16_t)>(
            retropp::snes::rtl(cartridge::routines::kJmpReset),
            {.inputs = {retropp::snes::P, retropp::snes::DB, retropp::snes::D}, .isa = retropp::Isa::Wdc65816});
        machine.vm().escapes()[cartridge::routines::kJmpResetKey].armed(true);
        resetVector(cartridge::routines::kFieldCallStatus, cartridge::routines::kFieldDataBank,
                    cartridge::routines::kFieldDirectPage);
        machine.vm().escapes()[cartridge::routines::kJmpResetKey].armed(false);
        EXPECT_EQ(machineHooks.reached, 1);
        EXPECT_EQ(battle.course(), cartridge::HandedCourse::Reset);
        battle.end();
    });
}

// A loop step hands its state out at the start of its own frame, where the frame interrupt's byte stands below the
// records: the routine checks lay the frame's work themselves, the intake's among them. The step is one the draws
// say holds a byte the frame's work left, so the state handed out would hold it but for the reset.
TEST_F(BattleWholeOracleTest, ADrawnLoopStepBeginsAtTheInterruptsByte) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const std::optional<DrawnStep> drawn =
        firstDrawnStepWhere(content(), cartridge(), [](const trace::PortBattle& port, std::size_t step) {
            return port.steps[step].actorLeftBelowTheRecords.has_value();
        });
    ASSERT_TRUE(drawn.has_value()) << "no battle of " << kDrawsLookedThrough
                                   << " draws has a step whose frame's work left a byte below the records";
    const trace::LoopStep step = trace::loopStepOf(
        trace::portBattle(drawn->scenario, content().text, content().monsterSprites, content().characterSheets),
        drawn->step, drawn->scenario.start.byteAboveRngPosition);
    EXPECT_FALSE(step.state.actorLeftBelowTheRecords.has_value());
}

// The byte below the records a step's refresh read, three ways: the cartridge's after the step's frame work, the
// port's (the frame interrupt's, 0, where the frame's work wrote none), and `listing`, the listing's reading.
void expectLeftBelowTheRecords(const trace::BattleCheck& check, std::size_t step, std::uint8_t listing) {
    ASSERT_LT(step, check.cartridge.steps.size());
    ASSERT_LT(step, check.port.steps.size());
    EXPECT_EQ(check.cartridge.steps[step].actorLeftBelowTheRecords, listing);
    EXPECT_EQ(check.port.steps[step].actorLeftBelowTheRecords, std::optional<std::uint8_t>{listing});
}

// The first battles aimed at a run roll and at a damage-over-time action at the loop's frame wait, counted from 0
// (theAimedDraw()).
constexpr int kRunRollAimedDraw = 0;
constexpr int kDamageOverTimeAimedDraw = 0;

// A run roll on a step's frame: RandA's `jsr MultAB` (battle_main.asm:12399) at $C2:4B73 leaves its return, the
// address of its last byte, $4B75, and the low byte lands at $15DB.
TEST_F(BattleWholeOracleTest, AFramesRunRollLeavesItsByteBelowTheRecords) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::uint8_t kReturnsLowByte = 0x75;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleScenario scenario =
            theAimedDraw(trace::BattleAim::ARunRollAtTheLoopsWait, kRunRollAimedDraw, content(), oracle.cartridge());
        const trace::BattleCheck check = checkedWhole(oracle, scenario);
        const std::optional<std::size_t> step = firstStepWhere(check.port, [](const battle::BattleState& state) {
            return state.actorLeftBelowTheRecords == battle::actorTheRunRollLeaves(state.version);
        });
        ASSERT_TRUE(step.has_value()) << "the aimed battle rolls to run on no step's frame";
        EXPECT_EQ(battle::actorTheRunRollLeaves(GameVersion::US_1_1), kReturnsLowByte);
        expectLeftBelowTheRecords(check, *step, kReturnsLowByte);
    });
}

// A damage-over-time action queued on a step's frame: GetMPCost's `phx` under CreateRetalAction (:12972) pushes the
// battler's slot offset, twice its index, whose low byte lands at $15DB.
TEST_F(BattleWholeOracleTest, AFramesDamageOverTimeActionLeavesItsSlotBelowTheRecords) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleScenario scenario = theAimedDraw(trace::BattleAim::ADamageOverTimeActionAtTheLoopsWait,
                                                            kDamageOverTimeAimedDraw, content(), oracle.cartridge());
        const trace::BattleCheck check = checkedWhole(oracle, scenario);
        const auto damageOverTime = [](const std::deque<battle::Action>& list) {
            return std::count_if(list.begin(), list.end(), [](const battle::Action& action) {
                return std::holds_alternative<battle::DamageOverTime>(action);
            });
        };
        std::optional<std::size_t> step;
        std::optional<battle::BattlerSlot> queuedFor;
        for (std::size_t at = 0; at + 1 < check.port.steps.size() && !step; ++at) {
            const battle::BattleState& state = check.port.steps[at];
            for (int index = 0; index < battle::kBattlerSlots && state.actorLeftBelowTheRecords && !step; ++index) {
                const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
                if (damageOverTime(check.port.steps[at + 1].at(slot).counterActions) >
                        damageOverTime(state.at(slot).counterActions) &&
                    *state.actorLeftBelowTheRecords == battle::actorADamageOverTimeActionLeaves(slot)) {
                    step = at;
                    queuedFor = slot;
                }
            }
        }
        ASSERT_TRUE(step.has_value()) << "the aimed battle queues damage over time on no step's frame";
        expectLeftBelowTheRecords(check, *step, static_cast<std::uint8_t>(2 * queuedFor->index()));
    });
}

// A menu opening on a step's frame: BtlGfx_02's `jsr _c10286` (btlgfx_main.asm:481) and _c10286's last `jsr _c102b2`
// (:513) at $C1:02A9, whose return, $02AB, leaves its high byte at $15DB.
TEST_F(BattleWholeOracleTest, AFramesMenuOpeningLeavesItsPageBelowTheRecords) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::uint8_t kReturnsHighByte = 0x02;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const std::optional<DrawnStep> drawn =
            firstDrawnStepWhere(content(), oracle.cartridge(), [](const trace::PortBattle& port, std::size_t step) {
                const battle::BattleState& state = port.steps[step];
                for (int position = 0; position < battle::kPartySlots; ++position) {
                    const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
                    if (!state.at(slot).inBattleMenu && port.steps[step + 1].at(slot).inBattleMenu &&
                        state.actorLeftBelowTheRecords == battle::actorAMenuOpeningLeaves(state.version)) {
                        return true;
                    }
                }
                return false;
            });
        ASSERT_TRUE(drawn.has_value()) << "no battle of " << kDrawsLookedThrough << " draws opens a menu on a step's frame";
        const trace::BattleCheck check = checkedWhole(oracle, drawn->scenario);
        EXPECT_EQ(battle::actorAMenuOpeningLeaves(GameVersion::US_1_1), kReturnsHighByte);
        expectLeftBelowTheRecords(check, drawn->step, kReturnsHighByte);
    });
}

// The first battle aimed at a look's load at the loop's frame wait, counted from 0 (theAimedDraw()).
constexpr int kLookLoadAimedDraw = 0;

// A morph laid on the second party slot's member at the first step: the first loop wait's look refresh is that
// slot's (the opening leaves $7B78 at 1, _c12f79 :6701-6702, :6784), and its load of Esper Terra's sheet saves the
// data bank, $7E, at $15DB (LoadCharGfx :8531).
TEST_F(BattleWholeOracleTest, AFramesSheetLoadLeavesTheDataBankBelowTheRecords) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleScenario scenario =
            theAimedDraw(trace::BattleAim::ALookLoadAtTheLoopsWait, kLookLoadAimedDraw, content(), oracle.cartridge());
        const trace::BattleCheck check = checkedWhole(oracle, scenario);
        const std::optional<std::size_t> step = firstStepWhere(check.port, [](const battle::BattleState& state) {
            return state.actorLeftBelowTheRecords == std::optional<std::uint8_t>{battle::kActorASheetLoadLeaves};
        });
        ASSERT_TRUE(step.has_value());
        ASSERT_LT(*step + 1, check.cartridge.steps.size());
        EXPECT_EQ(check.cartridge.steps[*step + 1].looks.members[1].sheetLoaded, CharacterGfxId::ESPER_TERRA);
        expectLeftBelowTheRecords(check, *step, battle::kActorASheetLoadLeaves);
    });
}

// The first battle aimed at a look's load and a menu opening on one frame, counted from 0 (theAimedDraw()).
constexpr int kLookLoadAndMenuOpeningAimedDraw = 0;

// A look's load and a menu opening on one step's frame: the look step runs before the clock (BtlGfx_01
// btlgfx_main.asm:398, :406), so the load's data bank lands at $15DB first and the opening's returns, BtlGfx_02's
// `jsr _c10286` (:481) and _c10286's `jsr _c102b2` (:513), land over it: the opening's page stands. The aim lays a
// morph already told to the graphics program, so the step's own refresh loads it, with the member's gauge filling at
// the step's time update.
TEST_F(BattleWholeOracleTest, AFramesLookLoadAndMenuOpeningLeaveTheOpeningsByte) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        const trace::BattleScenario scenario = theAimedDraw(trace::BattleAim::ALookLoadAndAMenuOpeningOnOneFrame,
                                                            kLookLoadAndMenuOpeningAimedDraw, content(),
                                                            oracle.cartridge());
        const trace::BattleCheck check = checkedWhole(oracle, scenario);
        const std::uint8_t opening = battle::actorAMenuOpeningLeaves(GameVersion::US_1_1);
        std::optional<std::size_t> step;
        for (std::size_t at = 0; at < check.port.steps.size() && !step; ++at) {
            if (check.port.handedBelowTheRecords[at] == battle::kActorASheetLoadLeaves &&
                check.port.steps[at].actorLeftBelowTheRecords == opening) {
                step = at;
            }
        }
        ASSERT_TRUE(step.has_value()) << "no step's frame of the aimed battle both loads a sheet and opens a menu: "
                                      << trace::describe(scenario);
        ASSERT_LT(*step + 1, check.cartridge.steps.size());
        const std::size_t refreshed = check.port.looks[*step].nextLookSlot;
        EXPECT_NE(check.cartridge.steps[*step + 1].looks.members[refreshed].sheetLoaded,
                  check.cartridge.steps[*step].looks.members[refreshed].sheetLoaded);
        expectLeftBelowTheRecords(check, *step, opening);
    });
}

// Every drawn battle has a story countdown running out by trace::kCountdownLatest, the model's own as well as
// the one a model with none is given, so a battle its countdown ends plays its end out before the frame cap.
// It asks no machine, and runs in a brief run too.
TEST_F(BattleWholeOracleTest, ADrawnBattlesCountdownRunsOutByTheLatestFrame) {
    std::mt19937 rng{trace::kSweepSeed};
    for (int draw = 0; draw < kDrawnBattles; ++draw) {
        const trace::BattleScenario scenario = trace::drawBattleScenario(
            rng, content().text, content().monsterSprites, *content().noDanceBackground, cartridge());
        ASSERT_TRUE(scenario.model.timerRunsOutAt.has_value()) << "draw " << draw;
        EXPECT_LE(*scenario.model.timerRunsOutAt, trace::kCountdownLatest) << "draw " << draw;
    }
}

// A countdown running out ten frames before the frame cap, in a battle of the sweep's draws that runs past
// frame 400 on its own: the port's battle has its outcome at the end check after the countdown (CheckBattleEnd
// :11900-11904) and is stopped at the cap with its end under way, the cartridge's plays its end out, and the
// check names the frame the port's battle had its outcome on.
TEST_F(BattleWholeOracleTest, ACountdownAtTheCapsEdgeNamesThePortsOutcomeFrame) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::uint64_t kRunsPast = 400;
    constexpr std::uint64_t kRunsOutAt = 200;
    constexpr std::uint64_t kCap = 210;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        std::optional<trace::BattleScenario> found;
        for (int draw = 0; draw < kDrawnBattles && !found; ++draw) {
            trace::BattleScenario scenario = trace::drawBattleScenario(
                rng, content().text, content().monsterSprites, *content().noDanceBackground, oracle.cartridge());
            const trace::PortBattle port =
                trace::portBattle(scenario, content().text, content().monsterSprites, content().characterSheets);
            if (port.frames > kRunsPast) {
                found = std::move(scenario);
            }
        }
        ASSERT_TRUE(found.has_value()) << "no battle of " << kDrawnBattles << " drawn runs past frame " << kRunsPast;
        found->model.timerRunsOutAt = kRunsOutAt;
        found->frameCap = kCap;
        const trace::BattleCheck check = oracle.checkBattle(*found);
        EXPECT_TRUE(check.port.timedOut);
        EXPECT_TRUE(check.port.outcomeFrame.has_value());
        const std::uint64_t outcomeFrame = check.port.outcomeFrame.value_or(0);
        EXPECT_GE(outcomeFrame, kRunsOutAt);
        EXPECT_LE(outcomeFrame, kCap);
        EXPECT_TRUE(check.cartridge.ended);
        EXPECT_FALSE(check.cartridge.timedOut);
        EXPECT_EQ(check.differences, "the battle did not end within " + std::to_string(kCap) +
                                         " frames, the port's battle had its outcome at frame " +
                                         std::to_string(outcomeFrame) + "\n")
            << trace::describe(*found);
    });
}

// The aim at a seat no record holds taken from the party (trace::BattleAim::ShadowWithNoRecordWalksOff) gives the
// battle what Shadow's leaving needs, leaving the cartridge's roll (:11944-11946) its only chance: for each of eight
// seeds the aimed battle reaches the row, and its start has the Gau-may-appear bit clear (with it set the Veldt's
// setup is the one in force, and Shadow is not seated: InitBattle :7786-7792), a monster to defeat other than the
// event monster, Shadow in no record of the party played and seated with no record, and every seat Berserk but
// Umaro's.
TEST_F(BattleWholeOracleTest, AShadowSeatAimLaysWhatTheRowNeeds) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::uint32_t kSeeds = 8;
    for (std::uint32_t seed = 1; seed <= kSeeds; ++seed) {
        std::mt19937 rng{seed};
        const trace::AimedBattle drawn = trace::drawAimedBattleScenario(
            rng, content().text, content().monsterSprites, *content().noDanceBackground, cartridge(),
            trace::BattleAim::ShadowWithNoRecordWalksOff);
        EXPECT_TRUE(drawn.reached) << "seed " << seed << ": " << trace::describe(drawn.scenario);
        const trace::StartScenario& start = drawn.scenario.start;
        EXPECT_FALSE(start.start.fieldFlags.gauMayAppear()) << "seed " << seed;
        const game::Party& party = start.cells.party;
        for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
            const bool played = party.membership[r].party == party.currentParty;
            EXPECT_FALSE(played && party.characters[r].actor == CharacterPropId::SHADOW)
                << "seed " << seed << ": record " << r << " of the party played holds Shadow";
        }
        const battle::BattleState started = trace::portStart(start, content().text, content().monsterSprites);
        bool aMonsterToDefeat = false;
        bool shadowWithNoRecord = false;
        for (int index = 0; index < battle::kBattlerSlots; ++index) {
            const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
            const battle::Battler& battler = started.at(slot);
            if (slot.isMonster()) {
                aMonsterToDefeat = aMonsterToDefeat ||
                                   (battler.present && battler.monster && *battler.monster != MonsterId::EVENT);
                continue;
            }
            if (!battler.actor) {
                continue;
            }
            shadowWithNoRecord = shadowWithNoRecord || (*battler.actor == CharacterPropId::SHADOW && !battler.record);
            if (*battler.actor != CharacterPropId::UMARO) {
                EXPECT_TRUE(drawn.scenario.firstStep.statusesAdded[static_cast<std::size_t>(index)].has(StatusId::BERSERK))
                    << "seed " << seed << ": the seat in battler slot " << index << " is not Berserk";
            }
        }
        EXPECT_TRUE(aMonsterToDefeat) << "seed " << seed << ": formation " << start.start.formation.raw;
        EXPECT_TRUE(shadowWithNoRecord) << "seed " << seed << ": " << trace::describe(drawn.scenario);
    }
}

// The aim at a Morph carried into a later stage of the final battle beside an empty slot
// (trace::BattleAim::LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot) gives the battle what the row needs and
// leaves the first stage's fight to the cartridge: for each of eight seeds the aimed battle reaches the row, and its start
// is the final battle's first stage with no colosseum, a line of trace::kFinalLineLeast records, all four seated at the
// first stage, so a member taken out at the stage's end leaves a slot the next stage cannot fill (InitParty
// :7721-7747); the first seated record standing at its full HP, the three others at 1 HP; the Morph laid on the member
// in the first party slot; and every seat Berserk but Umaro's.
TEST_F(BattleWholeOracleTest, ACarriedMorphAimLaysWhatTheRowNeeds) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::uint32_t kSeeds = 8;
    for (std::uint32_t seed = 1; seed <= kSeeds; ++seed) {
        std::mt19937 rng{seed};
        const trace::AimedBattle drawn = trace::drawAimedBattleScenario(
            rng, content().text, content().monsterSprites, *content().noDanceBackground, cartridge(),
            trace::BattleAim::LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot);
        EXPECT_TRUE(drawn.reached) << "seed " << seed << ": " << trace::describe(drawn.scenario);
        const trace::StartScenario& start = drawn.scenario.start;
        EXPECT_EQ(start.start.formation.raw, FormationRef::of(kFinalBattleFormations[0]).raw) << "seed " << seed;
        EXPECT_FALSE(start.start.colosseum.has_value()) << "seed " << seed;
        EXPECT_EQ(start.start.finalBattleOrder.size(), trace::kFinalLineLeast) << "seed " << seed;
        const battle::BattleState started = trace::portStart(start, content().text, content().monsterSprites);
        std::vector<std::size_t> seated;
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::Battler& member = started.at(battle::BattlerSlot::character(position));
            if (member.record) {
                seated.push_back(*member.record);
            }
            if (member.actor && *member.actor != CharacterPropId::UMARO) {
                EXPECT_TRUE(
                    drawn.scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)].has(StatusId::BERSERK))
                    << "seed " << seed << ": the seat in party slot " << position << " is not Berserk";
            }
        }
        ASSERT_EQ(seated.size(), trace::kFinalLineLeast) << "seed " << seed << ": " << trace::describe(drawn.scenario);
        const game::Party& party = start.cells.party;
        const game::CharacterRecord& first = party.characters[seated[0]];
        EXPECT_GE(first.maxHp, 1) << "seed " << seed;
        EXPECT_EQ(first.hp, first.maxHp) << "seed " << seed;
        EXPECT_FALSE(first.status.hasAny(battle::kFallen)) << "seed " << seed;
        for (std::size_t other = 1; other < seated.size(); ++other) {
            EXPECT_EQ(party.characters[seated[other]].hp, 1)
                << "seed " << seed << ": seated record " << seated[other] << ", place " << other << " in the line";
        }
        ASSERT_TRUE(drawn.scenario.firstStep.morph.has_value()) << "seed " << seed;
        EXPECT_EQ(drawn.scenario.firstStep.morph->member.index(), battle::BattlerSlot::character(0).index())
            << "seed " << seed;
    }
}

// Of the field's formations, SrBehemoth's alone holds a monster whose counterattack changes the formation to one that
// leaves the monster's own slot empty: once he has fallen, his counterattack script changes to the formation of the
// undead SrBehemoth (ai_script.asm:5338-5346), whose first slot is empty. Kefka's field formations are on the list of
// every scripted change too, though his changes, on his turn and behind battles the field never starts (:5365-5376),
// leave no slot of his empty.
TEST_F(BattleWholeOracleTest, OnlySrBehemothsCounterattackLeavesHisSlotEmpty) {
    const auto number = [](FormationId id) { return static_cast<int>(id); };
    EXPECT_TRUE(getFormation(FormationId::SRBEHEMOTH_UNDEAD).slotEmpty(0));
    EXPECT_EQ(trace::fieldFormationsWhoseCounterattackScriptsEmptyTheirSlot(),
              (std::vector<int>{number(FormationId::SRBEHEMOTH)}));
    EXPECT_EQ(trace::fieldFormationsWhoseScriptsChangeTheFormation(),
              (std::vector<int>{number(FormationId::SRBEHEMOTH), number(FormationId::KEFKA_1),
                                number(FormationId::KEFKA_1_2)}));
}

TEST_F(BattleWholeOracleTest, DrawnBattlesAreThePorts) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::map<std::string_view, int> reached;
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        ready(oracle);
        std::mt19937 rng{trace::kSweepSeed};
        for (int draw = 0; draw < kDrawnBattles; ++draw) {
            const trace::BattleScenario scenario =
                trace::drawBattleScenario(rng, content().text, content().monsterSprites, *content().noDanceBackground,
                                          oracle.cartridge());
            const trace::BattleCheck check = oracle.checkBattle(scenario);
            EXPECT_EQ(check.differences, "") << "draw " << draw << ": " << trace::describe(scenario);
            if (check.differences.empty()) {
                for (const std::string_view row : trace::battleReached(scenario, check)) {
                    ++reached[row];
                }
            }
        }
        for (const std::string_view row : trace::battleReachRows()) {
            if (reached[row] > 0) {
                continue;
            }
            const std::optional<trace::BattleAim> aim = trace::aimFor(row);
            if (!aim) {
                continue;
            }
            const trace::AimedBattle drawn =
                trace::drawAimedBattleScenario(rng, content().text, content().monsterSprites,
                                               *content().noDanceBackground, oracle.cartridge(), *aim,
                                               trace::measuredStartFor(*aim, oracle.cartridge()));
            if (!drawn.reached) {
                ADD_FAILURE() << "no battle of " << trace::kAimTries << " aimed at " << row << " reached it";
                continue;
            }
            const trace::BattleCheck check = oracle.checkBattle(drawn.scenario);
            EXPECT_EQ(check.differences, "") << "aimed at " << row << ": " << trace::describe(drawn.scenario);
            if (check.differences.empty()) {
                for (const std::string_view taken : trace::battleReached(drawn.scenario, check)) {
                    ++reached[taken];
                }
            }
        }
    });
    for (const std::string_view row : trace::battleReachRows()) {
        EXPECT_GT(reached[row], 0) << row;
    }
}


}  // namespace
}  // namespace ostinato::test
