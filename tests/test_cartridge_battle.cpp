// cartridge::Battle's answers taken a frame at a time: what a host that spends each frame itself leaves in the cells
// against what the answer run inside the call leaves.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/action_queue.h"
#include "battle/battle_end.h"
#include "battle/battle_hooks.h"
#include "battle/battle_sim.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/command_executor.h"
#include "battle/items_obtained.h"
#include "battle/player_intake.h"
#include "cartridge/battle.h"
#include "cartridge/calls.h"
#include "cartridge/cell_writer.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/frame/field_stack.h"
#include "cartridge/frame_source.h"
#include "cartridge/graphics_commands.h"
#include "cartridge/read/monster_names.h"
#include "cartridge/lay/script_places.h"
#include "cartridge/lay/state_layer.h"
#include "cartridge/machine.h"
#include "cartridge/machine_cells.h"
#include "cartridge/read/script.h"
#include "cartridge/routines.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/formation_id.h"
#include "party_test_support.h"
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
    std::vector<battle::PlayerAction> playerActionsFinishedOn(std::uint64_t) const override { return {}; }
    bool timeStoppedByMenuOn(std::uint64_t) const override { return false; }
    std::optional<cartridge::ItemMenuChange> itemMenuChangeOn(std::uint64_t) const override { return std::nullopt; }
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
                } else if (answer == cartridge::Battle::Answer::TheScroll) {
                    // The scroll's frames call no clock (BtlGfx_0c :135).
                    spent.assign(static_cast<std::size_t>(battle::kFramesFromTheScrollToTheNextStage),
                                 cartridge::Frame{.clockCalled = false});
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
    // The wait's one frame; two running scripts' own frames and tails; the scroll's frames and the one the next
    // stage's start crosses; the scrolled script's stopped and running own frames and its tail.
    constexpr std::uint64_t kFramesSpent = 1 + 2 * (kOwnFrames + battle::kScriptTailFrames) +
                                           battle::kFramesFromTheScrollToTheNextStage +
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

// A battle's state laid over a machine whose battle program holds its own action list keeps each action the list
// holds in the slot the battle program gave it, and gives an action the list does not hold yet the highest slot no
// list uses, as AddToQueue hands it out (:12815-12826): the first member's two turn actions in slots 125 and 123 stay
// there, and a third follows them in slot 127.
TEST_F(CartridgeBattleTest, ALayOverAMachinesOwnListsKeepsTheirSlots) {
    constexpr std::uint8_t kFirstHeld = 125;
    constexpr std::uint8_t kSecondHeld = 123;
    constexpr std::uint8_t kHighestFree = 127;
    constexpr std::uint32_t kBattlerHeads = 2 * battle::kBattlerSlots;
    battle::BattleHooks battleHooks;
    battle::CommandExecutor executor(battleHooks, content().text, content().monsterSprites);
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::LOBO);
    const battle::BattleSim sim(start, battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE}).party, {},
                                content().text, content().monsterSprites, executor);
    battle::BattleState state = sim.state();
    state.immediateActions.clear();
    for (battle::Battler& battler : state.battlers) {
        battler.actions.clear();
        battler.counterActions.clear();
    }
    state.topActionSlot.holder.reset();
    const std::array<std::uint8_t, 3> attacks{1, 2, 3};
    for (const std::uint8_t attack : attacks) {
        state.at(battle::BattlerSlot::character(0)).actions.push_back(battle::CommandAction{.attack = AttackId{attack}});
    }

    std::vector<std::uint8_t> links;
    std::vector<std::uint8_t> heads;
    std::vector<std::uint8_t> commandWords;
    trace::runOnLoop([&] {
        Hooks hooks;
        cartridge::Machine machine{image(), hooks};
        machine.start();
        retropp::Vm::SNES& vm = machine.vm();
        const auto writeRun = [&](std::uint32_t at, std::uint32_t count, std::uint8_t byte) {
            const std::vector<std::uint8_t> bytes(count, byte);
            vm.write(retropp::MemoryRegion{.at = at, .size = count}, bytes);
        };
        // The battle program's own list: every slot free, every list empty, but the first member's two actions.
        using namespace cartridge::cells;
        writeRun(kActionNext, kActionSlots, kFreeSlot);
        writeRun(kFirstAction, kBattlerHeads, kFreeSlot);
        writeRun(kFirstImmediateAction, 1, kFreeSlot);
        writeRun(kFirstAction, 1, kFirstHeld);
        writeRun(kActionNext + kFirstHeld, 1, kSecondHeld);
        writeRun(kActionNext + kSecondHeld, 1, kSecondHeld);

        cartridge::MachineCells cells{machine};
        const cartridge::ScriptPlaces places{content().aiScriptPointers};
        cartridge::StateLayer layer{cells, places};
        cells.beginALay();
        layer.writeBattleState(state);
        links = vm.read(retropp::MemoryRegion{.at = kActionNext, .size = kActionSlots});
        heads = vm.read(retropp::MemoryRegion{.at = kFirstAction, .size = 1});
        commandWords = vm.read(retropp::MemoryRegion{.at = kActionCommand, .size = 2 * kActionSlots});
    });

    ASSERT_EQ(heads.size(), 1u);
    EXPECT_EQ(heads[0], kFirstHeld);
    EXPECT_EQ(links[kFirstHeld], kSecondHeld);
    EXPECT_EQ(links[kSecondHeld], kHighestFree);
    EXPECT_EQ(links[kHighestFree], kHighestFree);
    EXPECT_EQ(commandWords[2 * kFirstHeld + 1], attacks[0]);
    EXPECT_EQ(commandWords[2 * kSecondHeld + 1], attacks[1]);
    EXPECT_EQ(commandWords[2 * kHighestFree + 1], attacks[2]);
}

