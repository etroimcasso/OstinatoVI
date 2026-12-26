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

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/graphics_commands.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/routines.h"
#include "scenarios/battle/presentation_model.h"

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
    // Where a whole battle takes an index into one of the battle program's two tables, the index is read from its
    // cells; one past the table is a jump the run records, and the battle program goes on into what lies past the
    // table as the console's does.
    const auto observe = [this](PastATable where, bool pushesAReturn) {
        return [this, where, pushesAReturn](retropp::Vm&, std::uint32_t) { indexAboutToBeTaken(where, pushesAReturn); };
    };
    machine_.registerEscapes(retropp::escapes(
        retropp::GuestEscape{.key = kLevelUpBonusIndexKey, .at = kLevelUpBonusIndex,
                             .handler = observe(PastATable::LevelUpBonus, true), .armed = false},
        retropp::GuestEscape{.key = kCommandIndexKey, .at = kCommandIndex,
                             .handler = observe(PastATable::Command, true), .armed = false},
        retropp::GuestEscape{.key = kAttacksCommandIndexKey, .at = kAttacksCommandIndex,
                             .handler = observe(PastATable::Command, false), .armed = false}));
    // How a battle goes on from a jump past a table: the level-up dispatch's return (the command dispatch's return is
    // a site the trace watches, which tells the oracle of it), and a BRK or a COP taken.
    machine_.registerEscapes(retropp::escapes(
        retropp::GuestEscape{.key = kLevelUpBonusDispatchReturnKey, .at = kLevelUpBonusDispatchReturn,
                             .handler = [this](retropp::Vm&, std::uint32_t) { dispatchReturnReached(kLevelUpBonusDispatchReturn); },
                             .armed = false},
        retropp::GuestEscape{.key = kBreakLandingKey, .at = kBreakLanding,
                             .handler = [this](retropp::Vm&, std::uint32_t) { breakTaken(); }, .armed = false}));
    trace_->onReturnSitePassed([this](std::uint32_t site) { dispatchReturnReached(site); });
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
    if (closed) {
        battle_.close();
    }
    stepEnded(stackPointer, closed);
    return leaveTheStep(stackPointer);
}

std::uint16_t DamageOracle::graphicsCalled(const GraphicsCall& call) {
    const bool madeInsideAnAnswer = battle_.answering();
    if (whole_ && madeInsideAnAnswer) {
        whole_->result.callsMadeInsideAnAnswer.insert(graphicsCalls_.size());
    }
    // A battle's start runs with no battle answering its calls: the field's stack hears of them here.
    if (start_ && !whole_) {
        frames_.graphicsCalled(call);
    }
    graphicsCalls_.push_back(call);
    pressAAtAMenu(call);
    const cartridge::Battle::Answer answer = answerGraphics(call);
    // An answer that stalled the battle ends the step's call there: the battle goes no further.
    if (whole_ && battle_.course() == cartridge::HandedCourse::Stalled) {
        whole_->stepEnded = true;
        whole_->closed = true;
        return frames_.leaveByALongReturn();
    }
    // From a whole battle's first jump past a table, a call the battle program makes itself whose answer spent frames
    // parks the battle there, as a battle kept running beside the port's parks at it (cartridge::BattleRun): each
    // bound call runs from one park to the next, so the engine's guard counts the same stretches of the battle program
    // on both sides. runWholeBattle() resumes it.
    if (whole_ && !whole_->result.jumpsPastATable.empty() && !madeInsideAnAnswer &&
        answer != cartridge::Battle::Answer::None) {
        return frames_.parkAtTheCall(call);
    }
    return call.stackPointer;
}

std::uint16_t DamageOracle::resetVectorReached(std::uint16_t) {
    if (!whole_) {
        throw std::logic_error("the reset vector's code is reached only by a whole battle's run, which arms it");
    }
    battle_.endInAReset();
    whole_->stepEnded = true;
    whole_->closed = true;
    return frames_.leaveByALongReturn();
}

void DamageOracle::pressAAtAMenu(const GraphicsCall& call) {
    if (!whole_ || !whole_->frames.model().pressesAFromTheHandOver ||
        cartridge::graphics::slotOf(call.command) != cartridge::graphics::kOpenMenu ||
        (call.slot & cartridge::graphics::kControllingMonsterBit) != 0) {
        return;
    }
    if (whole_->result.jumpsPastATable.empty()) {
        menusKeptForTheJump_.push_back(call.slot);
        return;
    }
    pressAAtTheMenuOf(call.slot);
}

void DamageOracle::pressAAtTheMenusKeptForTheJump() {
    for (const std::uint8_t slot : std::exchange(menusKeptForTheJump_, {})) {
        pressAAtTheMenuOf(slot);
    }
}

void DamageOracle::pressAAtTheMenuOf(std::uint8_t slot) {
    // The frames run count the frame the press comes in; the action is read and laid as the next begins, as the port's
    // side reads its pressed A off the run's cells after its tick and hands it to the next.
    whole_->frames.pressedAOn(battle_.framesRun(), slot);
}

std::optional<battle::PlayerAction> DamageOracle::pressedAAtTheMenuOf(std::uint8_t slot) {
    const std::vector<std::uint8_t> cells =
        machine_.read(retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(BattleCells{}.size())});
    const battle::BattlerSet monstersStanding =
        cartridge::detail::setOf(static_cast<std::uint16_t>((readByte(kMonstersStanding) & kMonsterSlotBits) << 8));
    return pressedA(battle::BattlerSlot::character(slot), cells, monstersStanding);
}

void DamageOracle::soundCalled(const SoundCall& call) {
    soundCalls_.push_back(call);
    writeByte(kWorkRam | kSoundCommandCell, 0);
}

cartridge::Battle::Answer DamageOracle::answerGraphics(const GraphicsCall& call) {
    answering_ = true;
    if (start_) {
        answerInBattle(call);
    }
    cartridge::Battle::Answer answer = cartridge::Battle::Answer::None;
    if (whole_) {
        answer = battle_.answer(call);
    }
    // A routine run on its callers' frame waits where they do: the interrupt leaves its byte at $15DB at each
    // frame wait (an ending's wrap-up).
    if (fieldStack_ && fieldStack_->routine && cartridge::graphics::slotOf(call.command) == kOneFrame) {
        battle_.layWhatTheInterruptLeavesAtTheWait(call);
    }
    if (readingStanceScript_ && cartridge::graphics::slotOf(call.command) == kPlayBattleScript) {
        stanceScript_ = battle_.scriptAsItStands(call);
    }
    if (!battle_.runTheCommandsRoutine(call)) {
        unansweredGraphics_ = call.command;
    }
    answering_ = false;
    return answer;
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

void DamageOracle::restoreTheParkedMachine() {
    if (!cartridgeMachine_.atReset()) {
        throw std::logic_error("the oracle's cartridge has not been started (DamageOracle::start)");
    }
    if (!machine_.restore(cartridgeMachine_.parkedState())) {
        throw std::logic_error("the oracle's machine did not take back the state it was parked in");
    }
}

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
