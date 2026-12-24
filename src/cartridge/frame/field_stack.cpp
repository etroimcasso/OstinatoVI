// A battle run on the field's stack and a routine run on its callers' frame (cartridge/frame/field_stack.h).

#include "cartridge/frame/field_stack.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;

FieldStack::FieldStack(Machine& machine, CellWriter& cells, std::function<void(std::uint16_t)> layAtTheLoopsWait)
    : vm_(machine.vm()),
      routines_(machine.routines()),
      cells_(cells),
      layAtTheLoopsWait_(std::move(layAtTheLoopsWait)) {}

void FieldStack::writeBytes(std::uint32_t at, std::span<const std::uint8_t> bytes) {
    cells_.write(at, bytes, CellWrite::State);
}

void FieldStack::writeByte(std::uint32_t at, std::uint8_t value) {
    const std::array<std::uint8_t, 1> bytes{value};
    writeBytes(at, bytes);
}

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

std::vector<std::uint8_t> returnBytes(std::uint32_t call) {
    const std::uint32_t lastByte = call + kJsrLength - 1;
    return {static_cast<std::uint8_t>(lastByte >> 8 & 0xFF), static_cast<std::uint8_t>(lastByte & 0xFF)};
}

std::vector<std::uint8_t> longReturnBytes(std::uint32_t call) {
    const std::uint32_t lastByte = call + kJslLength - 1;
    return {static_cast<std::uint8_t>(lastByte >> 16 & 0xFF), static_cast<std::uint8_t>(lastByte >> 8 & 0xFF),
            static_cast<std::uint8_t>(lastByte & 0xFF)};
}

RoutineOnTheLoopsFrame theRefreshOnTheLoopsFrame(std::uint8_t partyZLevel) {
    return RoutineOnTheLoopsFrame{.to = kUpdateCharProp,
                                  .belowTheLoop = returnBytes(kBattleLoopRefreshCall),
                                  .in = {},
                                  .partyZLevel = partyZLevel,
                                  .exitKey = kLoopAfterTheRefreshKey};
}

void FieldStack::runOnTheFieldsStack(const std::function<void()>& work) {
    beginOnTheFieldsStack();
    struct Done {
        FieldStack& frames;
        ~Done() { frames.endOnTheFieldsStack(); }
    } done{*this};
    work();
}

void FieldStack::beginOnTheFieldsStack() { run_.emplace(); }

void FieldStack::endOnTheFieldsStack() {
    vm_.escapes()[kBattleClosedKey].armed(false);
    run_.reset();
}

std::vector<std::uint8_t> execCmdsFrame(std::uint8_t actorOffset) {
    const auto battleLoopReturn = static_cast<std::uint16_t>((kBattleLoop - 1) & 0xFFFF);
    return frameOf({{static_cast<std::uint8_t>(battleLoopReturn >> 8), static_cast<std::uint8_t>(battleLoopReturn & 0xFF)},
                    returnBytes(kExecActionCommandCall),
                    {actorOffset, kByteWideStatus}});
}

std::vector<std::uint8_t> frameOf(std::initializer_list<std::vector<std::uint8_t>> parts) {
    std::vector<std::uint8_t> frame;
    for (const std::vector<std::uint8_t>& part : parts) {
        frame.insert(frame.end(), part.begin(), part.end());
    }
    return frame;
}

