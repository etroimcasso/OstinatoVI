// The cartridge's battle program run whole, a loop step at a time, its graphics calls answered by
// cartridge::Battle with the frames the scenario's model spends, and each step read at the loop's frame wait.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/past_a_table.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;

namespace {

// The escapes a whole battle arms for its jumps past a table: where an index into one of the battle program's two
// tables is about to be taken, where the level-up dispatch returns to, and where a BRK or a COP lands.
constexpr std::array<const char*, 5> kJumpKeys{kLevelUpBonusIndexKey, kCommandIndexKey, kAttacksCommandIndexKey,
                                                kLevelUpBonusDispatchReturnKey, kBreakLandingKey};

}  // namespace

WholeBattleResult DamageOracle::wholeBattle(const BattleScenario& scenario, std::span<const std::uint16_t> facings,
                                            const PlayedAnswers& played) {
    restoreTheParkedMachine();
    writeStartScenario(scenario.start);
    return runWholeBattle(scenario.model, scenario.firstStep, scenario.frameCap, false, facings,
                          scenario.cartridgeWrites, played);
}

WholeBattleResult DamageOracle::wholeBattleAsItStands(const PresentationModel& model, std::uint64_t frameCap) {
    return runWholeBattle(model, FirstStepLaid{}, frameCap, false);
}

WholeBattleResult DamageOracle::wholeBattleInOneCall(const BattleScenario& scenario) {
    restoreTheParkedMachine();
    writeStartScenario(scenario.start);
    return runWholeBattle(scenario.model, scenario.firstStep, scenario.frameCap, true);
}

WholeBattleResult DamageOracle::runWholeBattle(const PresentationModel& model, const FirstStepLaid& firstStep,
                                               std::uint64_t frameCap, bool inOneCall,
                                               std::span<const std::uint16_t> facings,
                                               std::span<const StepCellWrite> cartridgeWrites,
                                               const PlayedAnswers& played) {
    if (monsterSprites_ == nullptr) {
        throw std::logic_error("a whole battle needs the monsters' sprites (DamageOracle::useMonsterSprites)");
    }
    whole_.emplace();
    menusKeptForTheJump_.clear();
    whole_->frames = ModelFrames{model, std::vector<std::uint16_t>(facings.begin(), facings.end()), played};
    whole_->frames.readPressesWith([this](std::uint8_t slot) { return pressedAAtTheMenuOf(slot); });
    battle_.begin(whole_->frames);
    whole_->cartridgeWrites.assign(cartridgeWrites.begin(), cartridgeWrites.end());
    whole_->firstStep = firstStep;
    whole_->frameCap = frameCap;
    whole_->inOneCall = inOneCall;
    const WriteBackResult before = readWriteBack();
    whole_->result.veldtBattlesBefore = before.veldtBattles;
    whole_->result.fieldDirectPageBefore = *before.fieldDirectPage;
    writtenSincePoint_.clear();
    writtenBeyond_.clear();
    graphicsCalls_.clear();
    soundCalls_.clear();
    unansweredGraphics_.reset();
    keepTheStackPages();
    machine_.escapes()[kGraphicsKey].armed(true);
    machine_.escapes()[kSoundKey].armed(true);
    machine_.escapes()[kLoopFrameWaitKey].armed(true);
    machine_.escapes()[kTargetsCopyKey].armed(true);
    targetsCopy_ = TargetsCopy{};
    dispatchReturn_.reset();
    dispatchPushNext_ = false;
    dispatchPushedAt_.reset();
    machine_.escapes()[kMagicEventUndodgeableKey].armed(true);
    magicEventUndodgeablePending_ = false;
    machine_.escapes()[kJmpResetKey].armed(true);
    for (const char* key : kJumpKeys) {
        machine_.escapes()[key].armed(true);
    }
    if (!beyondArmed_) {
        machine_.watches()[kBeyondKey].armed(true);
        beyondArmed_ = true;
    }
    // A step that does not come back round to the loop's head or close the battle was abandoned at the
    // engine's guard on a bound call: the battle goes no further. After a jump past a table that is a landing that
    // stalled; before one it is an error in the run.
    bool abandoned = false;
    // The field's call of the battle, on the field's stack: in one call to BattleMain's last instruction, or a
    // loop step a call, each from the loop's head the last one ended at — until a jump past a table, from which the
    // battle runs on from one graphics call that spends frames to the next, each a call, parked at the one and
    // resumed from it (graphicsCalled()).
    call([&] {
        runOnTheFieldsStack([&] {
            if (inOneCall) {
                stepOnTheFieldsStack();
                whole_->result.ended = !graphicsCalls_.empty() && graphicsCalls_.back().command == kCloseBattle;
                abandoned = !whole_->result.ended;
                return;
            }
            while (!whole_->closed) {
                whole_->stepEnded = false;
                if (frames_.parked()) {
                    frames_.resumeTheCall();
                } else {
                    machine_.escapes()[kLoopHeadKey].armed(false);
                    stepOnTheFieldsStack();
                }
                if (frames_.parked()) {
                    continue;
                }
                if (!whole_->stepEnded) {
                    if (!whole_->result.jumpsPastATable.empty()) {
                        if (battle_.course() == cartridge::HandedCourse::Running) {
                            battle_.stall();
                            whole_->result.stalledAtTheGuard = true;
                        }
                    } else {
                        abandoned = true;
                    }
                    break;
                }
            }
        });
    });
    machine_.escapes()[kGraphicsKey].armed(false);
    machine_.escapes()[kSoundKey].armed(false);
    machine_.escapes()[kLoopFrameWaitKey].armed(false);
    machine_.escapes()[kLoopHeadKey].armed(false);
    machine_.escapes()[kTargetsCopyKey].armed(false);
    machine_.escapes()[kMagicEventUndodgeableKey].armed(false);
    machine_.escapes()[kJmpResetKey].armed(false);
    for (const char* key : kJumpKeys) {
        machine_.escapes()[key].armed(false);
    }
    if (abandoned) {
        battle_.stall();
    }
    whole_->result.frames = battle_.framesRun();
    whole_->result.course = battle_.course();
    whole_->result.stalledAtTheWait = battle_.stalledAtTheWait();
    dispatchReturn_.reset();
    dispatchPushNext_ = false;
    battle_.end();
    WholeBattleResult result = std::move(whole_->result);
    whole_.reset();
    result.calls = graphicsCalls_;
    result.soundCalls = soundCalls_;
    result.kept = readWriteBack();
    result.itemsObtainedTail = readItemsObtainedTail();
    if (inOneCall || !result.ended) {
        // The cells as they stand: at a battle run in one call, and where a stepped battle stalled or reset.
        const std::vector<std::uint8_t> cells =
            machine_.read(retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(result.endCells.size())});
        std::copy(cells.begin(), cells.end(), result.endCells.begin());
    }
    if (inOneCall) {
        return result;
    }
    if (abandoned) {
        throw std::runtime_error("a loop step of the battle did not come back to the loop's head: the engine's "
                                 "guard on a bound call ended it at step " +
                                 std::to_string(result.steps.size()));
    }
    if (unansweredGraphics_) {
        throw std::runtime_error("the battle called graphics command " + std::to_string(*unansweredGraphics_) +
                                 ", which the oracle has no answer for");
    }
    return result;
}

