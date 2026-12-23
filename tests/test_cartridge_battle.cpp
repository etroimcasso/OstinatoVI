// cartridge::Battle's answers taken a frame at a time: what a host that spends each frame itself leaves in the cells
// against what the answer run inside the call leaves.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "cartridge/battle.h"
#include "cartridge/calls.h"
#include "cartridge/cell_writer.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/frame/field_stack.h"
#include "cartridge/frame_source.h"
#include "cartridge/graphics_commands.h"
#include "cartridge/machine.h"
#include "cartridge/read/script.h"
#include "cartridge/routines.h"
#include "retropp/memory_region.h"
#include "scenarios/battle/start.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

// A script's own frames of each kind, before its tail.
constexpr std::size_t kOwnFrames = 2;
// The frame a story countdown runs out on.
constexpr std::uint64_t kCountdownFrame = 3;
// The facings handed on frame n: this, with n in the low byte.
constexpr std::uint16_t kFacingsOnFrameZero = 0x0100;

// The party runs on every even frame; the facings name the frame.
bool partyRunsOn(std::uint64_t frame) { return frame % 2 == 0; }
std::uint16_t facingsOn(std::uint64_t frame) { return static_cast<std::uint16_t>(kFacingsOnFrameZero | (frame & 0xFF)); }

// A script's frames: its own, with the clock called as `time` says, then the tail's.
std::vector<cartridge::Frame> scriptFramesFor(cartridge::ScriptTime time) {
    std::vector<cartridge::Frame> frames(kOwnFrames,
                                         cartridge::Frame{.clockCalled = time == cartridge::ScriptTime::Running});
    if (time == cartridge::ScriptTime::StoppedThenRunning) {
        frames.insert(frames.end(), kOwnFrames, cartridge::Frame{.clockCalled = true});
    }
    frames.insert(frames.end(), battle::kScriptTailFrames, cartridge::Frame{.clockCalled = true, .refreshesALook = true});
    return frames;
}

class Frames final : public cartridge::FrameSource {
public:
    std::vector<cartridge::Frame> openingFrames() const override { return {}; }
    std::vector<cartridge::Frame> scriptFrames(std::size_t, cartridge::ScriptTime time) const override {
        return scriptFramesFor(time);
    }
    std::vector<cartridge::Frame> celebrationMenuFrames() const override { return {}; }
    std::vector<cartridge::Frame> celebrationFanfareFrames() const override { return {}; }
    bool partyRuns(std::uint64_t frame, bool, bool, cartridge::Frame) const override { return partyRunsOn(frame); }
    std::optional<std::uint64_t> countdownRunsOutAt() const override { return kCountdownFrame; }
    std::optional<std::uint16_t> facingsOn(std::uint64_t frame) const override { return test::facingsOn(frame); }
};

// Writes straight into the machine.
class Cells final : public cartridge::CellWriter {
public:
    explicit Cells(retropp::Vm::SNES& vm) : vm_(vm) {}
    void write(std::uint32_t at, std::span<const std::uint8_t> bytes, cartridge::CellWrite) override {
        vm_.write(retropp::MemoryRegion{.at = at, .size = static_cast<std::uint32_t>(bytes.size())}, bytes);
    }
    std::uint8_t read(std::uint32_t at) override { return vm_.read(retropp::MemoryRegion{.at = at, .size = 1})[0]; }
    void layPastTheBattlesCells(std::uint32_t at, std::span<const std::uint8_t> bytes) override {
        write(at, bytes, cartridge::CellWrite::State);
    }

private:
    retropp::Vm::SNES& vm_;
};