// A free top slot keeps the targets its last holder stored, which a Jump's ready stance reads (_gaugefull :5776-5780),
// on the cartridge and in the port alike: laid over a machine that holds its own lists, slot 127's two bytes are the
// port's top slot's targets, as they are into a fresh machine.
TEST_F(CartridgeBattleTest, AFreeTopSlotsTargetsAreLaidOverAMachinesOwnLists) {
    constexpr std::uint8_t kTopSlot = 127;
    constexpr std::uint8_t kPartyByte = 0x04;
    constexpr std::uint8_t kMonstersByte = 0xA1;
    constexpr std::uint32_t kBattlerHeads = 2 * battle::kBattlerSlots;
    battle::BattleHooks battleHooks;
    battle::CommandExecutor executor(battleHooks, content().text, content().monsterSprites);
    battle::BattleStart start;
    start.formation = FormationRef::of(FormationId::LOBO);
    const battle::BattleSim sim(start, battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE}).party, {},
                                content().text, content().monsterSprites, executor);
    battle::BattleState state = sim.state();
    state.immediateActions.clear();
    for (battle::Battler& battler : state.battlers) {
        battler.actions.clear();
        battler.counterActions.clear();
    }
    state.topActionSlot.holder.reset();
    state.topActionSlot.targets = battle::BattlerSet{BattleSlotMask(kPartyByte), BattleSlotMask(kMonstersByte)};

    std::vector<std::uint8_t> topSlotTargets;
    trace::runOnLoop([&] {
        Hooks hooks;
        cartridge::Machine machine{image(), hooks};
        machine.start();
        retropp::Vm::SNES& vm = machine.vm();
        const auto writeRun = [&](std::uint32_t at, std::uint32_t count, std::uint8_t byte) {
            const std::vector<std::uint8_t> bytes(count, byte);
            vm.write(retropp::MemoryRegion{.at = at, .size = count}, bytes);
        };
        using namespace cartridge::cells;
        writeRun(kActionNext, kActionSlots, kFreeSlot);
        writeRun(kFirstAction, kBattlerHeads, kFreeSlot);
        writeRun(kFirstImmediateAction, 1, kFreeSlot);
        writeRun(kActionTargets + 2 * kTopSlot, 2, 0);

        cartridge::MachineCells cells{machine};
        const cartridge::ScriptPlaces places{content().aiScriptPointers};
        cartridge::StateLayer layer{cells, places};
        cells.beginALay();
        layer.writeBattleState(state);
        topSlotTargets = vm.read(retropp::MemoryRegion{.at = kActionTargets + 2 * kTopSlot, .size = 2});
    });

    EXPECT_EQ(topSlotTargets, (std::vector<std::uint8_t>{kPartyByte, kMonstersByte}));
}