void DamageOracle::atTheLoopsFrameWait(const GraphicsCall&) {
    WholeBattleRun& run = *whole_;
    // The cells are read before its frame runs, and in a stepped battle the loop's head answers from here on.
    if (run.result.steps.empty()) {
        // The start's own read-set: everything it read before writing, up to its first frame wait.
        run.result.unwrittenReads = unwrittenReads();
        battle_.layTheFirstStep(run.firstStep);
    }
    // A step that ended with no jump drops the menus it kept for one.
    if (run.result.jumpsPastATable.empty()) {
        menusKeptForTheJump_.clear();
    }
    CartridgeStep step = std::move(run.pending);
    run.pending = CartridgeStep{};
    const std::vector<std::uint8_t> cells =
        machine_.read(retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(step.cells.size())});
    std::copy(cells.begin(), cells.end(), step.cells.begin());
    step.pastTheRecords = pastTheRecordsAsTheyStand();
    step.looks = looksAsTheyStand();
    step.shownParty = shownPartyAsItStands();
    step.frame = battle_.framesRun();
    step.firstCall = graphicsCalls_.size() - 1;
    run.result.steps.push_back(std::move(step));
    writtenSincePoint_.clear();
    for (const StepCellWrite& write : run.cartridgeWrites) {
        if (write.step + 1 == run.result.steps.size()) {
            writeBytes(retropp::MemoryRegion{.at = write.at, .size = static_cast<std::uint32_t>(write.bytes.size())},
                       write.bytes);
        }
    }
    // In a stepped battle the loop's head answers from here on, until a jump past a table: from the jump the battle
    // runs on inside the call it is in, its waits still read here.
    if (!run.inOneCall && run.result.jumpsPastATable.empty()) {
        machine_.escapes()[kLoopHeadKey].armed(true);
    }
    if (battle_.framesRun() >= run.frameCap && !run.result.timedOut) {
        // Past the frame cap: the cartridge's own event 4 ends the battle at the loop's end check.
        run.result.timedOut = true;
        writeByte(kEndOfBattleEventsOn, kEventsOnByte);
        writeByte(kEndOfBattleEvent, kEndTheBattleNow);
    }
}