// Hands the field-call escape and the frame work's exits to the field stack, and answers a call the clock makes
// inside a frame whole.
class Hooks final : public cartridge::MachineHooks {
public:
    std::uint16_t enterTheBattle(std::uint16_t stackPointer) override { return stack->enterTheBattle(stackPointer); }
    void battleProgramBegan() override {}
    void loopResumed() override {}
    void reachedTheFrameWait() override {}
    std::uint16_t endTheStep(std::uint16_t stackPointer, bool) override { return stackPointer; }
    std::uint16_t leaveTheStep(std::uint16_t stackPointer) override { return stack->leaveTheStep(stackPointer); }
    std::uint16_t graphicsCalled(const cartridge::GraphicsCall& call) override {
        battle->answer(call);
        static_cast<void>(battle->runTheCommandsRoutine(call));
        return call.stackPointer;
    }
    void soundCalled(const cartridge::SoundCall&) override {
        const std::uint8_t none = 0;
        machine->vm().write(
            retropp::MemoryRegion{.at = cartridge::cells::kWorkRam | cartridge::routines::kSoundCommandCell, .size = 1},
            std::span<const std::uint8_t>(&none, 1));
    }
    std::uint16_t resetVectorReached(std::uint16_t stackPointer) override { return stackPointer; }
    cartridge::Machine* machine = nullptr;
    cartridge::FieldStack* stack = nullptr;
    cartridge::Battle* battle = nullptr;
};

class NoBattleHooks final : public cartridge::BattleHooks {
public:
    void atTheLoopsFrameWait(const cartridge::GraphicsCall&) override {}
    void afterTheLoopsFrame() override {}
    void scriptRead(const std::vector<cartridge::ScriptCommandRead>&) override {}
    void clockRuns(bool) override {}
};

// The calls the two runs answer, and the queue each script call finds.
struct Call {
    cartridge::GraphicsCall call;
    std::vector<std::uint8_t> queue;
    bool theLoopsWait = false;
    // How battle time runs on a script's own frames.
    cartridge::ScriptTime time = cartridge::ScriptTime::Running;
};

// The loop's frame wait at the loop's own depth; a script with no command; a formation change showing the first two
// monsters; the final battle's scroll; and the next stage's formation change after it.
std::vector<Call> calls() {
    constexpr auto kLoopsCall = static_cast<std::uint16_t>(cartridge::routines::kLoopsFrameWaitStackPointer +
                                                           cartridge::routines::kGraphicsProgramBytesToTheWait);
    constexpr std::uint8_t kEndOfQueue = 0xFF;
    constexpr std::uint8_t kFirstTwoMonsters = 0x03;
    const cartridge::GraphicsCall at{.stackPointer = kLoopsCall,
                                     .y = 0x00FF,
                                     .status = cartridge::routines::kByteWideStatus};
    const auto command = [&](std::uint8_t c) {
        cartridge::GraphicsCall call = at;
        call.command = c;
        return call;
    };
    using namespace cartridge::graphics;
    return {
        {.call = command(kOneFrame), .queue = {}, .theLoopsWait = true},
        {.call = command(kPlayBattleScript), .queue = {kEndOfQueue}},
        {.call = command(kPlayBattleScript),
         .queue = {cartridge::kFinalBattleScrollCommand, 0x00, 0x00, kFirstTwoMonsters, kEndOfQueue}},
        {.call = command(kScrollFinalBattle), .queue = {}},
        {.call = command(kPlayBattleScript),
         .queue = {cartridge::kFinalBattleScrollCommand, cartridge::kNextStageBit, 0x00, kFirstTwoMonsters,
                   kEndOfQueue},
         .time = cartridge::ScriptTime::StoppedThenRunning},
    };
}

// How a run answers each call.
enum class Driver { InsideTheCall, AFrameAtATime };

// The battle's work RAM after a machine started from power-on answers calls() through `driver`, and the frames run.
struct Answered {
    std::vector<std::uint8_t> workRam;
    std::uint64_t framesRun = 0;
};

