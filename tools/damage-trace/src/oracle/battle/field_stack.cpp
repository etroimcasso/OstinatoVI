// A battle run on the field's stack, as the shipped game runs it: the field's call of the battle and the
// frame it lays, and each loop step entered and left through escapes that seat the stack pointer; and one
// routine of the loop run on the frame the loop calls it from, entered and left the same way.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <vector>

#include "retropp/memory_region.h"

#include "cells/battle/state.h"
#include "oracle/routines.h"

namespace ostinato::trace {

using namespace cells;
using namespace routines;

namespace {

// A JSR's length: the return it leaves is the address of its last byte.
constexpr std::uint32_t kJsrLength = 3;
// A JSL's length, whose return is likewise its last byte, with the bank above it.
constexpr std::uint32_t kJslLength = 4;
// The bytes an RTL pops: the program counter's two, then its bank.
constexpr std::uint32_t kRtlBytes = 3;
// The call's own return, which an RTS pops: the program counter's two.
constexpr std::uint32_t kCallReturnBytes = 2;

// The bytes an RTL pops to go on at `to`: the address before it, low byte first, then its bank.
std::array<std::uint8_t, kRtlBytes> wayTo(std::uint32_t to) {
    const std::uint32_t before = to - 1;
    return {static_cast<std::uint8_t>(before & 0xFF), static_cast<std::uint8_t>(before >> 8 & 0xFF),
            static_cast<std::uint8_t>(to >> 16 & 0xFF)};
}

// The status the field's call of the battle runs with, which ExecBattle and BattleMain each push: the field's
// kFieldCallStatus, whose zero and negative bits ExecBattle's load of the party's z-level sets (field/battle.asm:75)
// — zero for a z-level of 0 alone, negative for 128 and up.
std::uint8_t statusOfTheFieldsCall(std::uint8_t partyZLevel) {
    constexpr std::uint8_t kZeroBit = 0x02;
    constexpr std::uint8_t kNegativeBit = 0x80;
    std::uint8_t status = kFieldCallStatus;
    if (partyZLevel != 0) {
        status = static_cast<std::uint8_t>(status & ~kZeroBit);
    }
    if ((partyZLevel & kNegativeBit) != 0) {
        status = static_cast<std::uint8_t>(status | kNegativeBit);
    }
    return status;
}

// The frame the loop calls a routine from, from the top of the field's stack down, as the real machine holds it
// when the call lands: FieldMain's `jsr ExecBattle` return ($15FE-$15FF); ExecBattle's status, data bank and direct
// page ($15FD, $15FC, $15FA-$15FB, field/battle.asm:77-79) and its `jsl Battle_ext` return ($15F7-$15F9, :80);
// BattleMain's `php` ($15F6, battle/battle_main.asm:56); and the loop's call of the routine ($15F4-$15F5).
constexpr std::size_t kLoopsFrameBytes = 12;

std::array<std::uint8_t, kLoopsFrameBytes> loopsFrame(std::uint32_t callersJsr, std::uint8_t partyZLevel) {
    const std::uint8_t status = statusOfTheFieldsCall(partyZLevel);
    const std::uint32_t loopReturn = callersJsr + kJsrLength - 1;
    const std::array<std::uint8_t, kRtlBytes> battleProgramCall = wayTo(kExecBattleBattleCall + kJslLength);
    const std::uint32_t fieldReturn = kExecBattleCall + kJsrLength - 1;
    return {static_cast<std::uint8_t>(loopReturn & 0xFF),
            static_cast<std::uint8_t>(loopReturn >> 8 & 0xFF),
            status,
            battleProgramCall[0],
            battleProgramCall[1],
            battleProgramCall[2],
            static_cast<std::uint8_t>(kFieldDirectPage & 0xFF),
            static_cast<std::uint8_t>(kFieldDirectPage >> 8 & 0xFF),
            kFieldDataBank,
            status,
            static_cast<std::uint8_t>(fieldReturn & 0xFF),
            static_cast<std::uint8_t>(fieldReturn >> 8 & 0xFF)};
}

}  // namespace

void DamageOracle::runOnTheFieldsStack(const std::function<void()>& work) {
    fieldStack_.emplace();
    struct Done {
        std::optional<FieldStackRun>& run;
        ~Done() { run.reset(); }
    } done{fieldStack_};
    work();
}

void DamageOracle::runOnTheLoopsFrame(RoutineOnTheLoopsFrame routine, const std::function<void()>& work) {
    // The routine's return lands where an escape ends the call: the one place after a call of the loop's that
    // has one.
    if (routine.callersJsr != kBattleLoopRefreshCall) {
        throw std::invalid_argument("a routine is run on the loop's frame only from the loop's call of the refresh");
    }
    fieldStack_.emplace();
    fieldStack_->routine = routine;
    struct Done {
        DamageOracle& oracle;
        ~Done() {
            oracle.machine_.escapes()[kFieldCallKey].armed(false);
            oracle.machine_.escapes()[kLoopAfterTheRefreshKey].armed(false);
            oracle.fieldStack_.reset();
        }
    } done{*this};
    machine_.escapes()[kFieldCallKey].armed(true);
    machine_.escapes()[kLoopAfterTheRefreshKey].armed(true);
    work();
}

void DamageOracle::stepOnTheFieldsStack() {
    FieldStackRun& run = *fieldStack_;
    machine_.escapes()[kFieldCallKey].armed(true);
    if (!run.loopStack) {
        // The field's call: ExecBattle's instructions from :71, in the status, data bank and direct page the
        // field reaches them with.
        run.inTheField = true;
        machine_.escapes()[kFieldCodeEnteredKey].armed(true);
        machine_.escapes()[kBattleProgramBeginsKey].armed(true);
        fieldCall_(0, kFieldCallStatus, kFieldDataBank, kFieldDirectPage);
    } else {
        // The loop's head as the loop leaves it: both register widths narrow, data bank $7E.
        fieldCall_(0, kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    }
    machine_.escapes()[kFieldCallKey].armed(false);
    machine_.escapes()[kFieldCodeEnteredKey].armed(false);
    machine_.escapes()[kBattleProgramBeginsKey].armed(false);
    machine_.escapes()[kLoopResumedKey].armed(false);
    run.inTheField = false;
    run.oracleReadsLeft = 0;
}

std::uint16_t DamageOracle::enterTheBattle(std::uint16_t stackPointer) {
    // The escape stays armed through this answer: the core asks what stands at Battle_ext once it returns, and
    // the RTL must stand there. The instruction the RTL lands on disarms it.
    FieldStackRun& run = *fieldStack_;
    run.callReturn = stackPointer;
    run.oracleReadsLeft = static_cast<int>(kRtlBytes);
    // The call's return, just laid below the stack pointer the machine was parked with; and the battle's two
    // bytes there, put back where the last step's end laid the return over them.
    const retropp::MemoryRegion callReturnPlace{.at = kWorkRam + stackPointer + 1, .size = kCallReturnBytes};
    const std::vector<std::uint8_t> laid = machine_.read(callReturnPlace);
    std::copy(laid.begin(), laid.end(), run.callReturnBytes.begin());
    if (run.underTheCallReturn) {
        machine_.write(callReturnPlace, *run.underTheCallReturn);
    }
    std::uint16_t top = 0;
    std::uint32_t to = 0;
    if (run.routine) {
        // A routine of the loop: the loop's frame laid as the real machine holds it when the loop's call of the
        // routine lands, the byte the frame interrupt saved at the loop's frame wait below it, and the routine
        // entered just below the loop's call, so that its own pushes land where the real machine's do.
        const std::array<std::uint8_t, kLoopsFrameBytes> frame = loopsFrame(run.routine->callersJsr, run.routine->partyZLevel);
        const auto frameBottom = static_cast<std::uint16_t>(kFieldStackTop + 1 - kLoopsFrameBytes);
        writeBytes(retropp::MemoryRegion{.at = kWorkRam + frameBottom, .size = kLoopsFrameBytes}, frame);
        writeByte(kBelowTheRecordsActor, kDirectPageHighByteTheInterruptSaves);
        top = static_cast<std::uint16_t>(frameBottom - 1);
        to = run.routine->to;
    } else if (!run.loopStack) {
        // The field's frame: FieldMain's call of ExecBattle left its return at the top of the field's stack
        // (field/reset.asm:127), and the party is the field's first object.
        const std::uint32_t fieldReturn = kExecBattleCall + kJsrLength - 1;
        const std::array<std::uint8_t, 2> returnBytes{static_cast<std::uint8_t>(fieldReturn & 0xFF),
                                                      static_cast<std::uint8_t>(fieldReturn >> 8 & 0xFF)};
        writeBytes(retropp::MemoryRegion{.at = kWorkRam + kFieldStackTop - 1, .size = 2}, returnBytes);
        writeWord(kFieldPartyObject, 0);
        // ExecBattle's pushes at :77-80 go on from just below the return.
        top = static_cast<std::uint16_t>(kFieldStackTop - 2);
        to = kExecBattleAfterItsCalls;
    } else {
        top = *run.loopStack;
        const std::vector<std::uint8_t> under =
            machine_.read(retropp::MemoryRegion{.at = kWorkRam + top - (kRtlBytes - 1), .size = kRtlBytes});
        std::copy(under.begin(), under.end(), run.underTheResume.begin());
        machine_.escapes()[kLoopResumedKey].armed(true);
        to = kBattleLoop;
    }
    machine_.write(retropp::MemoryRegion{.at = kWorkRam + top - (kRtlBytes - 1), .size = kRtlBytes}, wayTo(to));
    return static_cast<std::uint16_t>(top - kRtlBytes);
}

std::uint16_t DamageOracle::leaveTheStep(std::uint16_t stackPointer) {
    if (!fieldStack_) {
        return stackPointer;
    }
    FieldStackRun& run = *fieldStack_;
    run.loopStack = stackPointer;
    // The call's return laid back for the return standing in here to pop, keeping what the battle had there.
    const retropp::MemoryRegion callReturnPlace{.at = kWorkRam + run.callReturn + 1, .size = kCallReturnBytes};
    const std::vector<std::uint8_t> battles = machine_.read(callReturnPlace);
    run.underTheCallReturn.emplace();
    std::copy(battles.begin(), battles.end(), run.underTheCallReturn->begin());
    machine_.write(callReturnPlace, run.callReturnBytes);
    run.oracleReadsLeft = static_cast<int>(kCallReturnBytes);
    return run.callReturn;
}

}  // namespace ostinato::trace