// The actions the player finishes, by the frame they are finished on.
using ActionsByFrame = std::map<std::uint64_t, std::vector<battle::PlayerAction>>;

// Frames as Frames gives them, with the player's actions by frame.
class PlayedFrames final : public cartridge::FrameSource {
public:
    explicit PlayedFrames(ActionsByFrame finished) : finished_(std::move(finished)) {}
    std::vector<cartridge::Frame> openingFrames() const override { return {}; }
    std::vector<cartridge::Frame> scriptFrames(std::size_t, cartridge::ScriptTime time) const override {
        return scriptFramesFor(time);
    }
    std::vector<cartridge::Frame> celebrationMenuFrames() const override { return {}; }
    std::vector<cartridge::Frame> celebrationFanfareFrames() const override { return {}; }
    bool partyRuns(std::uint64_t frame, bool, bool, cartridge::Frame) const override { return partyRunsOn(frame); }
    std::optional<std::uint64_t> countdownRunsOutAt() const override { return std::nullopt; }
    std::optional<std::uint16_t> facingsOn(std::uint64_t frame) const override { return test::facingsOn(frame); }
    std::vector<battle::PlayerAction> playerActionsFinishedOn(std::uint64_t frame) const override {
        const auto found = finished_.find(frame);
        return found == finished_.end() ? std::vector<battle::PlayerAction>{} : found->second;
    }
    bool timeStoppedByMenuOn(std::uint64_t) const override { return false; }
    std::optional<cartridge::ItemMenuChange> itemMenuChangeOn(std::uint64_t) const override { return std::nullopt; }

private:
    ActionsByFrame finished_;
};

// The player's records ($2BAE-$2BCD) and the one the battle program reads next ($3A6A) as a clock is about to run, and
// the frame it runs on.
struct RecordsAtAClock {
    std::uint64_t frame = 0;
    std::vector<std::uint8_t> records;
    std::uint8_t next = 0;
    // The menus' time stop ($2F41), the four equipment-change flags ($2F30-$2F33), the eight hands' records ($2B86-$2BAD)
    // and the inventory's first record ($2686).
    std::uint8_t timeStopped = 0;
    std::vector<std::uint8_t> equipmentChanged;
    std::vector<std::uint8_t> hands;
    std::vector<std::uint8_t> firstInventoryRecord;
};

class RecordsHooks final : public cartridge::BattleHooks {
public:
    void atTheLoopsFrameWait(const cartridge::GraphicsCall&) override {}
    void afterTheLoopsFrame() override {}
    void scriptRead(const std::vector<cartridge::ScriptCommandRead>&) override {}
    void clockRuns(bool running) override {
        if (!running) {
            return;
        }
        using namespace cartridge::cells;
        constexpr std::uint32_t kRecordsSize = kPlayerRecordCount * kPlayerRecordSize;
        // The frame is counted run as its clock comes.
        retropp::Vm::SNES& vm = machine->vm();
        constexpr std::uint32_t kHandsSize = 2 * battle::kPartySlots * kHandItemSize;
        clocks.push_back({.frame = battle->framesRun() - 1,
                          .records = vm.read(retropp::MemoryRegion{.at = kPlayerRecords, .size = kRecordsSize}),
                          .next = vm.read(retropp::MemoryRegion{.at = kRecordsNext, .size = 1})[0],
                          .timeStopped = vm.read(retropp::MemoryRegion{.at = kTimeStoppedByMenu, .size = 1})[0],
                          .equipmentChanged = vm.read(retropp::MemoryRegion{.at = kEquipmentChanged,
                                                                             .size = battle::kPartySlots}),
                          .hands = vm.read(retropp::MemoryRegion{.at = kWeaponHands, .size = kHandsSize}),
                          .firstInventoryRecord = vm.read(retropp::MemoryRegion{.at = kInventoryRecords,
                                                                                 .size = battle::kItemRecordBytes})});
    }
    cartridge::Machine* machine = nullptr;
    cartridge::Battle* battle = nullptr;
    std::vector<RecordsAtAClock> clocks;
};

