// A battle run on the field's stack, as the shipped game runs it: the field's call of the battle and the
// frame it lays, and each loop step entered and left through escapes that seat the stack pointer; and one
// routine of the battle run on the frame its callers give it below the loop's, entered and left the same way.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/routines.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;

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

// The ten bytes every routine of the loop runs below, from the bottom up, as the real machine holds them:
// BattleMain's `php` ($15F6, battle/battle_main.asm:56); ExecBattle's `jsl Battle_ext` return ($15F7-$15F9,
// field/battle.asm:80), direct page, data bank and status ($15FA-$15FB, $15FC, $15FD, :77-79); and FieldMain's
// `jsr ExecBattle` return ($15FE-$15FF).
constexpr std::size_t kLoopsFrameBytes = 10;

std::array<std::uint8_t, kLoopsFrameBytes> loopsFrame(std::uint8_t partyZLevel) {
    const std::uint8_t status = statusOfTheFieldsCall(partyZLevel);
    const std::array<std::uint8_t, kRtlBytes> battleProgramCall = wayTo(kExecBattleBattleCall + kJslLength);
    const std::uint32_t fieldReturn = kExecBattleCall + kJsrLength - 1;
    return {status,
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

std::vector<std::uint8_t> DamageOracle::returnBytes(std::uint32_t call) {
    const std::uint32_t lastByte = call + kJsrLength - 1;
    return {static_cast<std::uint8_t>(lastByte >> 8 & 0xFF), static_cast<std::uint8_t>(lastByte & 0xFF)};
}

std::vector<std::uint8_t> DamageOracle::longReturnBytes(std::uint32_t call) {
    const std::uint32_t lastByte = call + kJslLength - 1;
    return {static_cast<std::uint8_t>(lastByte >> 16 & 0xFF), static_cast<std::uint8_t>(lastByte >> 8 & 0xFF),
            static_cast<std::uint8_t>(lastByte & 0xFF)};
}

DamageOracle::RoutineOnTheLoopsFrame DamageOracle::theRefreshOnTheLoopsFrame(std::uint8_t partyZLevel) {
    return RoutineOnTheLoopsFrame{.to = kUpdateCharProp,
                                  .belowTheLoop = returnBytes(kBattleLoopRefreshCall),
                                  .in = {},
                                  .partyZLevel = partyZLevel,
                                  .exitKey = kLoopAfterTheRefreshKey};
}

void DamageOracle::runOnTheFieldsStack(const std::function<void()>& work) {
    fieldStack_.emplace();
    struct Done {
        std::optional<FieldStackRun>& run;
        ~Done() { run.reset(); }
    } done{fieldStack_};
    work();
}

std::vector<std::uint8_t> DamageOracle::execCmdsFrame(std::uint8_t actorOffset) {
    const auto battleLoopReturn = static_cast<std::uint16_t>((kBattleLoop - 1) & 0xFFFF);
    return frameOf({{static_cast<std::uint8_t>(battleLoopReturn >> 8), static_cast<std::uint8_t>(battleLoopReturn & 0xFF)},
                    returnBytes(kExecActionCommandCall),
                    {actorOffset, kByteWideStatus}});
}

std::vector<std::uint8_t> DamageOracle::frameOf(std::initializer_list<std::vector<std::uint8_t>> parts) {
    std::vector<std::uint8_t> frame;
    for (const std::vector<std::uint8_t>& part : parts) {
        frame.insert(frame.end(), part.begin(), part.end());
    }
    return frame;
}

void DamageOracle::callOnItsFrame(const RoutineOnTheLoopsFrame& routine) {
    runOnTheLoopsFrame(routine, [&] {
        fieldCall_(routine.in.a, routine.in.x, routine.in.y, kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    });
}

DamageOracle::RoutineOnTheLoopsFrame DamageOracle::frameWorkOnTheLoopsFrame(const std::vector<std::uint8_t>& routineCall,
                                                                            std::uint32_t to, const char* exitKey) {
    // ExecBtlGfx's `phx`, `phy` and `php` (battle_main.asm:16370-16372), just below the loop's `jsr ExecBtlGfx` return:
    // the bytes the loop left there, read top first.
    constexpr std::uint32_t kExecBtlGfxPushes = 3;
    const auto loopBottom = static_cast<std::uint16_t>(kFieldStackTop + 1 - kLoopsFrameBytes);
    const std::uint32_t pushesBottom = kWorkRam + loopBottom - kCallReturnBytes - kExecBtlGfxPushes;
    std::vector<std::uint8_t> pushes = machine_.read(retropp::MemoryRegion{.at = pushesBottom, .size = kExecBtlGfxPushes});
    std::reverse(pushes.begin(), pushes.end());
    return RoutineOnTheLoopsFrame{
        .to = to,
        .belowTheLoop = frameOf({returnBytes(kLoopFrameWaitCall), pushes, longReturnBytes(kExecBtlGfxExtCall),
                                 {kLoopsIndexRegister, kLoopsIndexRegister, kLoopsIndexRegister, kLoopsIndexRegister},
                                 routineCall}),
        .in = {},
        .partyZLevel = 0,
        .exitKey = exitKey};
}

void DamageOracle::runTheFrameWork(RoutineOnTheLoopsFrame routine, std::uint8_t status) {
    if (!fieldStack_ || routine.exitKey == nullptr) {
        throw std::logic_error("the loop's frame wait's own work runs on the loop's frame of a battle run on the field's "
                               "stack, and names the escape its return lands on");
    }
    const char* exitKey = routine.exitKey;
    // The step's run as it stood, put back once the nested call has ended: its entry and exit keep their own call's
    // return in it.
    const FieldStackRun step = *fieldStack_;
    fieldStack_->frameWork = std::move(routine);
    struct Done {
        DamageOracle& oracle;
        const char* exitKey;
        const FieldStackRun& step;
        ~Done() {
            oracle.machine_.escapes()[kFieldCallKey].armed(false);
            oracle.machine_.escapes()[exitKey].armed(false);
            *oracle.fieldStack_ = step;
        }
    } done{*this, exitKey, step};
    machine_.escapes()[kFieldCallKey].armed(true);
    machine_.escapes()[exitKey].armed(true);
    frameWorkCall_(0, 0, 0, status, kBattleDataBank, kBattleDirectPage);
}

void DamageOracle::runOnTheLoopsFrame(RoutineOnTheLoopsFrame routine, const std::function<void()>& work) {
    // The routine's return lands where its exit escape ends the call (kReturnLandings).
    if (routine.exitKey == nullptr) {
        throw std::invalid_argument("a routine run on the loop's frame names the escape its return lands on");
    }
    const char* exitKey = routine.exitKey;
    lastFrameBottom_ =
        static_cast<std::uint16_t>(kFieldStackTop + 1 - kLoopsFrameBytes - routine.belowTheLoop.size());
    fieldStack_.emplace();
    fieldStack_->routine = std::move(routine);
    struct Done {
        DamageOracle& oracle;
        const char* exitKey;
        ~Done() {
            oracle.machine_.escapes()[kFieldCallKey].armed(false);
            oracle.machine_.escapes()[exitKey].armed(false);
            oracle.fieldStack_.reset();
        }
    } done{*this, exitKey};
    machine_.escapes()[kFieldCallKey].armed(true);
    machine_.escapes()[exitKey].armed(true);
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
        fieldCall_(0, 0, 0, kFieldCallStatus, kFieldDataBank, kFieldDirectPage);
    } else {
        // The loop's head as the loop leaves it: both register widths narrow, data bank $7E.
        fieldCall_(0, 0, 0, kByteWideStatus, kBattleDataBank, kBattleDirectPage);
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
    if (run.frameWork) {
        return enterTheFrameWork(stackPointer);
    }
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
        // A routine of the battle: the loop's ten bytes laid as the real machine holds them, the bytes the
        // routine's callers leave below them, top first, the byte the frame interrupt saved at the loop's frame
        // wait below everything (or the check's own byte the frame's work left over it), and the routine entered
        // just below its callers' bytes, so that its own pushes land where the real machine's do.
        const std::array<std::uint8_t, kLoopsFrameBytes> frame = loopsFrame(run.routine->partyZLevel);
        const auto loopBottom = static_cast<std::uint16_t>(kFieldStackTop + 1 - kLoopsFrameBytes);
        writeBytes(retropp::MemoryRegion{.at = kWorkRam + loopBottom, .size = kLoopsFrameBytes}, frame);
        std::uint16_t below = loopBottom;
        for (const std::uint8_t byte : run.routine->belowTheLoop) {
            --below;
            writeByte(kWorkRam + below, byte);
        }
        layTheActorBelowTheRecordsAtAWait(kLoopsFrameWaitStackPointer);
        top = static_cast<std::uint16_t>(below - 1);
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

std::uint16_t DamageOracle::enterTheFrameWork(std::uint16_t stackPointer) {
    FieldStackRun& run = *fieldStack_;
    run.callReturn = stackPointer;
    run.oracleReadsLeft = static_cast<int>(kRtlBytes);
    // The long call's return, kept for the exit to lay back: BtlGfx_01's pushes are laid over it.
    const retropp::MemoryRegion callReturnPlace{.at = kWorkRam + stackPointer + 1, .size = kRtlBytes};
    const std::vector<std::uint8_t> laid = machine_.read(callReturnPlace);
    std::copy(laid.begin(), laid.end(), run.frameWorkCallReturnBytes.begin());
    // The loop's ten bytes and the bytes above the graphics call stand as the machine holds them, the frame's lay of
    // them writing what is there; the routine is entered below BtlGfx_01's pushes and its own call. No byte of the
    // interrupt's is laid: the wait's answer laid it.
    const auto loopBottom = static_cast<std::uint16_t>(kFieldStackTop + 1 - kLoopsFrameBytes);
    std::uint16_t below = loopBottom;
    for (const std::uint8_t byte : run.frameWork->belowTheLoop) {
        --below;
        writeByte(kWorkRam + below, byte);
    }
    const auto top = static_cast<std::uint16_t>(below - 1);
    machine_.write(retropp::MemoryRegion{.at = kWorkRam + top - (kRtlBytes - 1), .size = kRtlBytes},
                   wayTo(run.frameWork->to));
    return static_cast<std::uint16_t>(top - kRtlBytes);
}

std::uint16_t DamageOracle::leaveTheStep(std::uint16_t stackPointer) {
    if (!fieldStack_) {
        return stackPointer;
    }
    FieldStackRun& run = *fieldStack_;
    if (run.frameWork) {
        // The frame's work ends: the long call's return laid back for the exit's RTL to pop.
        machine_.write(retropp::MemoryRegion{.at = kWorkRam + run.callReturn + 1, .size = kRtlBytes},
                       run.frameWorkCallReturnBytes);
        run.oracleReadsLeft = static_cast<int>(kRtlBytes);
        return run.callReturn;
    }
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