void DamageOracle::afterTheLoopsFrame() {
    // What stands at $15DB once the frame's work is done, which the step's refresh reads.
    whole_->result.steps.back().actorLeftBelowTheRecords = readByte(kBelowTheRecordsActor);
}

void DamageOracle::scriptRead(const std::vector<ScriptCommandRead>& script) {
    whole_->result.scripts[graphicsCalls_.size() - 1] = script;
}

void DamageOracle::clockRuns(bool running) {
    if (running) {
        answeringBeforeTheClock_ = std::exchange(answering_, false);
    } else {
        answering_ = answeringBeforeTheClock_;
    }
}

void DamageOracle::targetsCopyNext() {
    if (whole_ && !answering_) {
        targetsCopy_ = TargetsCopy{.stage = TargetsCopy::Stage::Reading};
    }
}

void DamageOracle::magicEventUndodgeableNext() {
    if ((whole_ || commandAfterARefresh_) && !answering_) {
        magicEventUndodgeablePending_ = true;
    }
}

void DamageOracle::reachedTheFrameWait() {
    if (whole_) {
        battle_.reachedTheLoopsFrameWait();
    }
}

void DamageOracle::stepEnded(std::uint16_t stackPointer, bool closed) {
    if (!whole_) {
        return;
    }
    WholeBattleRun& run = *whole_;
    // The stack pointer at every step's end before a jump: a landing moves the stack as it will.
    if (run.result.jumpsPastATable.empty()) {
        run.result.stackPointers.insert(stackPointer);
    }
    run.stepEnded = true;
    if (closed) {
        run.closed = true;
        run.result.ended = true;
        const std::vector<std::uint8_t> cells = machine_.read(
            retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(run.result.endCells.size())});
        std::copy(cells.begin(), cells.end(), run.result.endCells.begin());
    }
}

void DamageOracle::indexAboutToBeTaken(PastATable where, bool pushesAReturn) {
    if (!whole_ || answering_) {
        return;
    }
    const std::optional<std::uint8_t> past = cartridge::indexPastTheTable(cartridgeMachine_, where);
    if (!past) {
        return;
    }
    WholeBattleRun& run = *whole_;
    // The first jump's dispatch: the `jsr` right after this instruction pushes the return its landing may pop.
    if (run.result.jumpsPastATable.empty() && pushesAReturn) {
        dispatchReturn_ = where == PastATable::LevelUpBonus ? kLevelUpBonusDispatchReturn : kCommandDispatchReturn;
        dispatchPushNext_ = true;
    }
    const std::size_t step = run.result.steps.empty() ? 0 : run.result.steps.size() - 1;
    run.result.jumpsPastATable.push_back(
        JumpTaken{.jump = battle::JumpPastATable{.where = where, .index = *past}, .step = step});
    // The menus this step opened before its jump are pressed now, with the cells as the jump finds them.
    if (run.result.jumpsPastATable.size() == 1) {
        pressAAtTheMenusKeptForTheJump();
    }
    // From the jump the battle runs on inside this step's call: no step ends at the loop's head.
    machine_.escapes()[kLoopHeadKey].armed(false);
}


void DamageOracle::dispatchReturnReached(std::uint32_t site) {
    if (!whole_ || answering_ || !dispatchReturn_ || site != *dispatchReturn_ || !dispatchPushedAt_ ||
        whole_->result.dispatchReturnedAfterSteps) {
        return;
    }
    // A return's pop is its two reads, the low byte first, the last two accesses before its landing.
    const RecentAccess& low = recentAccesses_[(recentNext_ + kRecentAccesses - 2) % kRecentAccesses];
    const RecentAccess& high = recentAccesses_[(recentNext_ + kRecentAccesses - 1) % kRecentAccesses];
    if (!low.write && !high.write && high.cell == *dispatchPushedAt_ && low.cell == *dispatchPushedAt_ - 1) {
        whole_->result.dispatchReturnedAfterSteps = whole_->result.steps.size();
    }
}

void DamageOracle::breakTaken() {
    if (whole_ && !whole_->result.jumpsPastATable.empty()) {
        whole_->result.breakTaken = true;
    }
}

}  // namespace ostinato::trace