// No record waits, and the battle program reads the first place next.
std::vector<std::uint8_t> noRecordWaiting() {
    std::vector<std::uint8_t> records(cartridge::cells::kPlayerRecordCount * cartridge::cells::kPlayerRecordSize, 0xFF);
    return records;
}

// The records as each clock was about to run, after a machine started from power-on, with `records` laid into the
// player's records and the place `next` ($3A6A's offset) read next, answers `answered` through `driver` with the
// player finishing `finished`.
std::vector<RecordsAtAClock> recordsAtTheClocks(std::span<const std::uint8_t> image, const assets::IngestedContent& content,
                                                std::span<const Call> answered, Driver driver,
                                                const ActionsByFrame& finished, std::span<const std::uint8_t> records,
                                                std::uint8_t next = 0, const std::set<std::uint64_t>& timeStops = {},
                                                const std::map<std::uint64_t, cartridge::ItemMenuChange>& trades = {}) {
    std::vector<RecordsAtAClock> clocks;
    trace::runOnLoop([&] {
        Hooks hooks;
        cartridge::Machine machine{image, hooks};
        machine.start();
        Cells cells{machine.vm()};
        cartridge::FieldStack stack{machine, cells, [](std::uint16_t) {}};
        RecordsHooks battleHooks;
        cartridge::Battle battle{machine, cells, stack, battleHooks, trace::danceKeptRunOf(assets::HiRomImage{image})};
        battle.useMonsterSprites(content.monsterSprites);
        hooks.machine = &machine;
        hooks.stack = &stack;
        hooks.battle = &battle;
        battleHooks.machine = &machine;
        battleHooks.battle = &battle;
        cells.write(cartridge::cells::kPlayerRecords, records, cartridge::CellWrite::State);
        const std::array<std::uint8_t, 1> readNext{next};
        cells.write(cartridge::cells::kRecordsNext, readNext, cartridge::CellWrite::State);
        const PlayedFrames frames{finished};
        if (driver == Driver::InsideTheCall) {
            battle.begin(frames);
        } else {
            battle.begin();
        }
        machine.vm().escapes()[cartridge::routines::kGraphicsKey].armed(true);
        machine.vm().escapes()[cartridge::routines::kSoundKey].armed(true);
        stack.runOnTheFieldsStack([&] {
            for (const Call& c : answered) {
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
                    if (const auto found = finished.find(battle.framesRun()); found != finished.end()) {
                        frame.playerActions = found->second;
                    }
                    frame.timeStoppedByMenu = timeStops.contains(battle.framesRun());
                    if (const auto found = trades.find(battle.framesRun()); found != trades.end()) {
                        frame.itemMenuChange = found->second;
                    }
                    battle.spend(frame);
                }
                battle.finish();
            }
        });
        machine.vm().escapes()[cartridge::routines::kSoundKey].armed(false);
        machine.vm().escapes()[cartridge::routines::kGraphicsKey].armed(false);
        battle.end();
        clocks = battleHooks.clocks;
    });
    return clocks;
}

// The second member fights the first monster: the record the battle menus write for it (btlgfx_main.asm:17247-17253),
// its slot, command, attack, the party's and the monsters' targets, and X-Magic's second attack and targets.
battle::PlayerAction secondMemberFights() {
    return battle::PlayerAction{.character = battle::BattlerSlot::character(1),
                                .command = BattleCommandId::FIGHT,
                                .targets = battle::BattlerSet::of(battle::BattlerSlot::monster(0))};
}
constexpr std::array<std::uint8_t, cartridge::cells::kPlayerRecordSize> kSecondMemberFightsRecord{1, 0x00, 0x00, 0x00,
                                                                                                  0x01, 0x00, 0x00, 0x00};

