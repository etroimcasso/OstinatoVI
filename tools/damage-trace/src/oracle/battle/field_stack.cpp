// A battle run on the field's stack, as the shipped game runs it: the field's call of the battle and the
// frame it lays, and each loop step entered and left through escapes that seat the stack pointer.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "retropp/memory_region.h"

#include "oracle/routines.h"

namespace ostinato::trace {

using namespace routines;

namespace {

// A JSR's length: the return it leaves is the address of its last byte.
constexpr std::uint32_t kJsrLength = 3;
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

}  // namespace

void DamageOracle::runOnTheFieldsStack(const std::function<void()>& work) {
    fieldStack_.emplace();
    struct Done {
        std::optional<FieldStackRun>& run;
        ~Done() { run.reset(); }
    } done{fieldStack_};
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
    if (!run.loopStack) {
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
