// The oracle on the cartridge's machine (cartridge/machine.h): the trace and the read-set gate on it, the stops
// where a whole battle reads a table past its end, the machine's finds kept and answered, calling a routine, and
// runOnLoop().

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retropp/guest_escape.h"
#include "retropp/guest_watch.h"
#include "retropp/isa.h"
#include "retropp/memory_region.h"
#include "retropp/run_loop.h"
#include "retropp/snes.h"
#include "retropp/vm.h"

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/routines.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;

DamageOracle::DamageOracle(std::span<const std::uint8_t> image)
    : cartridgeMachine_(image, *this), cartridge_(image), scriptPlaces_(aiScriptPointersOf(cartridge_)) {
    // The trace's watches cover the damage word and the multiplier's steps; their writes during a
    // call are what writes() hands back.
    trace_ = std::make_unique<DamageTrace>(
        machine_,
        [this](const std::string& line) {
            if (tracing_) {
                traced_.push_back(line);
            }
        },
        [] { return std::uint64_t{0}; },
        [this](std::uint32_t at, std::uint8_t value, bool write) {
            if (recording_ && write && (at == kDamage || at == kDamage + 1 || at == kMultiplier)) {
                writes_.push_back(WatchedWrite{.at = at, .value = value});
            }
            noteGuestAccess(at, value, write);
        });
    registerGate();

    machine_.registerEscapes(retropp::escapes(
        retropp::GuestEscape{.key = kTargetsCopyKey,
                             .at = kCreateActionTargetsCopy,
                             .handler = [this](retropp::Vm&, std::uint32_t) { targetsCopyNext(); },
                             .armed = false},
        retropp::GuestEscape{.key = kMagicEventUndodgeableKey,
                             .at = kMagicEventUndodgeable,
                             .handler = [this](retropp::Vm&, std::uint32_t) { magicEventUndodgeableNext(); },
                             .armed = false}));
    // A whole battle stops where it reads a table past its end: each index about to be taken is read from its
    // cells, and where it lands past the table the jump after it ends the step in place of the jump, returning
    // from the stack pointer leaveTheStep() gives.
    const auto stopHere = [this] {
        return retropp::routine(retropp::RoutineBinding{.inputs = {retropp::snes::S}, .output = retropp::snes::S},
                                [this](std::uint16_t stackPointer) -> std::uint16_t {
                                    return stopPastATable(stackPointer);
                                });
    };
    const auto observe = [this](PastATable where, const char* stopKey) {
        return [this, where, stopKey](retropp::Vm&, std::uint32_t) { indexAboutToBeTaken(where, stopKey); };
    };
    machine_.registerEscapes(retropp::escapes(
        retropp::GuestEscape{.key = kLevelUpBonusIndexKey, .at = kLevelUpBonusIndex,
                             .handler = observe(PastATable::LevelUpBonus, kLevelUpBonusJumpKey), .armed = false},
        retropp::GuestEscape{.key = kLevelUpBonusJumpKey, .at = kLevelUpBonusJump, .replaces = stopHere(),
                             .armed = false},
        retropp::GuestEscape{.key = kCommandIndexKey, .at = kCommandIndex,
                             .handler = observe(PastATable::Command, kCommandJumpKey), .armed = false},
        retropp::GuestEscape{.key = kCommandJumpKey, .at = kCommandCall, .replaces = stopHere(), .armed = false},
        retropp::GuestEscape{.key = kAttacksCommandIndexKey, .at = kAttacksCommandIndex,
                             .handler = observe(PastATable::Command, kAttacksCommandJumpKey), .armed = false},
        retropp::GuestEscape{.key = kAttacksCommandJumpKey, .at = kAttacksCommandJump, .replaces = stopHere(),
                             .armed = false}));
}

void DamageOracle::battleProgramBegan() {
    if (fieldStack_) {
        fieldStack_->inTheField = false;
    }
}

void DamageOracle::loopResumed() {
    if (fieldStack_ && fieldStack_->loopStack) {
        const auto top = static_cast<std::uint32_t>(*fieldStack_->loopStack);
        machine_.write(retropp::MemoryRegion{.at = kWorkRam + top - 2, .size = 3}, fieldStack_->underTheResume);
    }
}

std::uint16_t DamageOracle::endTheStep(std::uint16_t stackPointer, bool closed) {
    stepEnded(stackPointer, closed);
    return leaveTheStep(stackPointer);
}

void DamageOracle::graphicsCalled(const GraphicsCall& call) {
    graphicsCalls_.push_back(call);
    answerGraphics(call);
}

void DamageOracle::soundCalled(const SoundCall& call) {
    soundCalls_.push_back(call);
    writeByte(kWorkRam | kSoundCommandCell, 0);
}