// The record at the `place`th place of the records read at a clock.
std::vector<std::uint8_t> recordAt(const RecordsAtAClock& clock, std::size_t place) {
    const auto at = clock.records.begin() + static_cast<std::ptrdiff_t>(place * cartridge::cells::kPlayerRecordSize);
    return {at, at + cartridge::cells::kPlayerRecordSize};
}

// A record the player finishes on one of a script's own frames is in the player's records as that frame begins, where
// the battle program reads next, before the frame's clock takes it in (UpdateBattleTime battle_main.asm:2671): the
// battle menus write it inside that frame's interrupt, whatever call the battle is in. The frame source hands it.
TEST_F(CartridgeBattleTest, ARecordFinishedOnAScriptsFrameIsTakenInByThatFramesClock) {
    const std::vector<Call> script{calls()[1]};
    const ActionsByFrame finished{{0, {secondMemberFights()}}};
    const std::vector<RecordsAtAClock> clocks =
        recordsAtTheClocks(image(), content(), script, Driver::InsideTheCall, finished, noRecordWaiting());
    ASSERT_FALSE(clocks.empty());
    EXPECT_EQ(clocks.front().frame, 0u);
    EXPECT_EQ(clocks.front().next, 0u);
    const std::vector<std::uint8_t> expected(kSecondMemberFightsRecord.begin(), kSecondMemberFightsRecord.end());
    EXPECT_EQ(recordAt(clocks.front(), 0), expected);
}

// A name update spends one frame and copies the name data into the names last drawn when the data differs from them
// and no menu window is open (UpdateMonsterNames btlgfx_main.asm:321-349); it spends none when they match or a window
// is open; and the record a menu's command lands as closes the window and copies the data as the window closes
// (:9434-9439).
TEST_F(CartridgeBattleTest, ANameUpdateSpendsAFrameWhenTheNamesChangedAndNoWindowIsOpen) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        Hooks hooks;
        cartridge::Machine machine{image(), hooks};
        machine.start();
        Cells cells{machine.vm()};
        cartridge::FieldStack stack{machine, cells, [](std::uint16_t) {}};
        NoBattleHooks battleHooks;
        cartridge::Battle battle{machine, cells, stack, battleHooks, trace::danceKeptRunOf(assets::HiRomImage{image()})};
        battle.useMonsterSprites(content().monsterSprites);
        hooks.machine = &machine;
        hooks.stack = &stack;
        hooks.battle = &battle;
        const Frames frames;
        battle.begin(frames);
        machine.vm().escapes()[cartridge::routines::kGraphicsKey].armed(true);
        machine.vm().escapes()[cartridge::routines::kSoundKey].armed(true);
        stack.runOnTheFieldsStack([&] {
            using namespace cartridge::graphics;
            using cartridge::cells::kMonsterNameData;
            using cartridge::cells::kMonsterNamesDrawn;
            constexpr auto kLoopsCall = static_cast<std::uint16_t>(cartridge::routines::kLoopsFrameWaitStackPointer +
                                                                   cartridge::routines::kGraphicsProgramBytesToTheWait);
            const auto callOf = [&](std::uint8_t command) {
                return cartridge::GraphicsCall{.command = command,
                                               .stackPointer = kLoopsCall,
                                               .y = 0x00FF,
                                               .status = cartridge::routines::kByteWideStatus};
            };
            const auto drawn = [&] {
                return machine.vm().read(
                    retropp::MemoryRegion{.at = kMonsterNamesDrawn, .size = cartridge::cells::kMonsterNameDataBytes});
            };
            // Two guards and a Lobo listed: names $0019 and $0000, two and one alive.
            std::vector<std::uint8_t> names{0x19, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF,
                                            0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00};
            cells.write(kMonsterNameData, names, cartridge::CellWrite::State);
            EXPECT_NE(drawn(), names) << "the buffer holds the power-on zeros";

            EXPECT_EQ(battle.answer(callOf(kRefreshMonsterNames)), cartridge::Battle::Answer::ANamesRedraw);
            EXPECT_EQ(battle.framesRun(), 1u);
            EXPECT_EQ(drawn(), names);
            EXPECT_EQ(battle.answer(callOf(kRefreshMonsterNames)), cartridge::Battle::Answer::None);
            EXPECT_EQ(battle.framesRun(), 1u);

            // A menu window opens; a guard falls; the update draws nothing while the window is open.
            EXPECT_EQ(battle.answer(callOf(kOpenMenu)), cartridge::Battle::Answer::None);
            names[8] = 0x01;
            cells.write(kMonsterNameData, names, cartridge::CellWrite::State);
            EXPECT_EQ(battle.answer(callOf(kRefreshMonsterNames)), cartridge::Battle::Answer::None);
            EXPECT_EQ(battle.framesRun(), 1u);
            EXPECT_NE(drawn(), names);

            // The command lands on the loop's wait's frame: the window closes and the names are drawn again.
            battle.reachedTheLoopsFrameWait();
            EXPECT_EQ(battle.take(callOf(kOneFrame)), cartridge::Battle::Answer::TheLoopsWait);
            battle.spend(cartridge::Frame{.clockCalled = true, .playerActions = {secondMemberFights()}});
            battle.finish();
            EXPECT_EQ(drawn(), names);
            EXPECT_EQ(battle.answer(callOf(kRefreshMonsterNames)), cartridge::Battle::Answer::None);

            // A menu the battle closes ($03) closes the window too, and its closing draws the names again.
            EXPECT_EQ(battle.answer(callOf(kOpenMenu)), cartridge::Battle::Answer::None);
            names[8] = 0x00;
            cells.write(kMonsterNameData, names, cartridge::CellWrite::State);
            EXPECT_EQ(battle.answer(callOf(kRefreshMonsterNames)), cartridge::Battle::Answer::None);
            EXPECT_NE(drawn(), names);
            EXPECT_EQ(battle.answer(callOf(kCloseMenu)), cartridge::Battle::Answer::None);
            EXPECT_EQ(drawn(), names);
            EXPECT_EQ(battle.framesRun(), 2u) << "the update's frame and the loop wait's, no other";
        });
        machine.vm().escapes()[cartridge::routines::kSoundKey].armed(false);
        machine.vm().escapes()[cartridge::routines::kGraphicsKey].armed(false);
        battle.end();
    });
}

