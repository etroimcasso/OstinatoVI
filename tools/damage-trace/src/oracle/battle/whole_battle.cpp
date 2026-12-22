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
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;

namespace {

// The level-up loop names the party slot being leveled in the message's second variable before it checks the
// slot's record (`tya; lsr; sta $2f38`, battle/battle_main.asm:15426-15428).
constexpr std::uint32_t kSlotBeingLeveled = kMessageAmount;
// A byte with bit 7 set: an esper byte for no esper, a bonus byte for no bonus. Each is skipped before its
// table is read (:15776, :15783).
constexpr std::uint8_t kNoneBit = 0x80;

// The escapes a whole battle arms for its stops, and the jumps they arm.
constexpr std::array<const char*, 3> kIndexKeys{kLevelUpBonusIndexKey, kCommandIndexKey, kAttacksCommandIndexKey};
constexpr std::array<const char*, 3> kStopKeys{kLevelUpBonusJumpKey, kCommandJumpKey, kAttacksCommandJumpKey};

}  // namespace

WholeBattleResult DamageOracle::wholeBattle(const BattleScenario& scenario, std::span<const std::uint16_t> facings) {
    writeStartScenario(scenario.start);
    return runWholeBattle(scenario.model, scenario.firstStep, scenario.frameCap, false, facings,
                          scenario.cartridgeWrites);
}

WholeBattleResult DamageOracle::wholeBattleAsItStands(const PresentationModel& model, std::uint64_t frameCap) {
    return runWholeBattle(model, FirstStepLaid{}, frameCap, false);
}

WholeBattleResult DamageOracle::wholeBattleInOneCall(const BattleScenario& scenario) {
    writeStartScenario(scenario.start);
    return runWholeBattle(scenario.model, scenario.firstStep, scenario.frameCap, true);
}

WholeBattleResult DamageOracle::runWholeBattle(const PresentationModel& model, const FirstStepLaid& firstStep,
                                               std::uint64_t frameCap, bool inOneCall,
                                               std::span<const std::uint16_t> facings,
                                               std::span<const StepCellWrite> cartridgeWrites) {
    if (monsterSprites_ == nullptr) {
        throw std::logic_error("a whole battle needs the monsters' sprites (DamageOracle::useMonsterSprites)");
    }
    whole_.emplace();
    whole_->frames = ModelFrames{model, std::vector<std::uint16_t>(facings.begin(), facings.end())};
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
    machine_.escapes()[kMagicEventUndodgeableKey].armed(true);
    magicEventUndodgeablePending_ = false;
    machine_.escapes()[kJmpResetKey].armed(true);
    for (const char* key : kIndexKeys) {
        machine_.escapes()[key].armed(true);
    }
    stopArmed_.reset();
    if (!beyondArmed_) {
        machine_.watches()[kBeyondKey].armed(true);
        beyondArmed_ = true;
    }
    // A step that does not come back round to the loop's head or close the battle was abandoned at the
    // engine's guard on a bound call: the battle goes no further.
    bool abandoned = false;
    // The field's call of the battle, on the field's stack: in one call to BattleMain's last instruction, or a
    // loop step a call, each from the loop's head the last one ended at.
    call([&] {
        runOnTheFieldsStack([&] {
            if (inOneCall) {
                stepOnTheFieldsStack();
                whole_->result.ended = !graphicsCalls_.empty() && graphicsCalls_.back().command == kCloseBattle;
                abandoned = !whole_->result.ended && !whole_->result.stoppedPastATable;
                return;
            }
            while (!whole_->closed) {
                machine_.escapes()[kLoopHeadKey].armed(false);
                whole_->stepEnded = false;
                stepOnTheFieldsStack();
                if (!whole_->stepEnded) {
                    abandoned = true;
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
    // A stop stays armed through its own answer: the core reads what stands at the escape once the answer has run.
    for (const char* key : kIndexKeys) {
        machine_.escapes()[key].armed(false);
    }
    for (const char* key : kStopKeys) {
        machine_.escapes()[key].armed(false);
    }
    stopArmed_.reset();
    if (abandoned) {
        battle_.stall();
    }
    whole_->result.frames = battle_.framesRun();
    whole_->result.course = battle_.course();
    battle_.end();
    WholeBattleResult result = std::move(whole_->result);
    whole_.reset();
    result.calls = graphicsCalls_;
    result.soundCalls = soundCalls_;
    result.kept = readWriteBack();
    result.itemsObtainedTail = readItemsObtainedTail();
    if (inOneCall) {
        const std::vector<std::uint8_t> cells =
            machine_.read(retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(result.endCells.size())});
        std::copy(cells.begin(), cells.end(), result.endCells.begin());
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
    if (!run.inOneCall) {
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
    run.result.stackPointers.insert(stackPointer);
    run.stepEnded = true;
    if (closed) {
        run.closed = true;
        run.result.ended = true;
        const std::vector<std::uint8_t> cells = machine_.read(
            retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(run.result.endCells.size())});
        std::copy(cells.begin(), cells.end(), run.result.endCells.begin());
    }
}

void DamageOracle::indexAboutToBeTaken(PastATable where, const char* stopKey) {
    if (!whole_ || answering_) {
        return;
    }
    std::optional<std::uint8_t> past;
    switch (where) {
        case PastATable::LevelUpBonus: {
            // The leveled record's esper (`lda $161e,x` with the record's place in X, :15775), and its bonus byte
            // in the esper table (:15780-15782). A record a slot holds through no record is the one past the
            // records, its place $FFFF: the read crosses into bank $7F.
            const std::uint8_t slot = readByte(kSlotBeingLeveled);
            const std::uint16_t place = readWord(kRecordOffset + 2u * slot);
            const std::uint8_t esper = readByte(static_cast<std::uint32_t>(kCharacterRecords + place + kRecordEsper));
            if ((esper & kNoneBit) != 0) {
                return;
            }
            const std::uint8_t bonus = readByte(kEsperTable + esper * kEsperRowBytes + kEsperBonusByte);
            if ((bonus & kNoneBit) == 0 && bonus >= kLevelUpBonuses) {
                past = bonus;
            }
            break;
        }
        case PastATable::Command: {
            // The command doubled in the narrow index register (:3110-3112, :3325-3327).
            const std::uint8_t command = readByte(kCommand);
            if (static_cast<std::uint8_t>(command << 1) >= 2 * kCommandTableRows) {
                past = command;
            }
            break;
        }
    }
    if (past) {
        stopArmed_ = StoppedPastATable{.where = where, .index = *past};
        machine_.escapes()[stopKey].armed(true);
    }
}

std::uint16_t DamageOracle::stopPastATable(std::uint16_t stackPointer) {
    WholeBattleRun& run = *whole_;
    run.result.stoppedPastATable = stopArmed_;
    run.stepEnded = true;
    run.closed = true;
    return leaveTheStep(stackPointer);
}

}  // namespace ostinato::trace