Answered answered(std::span<const std::uint8_t> image, const assets::IngestedContent& content, Driver driver) {
    Answered run;
    trace::runOnLoop([&] {
        Hooks hooks;
        cartridge::Machine machine{image, hooks};
        machine.start();
        Cells cells{machine.vm()};
        cartridge::FieldStack stack{machine, cells, [](std::uint16_t) {}};
        NoBattleHooks battleHooks;
        cartridge::Battle battle{machine, cells, stack, battleHooks,
                                 trace::danceKeptRunOf(assets::HiRomImage{image})};
        battle.useMonsterSprites(content.monsterSprites);
        hooks.machine = &machine;
        hooks.stack = &stack;
        hooks.battle = &battle;
        const Frames frames;
        if (driver == Driver::InsideTheCall) {
            battle.begin(frames);
        } else {
            battle.begin();
        }
        machine.vm().escapes()[cartridge::routines::kGraphicsKey].armed(true);
        machine.vm().escapes()[cartridge::routines::kSoundKey].armed(true);
        stack.runOnTheFieldsStack([&] {
            for (const Call& c : calls()) {
                if (!c.queue.empty()) {
                    cells.write(cartridge::cells::kQueue, c.queue, cartridge::CellWrite::State);
                }
                if (c.theLoopsWait) {
                    battle.reachedTheLoopsFrameWait();
                }
                if (driver == Driver::InsideTheCall) {
                    battle.answer(c.call);
                    continue;
                }
                const cartridge::Battle::Answer answer = battle.take(c.call);
                std::vector<cartridge::Frame> spent;
                if (answer == cartridge::Battle::Answer::TheLoopsWait) {
                    spent = {cartridge::Frame{.clockCalled = true}};
                } else if (answer == cartridge::Battle::Answer::AScript) {
                    spent = scriptFramesFor(c.time);
                }
                for (cartridge::Frame frame : spent) {
                    frame.partyRuns = partyRunsOn(battle.framesRun());
                    frame.countdownRunsOut = battle.framesRun() == kCountdownFrame;
                    frame.facings = facingsOn(battle.framesRun());
                    battle.spend(frame);
                }
                battle.finish();
            }
        });
        machine.vm().escapes()[cartridge::routines::kSoundKey].armed(false);
        machine.vm().escapes()[cartridge::routines::kGraphicsKey].armed(false);
        run.framesRun = battle.framesRun();
        battle.end();
        constexpr std::uint32_t kWorkRamSize = 0x20000;
        run.workRam = machine.vm().read(retropp::MemoryRegion{.at = cartridge::cells::kWorkRam, .size = kWorkRamSize});
    });
    return run;
}

class CartridgeBattleTest : public ::testing::Test {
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

private:
    static inline std::vector<std::uint8_t>* image_ = nullptr;
    static inline assets::IngestedContent* content_ = nullptr;
};

// A host that takes each answer at its call, spends its frames one at a time with the interrupt's facts its own, and
// finishes it, leaves every cell of work RAM as the answer run inside the call from a FrameSource answering the same
// facts: the loop's frame wait with its frame on the loop's frame, a script with frames of its own and a tail, a
// formation change laid before the tail, the final battle's scroll, and the next stage laid at the first frame with
// the clock after it.
TEST_F(CartridgeBattleTest, TakeSpendAndFinishWriteWhatAnswerWrites) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const Answered inside = answered(image(), content(), Driver::InsideTheCall);
    const Answered aFrameAtATime = answered(image(), content(), Driver::AFrameAtATime);
    // The wait's one frame; two running scripts' own frames and tails; the scrolled script's stopped and running own
    // frames and its tail.
    constexpr std::uint64_t kFramesSpent = 1 + 2 * (kOwnFrames + battle::kScriptTailFrames) +
                                           (2 * kOwnFrames + battle::kScriptTailFrames);
    EXPECT_EQ(inside.framesRun, kFramesSpent);
    EXPECT_EQ(aFrameAtATime.framesRun, kFramesSpent);
    ASSERT_EQ(inside.workRam.size(), aFrameAtATime.workRam.size());
    std::size_t differing = 0;
    std::optional<std::size_t> first;
    for (std::size_t at = 0; at < inside.workRam.size(); ++at) {
        if (inside.workRam[at] != aFrameAtATime.workRam[at]) {
            ++differing;
            first = first.value_or(at);
        }
    }
    EXPECT_EQ(differing, 0u) << "first at $" << std::hex << (cartridge::cells::kWorkRam + first.value_or(0));
}

}  // namespace
}  // namespace ostinato::test