// A record the player finishes on the loop's frame wait's frame is in the player's records before that frame's clock.
// The host spending the frame hands it.
TEST_F(CartridgeBattleTest, ARecordFinishedOnTheLoopsWaitIsTakenInByItsClock) {
    const std::vector<Call> wait{calls()[0]};
    const ActionsByFrame finished{{0, {secondMemberFights()}}};
    const std::vector<RecordsAtAClock> clocks =
        recordsAtTheClocks(image(), content(), wait, Driver::AFrameAtATime, finished, noRecordWaiting());
    ASSERT_EQ(clocks.size(), 1u);
    EXPECT_EQ(clocks.front().frame, 0u);
    const std::vector<std::uint8_t> expected(kSecondMemberFightsRecord.begin(), kSecondMemberFightsRecord.end());
    EXPECT_EQ(recordAt(clocks.front(), 0), expected);
}

// With four records waiting — a script's own frames with time stopped call no clock — a fifth the player finishes goes
// in after them, the ring wrapping, so into the place read next, over the oldest; the three after it stand.
TEST_F(CartridgeBattleTest, ARecordFinishedWithFourWaitingGoesOverTheOldest) {
    Call script = calls()[1];
    script.time = cartridge::ScriptTime::Stopped;
    const std::vector<Call> answered{script};
    std::vector<std::uint8_t> waiting;
    for (std::uint8_t member = 0; member < cartridge::cells::kPlayerRecordCount; ++member) {
        const std::array<std::uint8_t, cartridge::cells::kPlayerRecordSize> record{member, 0x02, member, 0x00,
                                                                                   0x02,   0x00, 0x00,   0x00};
        waiting.insert(waiting.end(), record.begin(), record.end());
    }
    const ActionsByFrame finished{{0, {secondMemberFights()}}};
    const std::vector<RecordsAtAClock> clocks =
        recordsAtTheClocks(image(), content(), answered, Driver::AFrameAtATime, finished, waiting);
    ASSERT_FALSE(clocks.empty());
    // The tail's first frame is the first with a clock.
    EXPECT_EQ(clocks.front().frame, kOwnFrames);
    EXPECT_EQ(clocks.front().next, 0u);
    const std::vector<std::uint8_t> expected(kSecondMemberFightsRecord.begin(), kSecondMemberFightsRecord.end());
    EXPECT_EQ(recordAt(clocks.front(), 0), expected);
    for (std::size_t place = 1; place < cartridge::cells::kPlayerRecordCount; ++place) {
        const auto at = waiting.begin() + static_cast<std::ptrdiff_t>(place * cartridge::cells::kPlayerRecordSize);
        EXPECT_EQ(recordAt(clocks.front(), place), std::vector<std::uint8_t>(at, at + cartridge::cells::kPlayerRecordSize))
            << "place " << place;
    }
}