void FieldStack::callOnItsFrame(const RoutineOnTheLoopsFrame& routine) {
    runOnTheLoopsFrame(routine, [&] {
        routines_.fieldCall(routine.in.a, routine.in.x, routine.in.y, kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    });
}

RoutineOnTheLoopsFrame FieldStack::frameWorkOnTheLoopsFrame(const GraphicsCall& call,
                                                             const std::vector<std::uint8_t>& routineCall,
                                                             std::uint32_t to, const char* exitKey) {
    // ExecBtlGfx's `phx`, `phy` and `php` (battle_main.asm:16370-16372), just below the loop's `jsr ExecBtlGfx` return:
    // the bytes the loop left there, read top first.
    constexpr std::uint32_t kExecBtlGfxPushes = 3;
    const auto loopBottom = static_cast<std::uint16_t>(call.stackPointer + kGraphicsCallBytesToTheLoopsBottom);
    const std::uint32_t pushesBottom = kWorkRam + loopBottom - kCallReturnBytes - kExecBtlGfxPushes;
    std::vector<std::uint8_t> pushes = vm_.read(retropp::MemoryRegion{.at = pushesBottom, .size = kExecBtlGfxPushes});
    std::reverse(pushes.begin(), pushes.end());
    // BtlGfx_01's `phx` and `phy` with both widths wide (btlgfx_main.asm:393-394), each word's high byte above.
    const std::vector<std::uint8_t> btlGfx01Pushes{
        static_cast<std::uint8_t>(kIndexAtTheFrameWait >> 8), static_cast<std::uint8_t>(kIndexAtTheFrameWait & 0xFF),
        static_cast<std::uint8_t>(call.y >> 8), static_cast<std::uint8_t>(call.y & 0xFF)};
    return RoutineOnTheLoopsFrame{
        .to = to,
        .belowTheLoop = frameOf({returnBytes(kLoopFrameWaitCall), pushes, longReturnBytes(kExecBtlGfxExtCall),
                                 btlGfx01Pushes, routineCall}),
        .in = {},
        .partyZLevel = 0,
        .exitKey = exitKey,
        .loopsBottom = loopBottom};
}

void FieldStack::graphicsCalled(const GraphicsCall& call) {
    if (run_) {
        run_->registersAtTheLastCall = RegistersAtTheLastCall{.x = call.x, .y = call.y, .status = call.status};
        if (graphics::slotOf(call.command) == kCloseBattle) {
            vm_.escapes()[kBattleClosedKey].armed(theBattleEndsOnTheFieldsStack(call.stackPointer));
        }
    }
}

void FieldStack::runTheFrameWork(RoutineOnTheLoopsFrame routine, std::uint8_t status) {
    if (!run_ || routine.exitKey == nullptr) {
        throw std::logic_error("the loop's frame wait's own work runs on the loop's frame of a battle run on the field's "
                               "stack, and names the escape its return lands on");
    }
    const char* exitKey = routine.exitKey;
    // The step's run as it stood, put back once the nested call has ended: its entry and exit keep their own call's
    // return in it.
    const FieldStackRun step = *run_;
    run_->frameWork = std::move(routine);
    struct Done {
        FieldStack& frames;
        const char* exitKey;
        const FieldStackRun& step;
        ~Done() {
            frames.vm_.escapes()[kFieldCallKey].armed(false);
            frames.vm_.escapes()[exitKey].armed(false);
            *frames.run_ = step;
        }
    } done{*this, exitKey, step};
    vm_.escapes()[kFieldCallKey].armed(true);
    vm_.escapes()[exitKey].armed(true);
    routines_.frameWorkCall(0, 0, 0, status, kBattleDataBank, kBattleDirectPage);
}

void FieldStack::runOnTheLoopsFrame(RoutineOnTheLoopsFrame routine, const std::function<void()>& work) {
    // The routine's return lands where its exit escape ends the call (kReturnLandings).
    if (routine.exitKey == nullptr) {
        throw std::invalid_argument("a routine run on the loop's frame names the escape its return lands on");
    }
    const char* exitKey = routine.exitKey;
    lastFrameBottom_ =
        static_cast<std::uint16_t>(kFieldStackTop + 1 - kLoopsFrameBytes - routine.belowTheLoop.size());
    run_.emplace();
    run_->routine = std::move(routine);
    struct Done {
        FieldStack& frames;
        const char* exitKey;
        ~Done() {
            frames.vm_.escapes()[kFieldCallKey].armed(false);
            frames.vm_.escapes()[exitKey].armed(false);
            frames.run_.reset();
        }
    } done{*this, exitKey};
    vm_.escapes()[kFieldCallKey].armed(true);
    vm_.escapes()[exitKey].armed(true);
    work();
}

void FieldStack::stepOnTheFieldsStack() {
    FieldStackRun& run = *run_;
    vm_.escapes()[kFieldCallKey].armed(true);
    if (!run.loopStack) {
        // The field's call: ExecBattle's instructions from :71, in the status, data bank and direct page the
        // field reaches them with.
        run.inTheField = true;
        vm_.escapes()[kFieldCodeEnteredKey].armed(true);
        vm_.escapes()[kBattleProgramBeginsKey].armed(true);
        routines_.fieldCall(0, 0, 0, kFieldCallStatus, kFieldDataBank, kFieldDirectPage);
    } else {
        // The loop's head as the loop reaches it from the step's last graphics call: its index registers and status,
        // data bank $7E.
        const RegistersAtTheLastCall registers = run.registersAtTheLastCall.value_or(RegistersAtTheLastCall{});
        routines_.fieldCall(0, registers.x, registers.y, registers.status, kBattleDataBank, kBattleDirectPage);
    }
    vm_.escapes()[kFieldCallKey].armed(false);
    vm_.escapes()[kFieldCodeEnteredKey].armed(false);
    vm_.escapes()[kBattleProgramBeginsKey].armed(false);
    vm_.escapes()[kLoopResumedKey].armed(false);
    run.inTheField = false;
    run.oracleReadsLeft = 0;
}

std::uint16_t FieldStack::enterTheBattle(std::uint16_t stackPointer) {
    // The escape stays armed through this answer: the core asks what stands at Battle_ext once it returns, and
    // the RTL must stand there. The instruction the RTL lands on disarms it.
    FieldStackRun& run = *run_;
    if (run.frameWork) {
        return enterTheFrameWork(stackPointer);
    }
    run.callReturn = stackPointer;
    run.oracleReadsLeft = static_cast<int>(kRtlBytes);
    // The call's return, just laid below the stack pointer the machine was parked with; and the battle's three
    // bytes from the stack pointer up, put back where the last step's end or park laid over them.
    const retropp::MemoryRegion callReturnPlace{.at = kWorkRam + stackPointer + 1, .size = kCallReturnBytes};
    const std::vector<std::uint8_t> laid = vm_.read(callReturnPlace);
    std::copy(laid.begin(), laid.end(), run.callReturnBytes.begin());
    if (run.underTheCallReturn) {
        vm_.write(retropp::MemoryRegion{.at = kWorkRam + stackPointer, .size = kRtlBytes}, *run.underTheCallReturn);
    }
    if (run.parkedCall) {
        // The parked call resumed: the return standing in at Battle_ext pops the call's own long return, and the
        // instruction it lands on disarms the field call.
        const std::uint16_t callsStackPointer = run.parkedCall->stackPointer;
        run.parkedCall.reset();
        vm_.escapes()[kCallResumedKey].armed(true);
        return callsStackPointer;
    }
    std::uint16_t top = 0;
    std::uint32_t to = 0;
    if (run.routine) {
        // A routine of the battle: the frame interrupt's frame at the loop's frame wait (with the check's own byte
        // the frame's work left over $15DB), then the loop's ten bytes laid as the real machine holds them and the
        // bytes the routine's callers leave below them, top first, which the console pushed over the interrupt's
        // after it; and the routine entered just below its callers' bytes, so that its own pushes land where the
        // real machine's do.
        layAtTheLoopsWait_(kLoopsFrameWaitStackPointer);
        const std::array<std::uint8_t, kLoopsFrameBytes> frame = loopsFrame(run.routine->partyZLevel);
        const auto loopBottom = static_cast<std::uint16_t>(kFieldStackTop + 1 - kLoopsFrameBytes);
        writeBytes(kWorkRam + loopBottom, frame);
        std::uint16_t below = loopBottom;
        for (const std::uint8_t byte : run.routine->belowTheLoop) {
            --below;
            writeByte(kWorkRam + below, byte);
        }
        top = static_cast<std::uint16_t>(below - 1);
        to = run.routine->to;
    } else if (!run.loopStack) {
        // The field's frame: FieldMain's call of ExecBattle left its return at the top of the field's stack
        // (field/reset.asm:127), and the party is the field's first object.
        const std::uint32_t fieldReturn = kExecBattleCall + kJsrLength - 1;
        const std::array<std::uint8_t, 2> returnBytes{static_cast<std::uint8_t>(fieldReturn & 0xFF),
                                                      static_cast<std::uint8_t>(fieldReturn >> 8 & 0xFF)};
        writeBytes(kWorkRam + kFieldStackTop - 1, returnBytes);
        const std::array<std::uint8_t, 2> noObject{};
        writeBytes(kFieldPartyObject, noObject);
        // ExecBattle's pushes at :77-80 go on from just below the return.
        top = static_cast<std::uint16_t>(kFieldStackTop - 2);
        to = kExecBattleAfterItsCalls;
    } else {
        top = *run.loopStack;
        const std::vector<std::uint8_t> under =
            vm_.read(retropp::MemoryRegion{.at = kWorkRam + top - (kRtlBytes - 1), .size = kRtlBytes});
        std::copy(under.begin(), under.end(), run.underTheResume.begin());
        vm_.escapes()[kLoopResumedKey].armed(true);
        to = kBattleLoop;
    }
    vm_.write(retropp::MemoryRegion{.at = kWorkRam + top - (kRtlBytes - 1), .size = kRtlBytes}, wayTo(to));
    return static_cast<std::uint16_t>(top - kRtlBytes);
}

std::uint16_t FieldStack::enterTheFrameWork(std::uint16_t stackPointer) {
    FieldStackRun& run = *run_;
    run.callReturn = stackPointer;
    run.oracleReadsLeft = static_cast<int>(kRtlBytes);
    // The long call's return, kept for the exit to lay back: BtlGfx_01's pushes are laid over it.
    const retropp::MemoryRegion callReturnPlace{.at = kWorkRam + stackPointer + 1, .size = kRtlBytes};
    const std::vector<std::uint8_t> laid = vm_.read(callReturnPlace);
    std::copy(laid.begin(), laid.end(), run.frameWorkCallReturnBytes.begin());
    // The loop's ten bytes and the bytes above the graphics call stand as the machine holds them, the frame's lay of
    // them writing what is there; the routine is entered below BtlGfx_01's pushes and its own call. No byte of the
    // interrupt's is laid: the wait's answer laid it.
    std::uint16_t below = run.frameWork->loopsBottom;
    for (const std::uint8_t byte : run.frameWork->belowTheLoop) {
        --below;
        writeByte(kWorkRam + below, byte);
    }
    const auto top = static_cast<std::uint16_t>(below - 1);
    vm_.write(retropp::MemoryRegion{.at = kWorkRam + top - (kRtlBytes - 1), .size = kRtlBytes},
                   wayTo(run.frameWork->to));
    return static_cast<std::uint16_t>(top - kRtlBytes);
}

std::uint16_t FieldStack::leaveByALongReturn() {
    if (!run_ || run_->routine || run_->frameWork) {
        throw std::logic_error("a battle goes no further by a long return only while one runs on the field's stack");
    }
    FieldStackRun& run = *run_;
    // The call returns where it pops its own return from with the stack where the call began: the `rtl` pops one
    // byte more than the call's return, so the way out is laid one byte lower, its bank where the return's high byte
    // was.
    const std::array<std::uint8_t, kRtlBytes> wayOut{run.callReturnBytes[0], run.callReturnBytes[1],
                                                     static_cast<std::uint8_t>(kBattleExt >> 16 & 0xFF)};
    const auto popsFrom = static_cast<std::uint16_t>(run.callReturn + kCallReturnBytes - kRtlBytes);
    vm_.write(retropp::MemoryRegion{.at = kWorkRam + popsFrom + 1, .size = kRtlBytes}, wayOut);
    run.oracleReadsLeft = static_cast<int>(kRtlBytes);
    return popsFrom;
}

std::uint16_t FieldStack::parkAtTheCall(const GraphicsCall& call) {
    if (!run_ || run_->routine || run_->frameWork) {
        throw std::logic_error("a battle parks at a graphics call only while one runs on the field's stack");
    }
    FieldStackRun& run = *run_;
    const std::vector<std::uint8_t> battles =
        vm_.read(retropp::MemoryRegion{.at = kWorkRam + run.callReturn, .size = kRtlBytes});
    run.underTheCallReturn.emplace();
    std::copy(battles.begin(), battles.end(), run.underTheCallReturn->begin());
    run.parkedCall = call;
    return leaveByALongReturn();
}

void FieldStack::resumeTheCall() {
    if (!parked()) {
        throw std::logic_error("a graphics call is resumed only where the battle is parked at one");
    }
    const GraphicsCall call = *run_->parkedCall;
    vm_.escapes()[kFieldCallKey].armed(true);
    routines_.fieldCall(call.accumulator, call.x, call.y, call.status, kBattleDataBank, kBattleDirectPage);
    vm_.escapes()[kFieldCallKey].armed(false);
    vm_.escapes()[kCallResumedKey].armed(false);
    run_->oracleReadsLeft = 0;
}

std::uint16_t FieldStack::leaveTheStep(std::uint16_t stackPointer) {
    if (!run_) {
        return stackPointer;
    }
    FieldStackRun& run = *run_;
    if (run.frameWork) {
        // The frame's work ends: the long call's return laid back for the exit's RTL to pop.
        vm_.write(retropp::MemoryRegion{.at = kWorkRam + run.callReturn + 1, .size = kRtlBytes},
                       run.frameWorkCallReturnBytes);
        run.oracleReadsLeft = static_cast<int>(kRtlBytes);
        return run.callReturn;
    }
    run.loopStack = stackPointer;
    // The call's return laid back for the return standing in here to pop, keeping what the battle had from the call's
    // stack pointer up.
    const std::vector<std::uint8_t> battles =
        vm_.read(retropp::MemoryRegion{.at = kWorkRam + run.callReturn, .size = kRtlBytes});
    run.underTheCallReturn.emplace();
    std::copy(battles.begin(), battles.end(), run.underTheCallReturn->begin());
    vm_.write(retropp::MemoryRegion{.at = kWorkRam + run.callReturn + 1, .size = kCallReturnBytes},
              run.callReturnBytes);
    run.oracleReadsLeft = static_cast<int>(kCallReturnBytes);
    return run.callReturn;
}

}  // namespace ostinato::cartridge