void DamageOracle::answerGraphics(const GraphicsCall& call) {
    answering_ = true;
    if (start_) {
        answerInBattle(call);
    }
    if (whole_) {
        answerInWholeBattle(call);
    }
    // A routine run on its callers' frame waits where they do: the interrupt leaves its byte at $15DB at each
    // frame wait (an ending's wrap-up).
    if (fieldStack_ && fieldStack_->routine && call.command == kOneFrame) {
        layWhatTheInterruptLeavesAtTheWait(call);
    }
    if (readingStanceScript_ && call.command == kPlayBattleScript) {
        stanceScript_ = scriptAsItStands(call);
    }
    // The handlers are entered as the graphics program's entry leaves them: the command's place in its
    // table in X, the accumulator narrow and the index registers wide.
    const auto tableIndex = static_cast<std::uint16_t>(call.command * 2);
    switch (call.command) {
        case kAddItemObtained:
            routines_.addItemObtained(tableIndex, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
            break;
        case kMergeItemsObtained:
            routines_.mergeItemsObtained(tableIndex, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
            break;
        case kMenuQueuePosition:
            unansweredGraphics_ = call.command;
            break;
        default:
            // Every other command waits on the screen or the sound, or does nothing on a parked machine.
            break;
    }
    answering_ = false;
}

void DamageOracle::registerGate() {
    // The trace's watches already answer for their ranges and hand every access to noteGuestAccess();
    // the gate watches the rest of the battle's work RAM, gap by gap.
    const std::vector<std::pair<std::uint32_t, std::uint32_t>> taken = DamageTrace::watchedRanges();
    const auto handler = [this](bool write) {
        return [this, write](retropp::Vm&, std::uint32_t at, std::uint8_t value) {
            noteGuestAccess(kWorkRam | (at & 0xFFFF), value, write);
            return retropp::AccessVerdict::proceed();
        };
    };
    retropp::WatchMap gaps;
    std::uint32_t from = kGateStart;
    for (const auto& [start, end] : taken) {
        if (start > from) {
            gaps.declarations.push_back(retropp::GuestWatch{.key = "read-set gate " + std::to_string(from),
                                                            .at = retropp::MemoryRegion{.at = from, .size = start - from},
                                                            .onRead = handler(false),
                                                            .onWrite = handler(true)});
        }
        from = std::max(from, end);
    }
    if (from < kGateEnd) {
        gaps.declarations.push_back(retropp::GuestWatch{.key = "read-set gate " + std::to_string(from),
                                                        .at = retropp::MemoryRegion{.at = from, .size = kGateEnd - from},
                                                        .onRead = handler(false),
                                                        .onWrite = handler(true)});
    }
    // A whole battle's accesses beyond the battle's cells, from past the trace's last watch to the end
    // of the second bank of work RAM. The gaps above walk on past $7E:3FFF to the trace's last watch, and
    // they and the trace's own watches hand every access to noteGuestAccess().
    const std::uint32_t past = std::max(from, kGateEnd);
    if (past < kSecondWorkRamBankEnd) {
        // Switched on for a whole battle only (battleStartAsItStands()): every other call leaves the
        // machine unwatched there.
        gaps.declarations.push_back(retropp::GuestWatch{
            .key = kBeyondKey,
            .at = retropp::MemoryRegion{.at = past, .size = kSecondWorkRamBankEnd - past},
            .onRead = [this](retropp::Vm&, std::uint32_t at, std::uint8_t value) {
                noteAccessBeyond(at, value, false);
                return retropp::AccessVerdict::proceed();
            },
            .onWrite = [this](retropp::Vm&, std::uint32_t at, std::uint8_t value) {
                noteAccessBeyond(at, value, true);
                return retropp::AccessVerdict::proceed();
            },
            .armed = false});
    }
    machine_.registerWatches(gaps);
}

DamageOracle::~DamageOracle() = default;

void DamageOracle::start() { cartridgeMachine_.start(); }

void DamageOracle::call(const std::function<void()>& routine) {
    if (!cartridgeMachine_.atReset()) {
        throw std::logic_error("the oracle's cartridge has not been started (DamageOracle::start)");
    }
    if (beyondArmed_ && !start_) {
        machine_.watches()[kBeyondKey].armed(false);
        beyondArmed_ = false;
    }
    writes_.clear();
    trace_->forgetContextWrites();
    unwrittenReads_.clear();
    gateFresh_ = false;
    gateCalling_ = true;
    recording_ = true;
    routine();
    recording_ = false;
    gateCalling_ = false;
    gateFresh_ = true;
}

void runOnLoop(const std::function<void()>& work) {
    TickClock clock{retropp::TimingProfile::Snes.tickPeriod()};
    retropp::RunLoop loop{clock, retropp::TimingProfile::Snes};
    std::exception_ptr failure;
    bool done = false;
    loop.simTick([&](const retropp::InputState&) {
        if (!done) {
            done = true;
            try {
                work();
            } catch (...) {
                failure = std::current_exception();
            }
            loop.exitRequest();
        }
    });
    loop.renderLoop([] {});
    loop.exitAction([] { return retropp::ExitVerdict::Proceed; });
    loop.run();
    if (failure) {
        std::rethrow_exception(failure);
    }
}

}  // namespace ostinato::trace