// With one record waiting in the last place, which the battle program reads next, a record the player finishes goes in
// after it, the ring wrapping to the first place; the waiting record stands.
TEST_F(CartridgeBattleTest, ARecordFinishedAfterOneWaitingGoesAfterIt) {
    constexpr std::size_t kLastPlace = cartridge::cells::kPlayerRecordCount - 1;
    constexpr auto kLastPlaceOffset = static_cast<std::uint8_t>(kLastPlace * cartridge::cells::kPlayerRecordSize);
    Call script = calls()[1];
    script.time = cartridge::ScriptTime::Stopped;
    const std::vector<Call> answered{script};
    std::vector<std::uint8_t> records = noRecordWaiting();
    const std::array<std::uint8_t, cartridge::cells::kPlayerRecordSize> waiting{0, 0x02, 0x05, 0x00, 0x02, 0x00, 0x00, 0x00};
    std::copy(waiting.begin(), waiting.end(), records.begin() + kLastPlaceOffset);
    const ActionsByFrame finished{{0, {secondMemberFights()}}};
    const std::vector<RecordsAtAClock> clocks = recordsAtTheClocks(image(), content(), answered, Driver::AFrameAtATime,
                                                                   finished, records, kLastPlaceOffset);
    ASSERT_FALSE(clocks.empty());
    EXPECT_EQ(clocks.front().next, kLastPlaceOffset);
    EXPECT_EQ(recordAt(clocks.front(), kLastPlace), std::vector<std::uint8_t>(waiting.begin(), waiting.end()));
    const std::vector<std::uint8_t> expected(kSecondMemberFightsRecord.begin(), kSecondMemberFightsRecord.end());
    EXPECT_EQ(recordAt(clocks.front(), 0), expected);
}

// A battle menu's time stop under wait mode is in $2F41 as its frame begins, before the frame's clock tests it, and is
// cleared as the first frame after it begins.
TEST_F(CartridgeBattleTest, AMenusTimeStopIsLaidOnItsFramesAndClearedAfter) {
    const std::vector<Call> script{calls()[1]};
    const std::set<std::uint64_t> stops{0};
    const std::vector<RecordsAtAClock> clocks = recordsAtTheClocks(image(), content(), script, Driver::AFrameAtATime, {},
                                                                   noRecordWaiting(), 0, stops);
    ASSERT_GE(clocks.size(), 2u);
    EXPECT_EQ(clocks[0].frame, 0u);
    EXPECT_EQ(clocks[0].timeStopped, 1u);
    EXPECT_EQ(clocks[1].frame, 1u);
    EXPECT_EQ(clocks[1].timeStopped, 0u);
}

// A trade the Item menu makes is in the cells as its frame begins: the member's two hands' records, the inventory's
// records and the member's equipment-change flag at 1, which the loop's next step reads.
TEST_F(CartridgeBattleTest, AnItemMenuTradeIsLaidAsItsFrameBegins) {
    constexpr int kTrader = 2;
    const std::vector<Call> script{calls()[1]};
    cartridge::ItemMenuChange trade{.slot = kTrader,
                                    .weaponHand = {0x11, 0x12, 0x13, 0x14, 0x15},
                                    .shieldHand = {0x21, 0x22, 0x23, 0x24, 0x25}};
    trade.inventory.fill(battle::ItemRecord{0xFF, 0x00, 0x00, 0x00, 0x00});
    trade.inventory[0] = battle::ItemRecord{0x31, 0x32, 0x33, 0x34, 0x35};
    const std::map<std::uint64_t, cartridge::ItemMenuChange> trades{{0, trade}};
    const std::vector<RecordsAtAClock> clocks = recordsAtTheClocks(image(), content(), script, Driver::AFrameAtATime, {},
                                                                   noRecordWaiting(), 0, {}, trades);
    ASSERT_FALSE(clocks.empty());
    const RecordsAtAClock& first = clocks.front();
    EXPECT_EQ(first.frame, 0u);
    EXPECT_EQ(first.equipmentChanged[kTrader], cartridge::kEquipmentChangedByTheItemMenu);
    const std::size_t place = kTrader * cartridge::cells::kHandItemSize;
    const std::size_t shieldPlace = battle::kPartySlots * cartridge::cells::kHandItemSize + place;
    EXPECT_EQ(std::vector<std::uint8_t>(first.hands.begin() + place, first.hands.begin() + place + battle::kItemRecordBytes),
              std::vector<std::uint8_t>(trade.weaponHand.begin(), trade.weaponHand.end()));
    EXPECT_EQ(std::vector<std::uint8_t>(first.hands.begin() + shieldPlace, first.hands.begin() + shieldPlace + battle::kItemRecordBytes),
              std::vector<std::uint8_t>(trade.shieldHand.begin(), trade.shieldHand.end()));
    EXPECT_EQ(first.firstInventoryRecord, std::vector<std::uint8_t>(trade.inventory[0].begin(), trade.inventory[0].end()));
}

// A trade with the list full and the list item chosen first writes the hand's old record over the first party slot's
// weapon hand (ItemMenuChange::firstWeaponHand, :21687-21694): laid as the frame begins, after the trading slot's own.
TEST_F(CartridgeBattleTest, AFullListTradeWritesTheOldRecordOverTheFirstWeaponHand) {
    constexpr int kTrader = 2;
    const std::vector<Call> script{calls()[1]};
    cartridge::ItemMenuChange trade{.slot = kTrader,
                                    .weaponHand = {0x11, 0x12, 0x13, 0x14, 0x15},
                                    .shieldHand = {0x21, 0x22, 0x23, 0x24, 0x25},
                                    .firstWeaponHand = battle::ItemRecord{0x41, 0x42, 0x43, 0x44, 0x45}};
    trade.inventory.fill(battle::ItemRecord{0x51, 0x00, 0x00, 0x01, 0x00});
    const std::map<std::uint64_t, cartridge::ItemMenuChange> trades{{0, trade}};
    const std::vector<RecordsAtAClock> clocks = recordsAtTheClocks(image(), content(), script, Driver::AFrameAtATime, {},
                                                                   noRecordWaiting(), 0, {}, trades);
    ASSERT_FALSE(clocks.empty());
    const RecordsAtAClock& first = clocks.front();
    EXPECT_EQ(std::vector<std::uint8_t>(first.hands.begin(), first.hands.begin() + battle::kItemRecordBytes),
              std::vector<std::uint8_t>(trade.firstWeaponHand->begin(), trade.firstWeaponHand->end()));
    const std::size_t place = kTrader * cartridge::cells::kHandItemSize;
    EXPECT_EQ(std::vector<std::uint8_t>(first.hands.begin() + place, first.hands.begin() + place + battle::kItemRecordBytes),
              std::vector<std::uint8_t>(trade.weaponHand.begin(), trade.weaponHand.end()));
}

}  // namespace
}  // namespace ostinato::test
