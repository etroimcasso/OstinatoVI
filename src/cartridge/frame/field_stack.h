// A battle run on the field's stack, as the shipped game runs it: the field's call of the battle and the frame it
// lays, each loop step entered and left through the machine's escapes, which seat the stack pointer; a graphics call
// the battle is parked at and resumed from; and one routine of the battle run on the frame its callers give it below
// the loop's, entered and left the same way.
//
//     cartridge::FieldStack frames{machine, cells, layAtTheLoopsWait};
//     frames.runOnTheFieldsStack([&] {
//         frames.stepOnTheFieldsStack();   // the field's call, to the loop's first frame wait or the step's end
//         frames.stepOnTheFieldsStack();   // the next step, from the loop's head
//     });
//
//     // A battle the host plays a frame at a time: begun, its graphics calls that spend frames parked from the
//     // graphics entry's answer, which returns by RTL from the stack pointer given, and resumed once the host has
//     // played them.
//     frames.beginOnTheFieldsStack();
//     frames.stepOnTheFieldsStack();      // the field's call, to the battle's first park
//     return frames.parkAtTheCall(call);  // in the graphics entry's answer
//     // ... on a later frame of the host's:
//     frames.resumeTheCall();             // goes on to the battle's next park or step's end
//     // ... and once the battle has closed:
//     frames.endOnTheFieldsStack();
//
// The machine's field-call escape enters the battle through enterTheBattle() and a step's end leaves it through
// leaveTheStep(); whoever answers the machine's hooks hands both on here. The frames are written through `cells`.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <optional>
#include <vector>

#include "cartridge/calls.h"
#include "cartridge/cell_writer.h"
#include "cartridge/machine.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

// The ten bytes every routine of the loop runs below: the field's frame and the battle's status.
inline constexpr std::size_t kLoopsFrameBytes = 10;
// From the stack pointer a graphics call is made with to the lowest of the loop's ten bytes, when the loop makes the
// call: ExecBtlGfx's long call's return (3), its `php`, `phy` and `phx` (3, both register widths narrow) and the
// loop's `jsr ExecBtlGfx` return (2), and one more to the byte above them (battle_main.asm:73, :16370-16383).
inline constexpr std::uint16_t kGraphicsCallBytesToTheLoopsBottom = 9;

// TerminateBattle's `plp` (battle_main.asm:153) when the battle ends on the field's stack: BattleMain's `php` one above
// it, the lowest of the loop's ten bytes, and ExecBattle's `jsl Battle_ext` return above that, which the `rtl` pops.
inline constexpr std::uint16_t kStackPointerAtTheBattlesEnd = routines::kFieldStackTop - kLoopsFrameBytes;
// From the stack pointer TerminateBattle's close call is made with to the stack pointer at its `plp`: ExecBtlGfx's
// long call's return, its three narrow pushes and TerminateBattle's `jsr ExecBtlGfx` return (:151, :16370-16383).
inline constexpr std::uint16_t kCloseCallBytesToTheEnd = 8;
static_assert(kStackPointerAtTheBattlesEnd + 1 == routines::kLoopsFrameWaitStackPointer +
                                                      routines::kGraphicsProgramBytesToTheWait +
                                                      kGraphicsCallBytesToTheLoopsBottom,
              "the loop makes its calls from the depth TerminateBattle makes its close call at");

// Whether the battle ends on the field's stack: its close call (graphics command $09) made at the loop's own depth,
// so that TerminateBattle's `rtl` pops ExecBattle's return. A battle program running nested deeper ends elsewhere,
// and its `plp` and `rtl` pop what the console's would.
[[nodiscard]] constexpr bool theBattleEndsOnTheFieldsStack(std::uint16_t closeCallStackPointer) {
    return closeCallStackPointer + kCloseCallBytesToTheEnd == kStackPointerAtTheBattlesEnd;
}

// The registers a routine run on the loop's frame is entered with: the accumulator wide, X and Y.
struct RoutineRegisters {
    std::uint16_t a = 0;
    std::uint16_t x = 0;
    std::uint16_t y = 0;
};

// A routine run on the frame its callers give it, below the loop's own: the routine; the bytes its callers leave
// on the stack under the ten of the field's frame and the battle's status, top first (returnBytes(),
// longReturnBytes()); the registers it is entered with; the party's z-level the field called the battle with; and
// the key of the escape that ends the call where its return lands (routines::kReturnLandings).
struct RoutineOnTheLoopsFrame {
    std::uint32_t to = 0;
    std::vector<std::uint8_t> belowTheLoop;
    RoutineRegisters in;
    std::uint8_t partyZLevel = 0;
    const char* exitKey = nullptr;
    // The lowest of the loop's ten bytes, under which `belowTheLoop` is laid: the field's own loop, at the top of its
    // stack, unless the loop runs deeper (frameWorkOnTheLoopsFrame()).
    std::uint16_t loopsBottom = routines::kFieldStackTop + 1 - kLoopsFrameBytes;
};

// The registers and status the battle program held at its last graphics call (GraphicsCall::x, y and status): the
// loop's head is entered with them on the step after, as the loop reaches it from that call.
struct RegistersAtTheLastCall {
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    std::uint8_t status = routines::kByteWideStatus;
};

// A battle being run on the field's stack, or one routine of its loop.
struct FieldStackRun {
    // The routine being run on the loop's frame, in place of a step of the battle.
    std::optional<RoutineOnTheLoopsFrame> routine;
    // A routine of the loop's frame wait's own work being run on the loop's frame inside a step (runTheFrameWork()):
    // the loop's ten bytes and the graphics call's stand as the machine holds them. Its call's long return, laid back
    // for the exit's RTL to pop.
    std::optional<RoutineOnTheLoopsFrame> frameWork;
    std::array<std::uint8_t, 3> frameWorkCallReturnBytes{};
    // The stack pointer the call's own return is popped from: the step's end returns there.
    std::uint16_t callReturn = 0;
    // The loop's head's stack pointer, once a step has ended there: the next step resumes on it.
    std::optional<std::uint16_t> loopStack;
    // The field's instructions before BattleMain are running: their reads are the field's, and their writes are the
    // frame the battle runs below.
    bool inTheField = false;
    // The stack reads still to come of the return that stands in at Battle_ext, which enters the field's code or
    // the loop's head, or of the one that stands in at a step's end, which leaves by the call's return: the
    // runner's, not the guest's.
    int oracleReadsLeft = 0;
    // The call's return as the call laid it, and the three bytes the battle had from the call's stack pointer up when
    // the call last ended: a machine parked inside the field has its stack pointer on the field's page, where the
    // battle's frame and frames lie, so a step's end puts the call's return back for its own return to pop, a park
    // lays its way out over the three, and the next entry puts the battle's three bytes back.
    std::array<std::uint8_t, 2> callReturnBytes{};
    std::optional<std::array<std::uint8_t, 3>> underTheCallReturn;
    // The graphics call the battle is parked at (parkAtTheCall()), which the next entry resumes.
    std::optional<GraphicsCall> parkedCall;
    // The three bytes under a resumed step's entry, put back once the loop's head has run its first instruction.
    std::array<std::uint8_t, 3> underTheResume{};
    // The registers the last graphics call was made with, which the next step's entry at the loop's head takes.
    std::optional<RegistersAtTheLastCall> registersAtTheLastCall;
};

// The bytes a call leaves on the stack, top first: its return, the address of its last byte — the high byte, then
// the low — for a `jsr` at `call`; with the bank above them for a `jsl`.
[[nodiscard]] std::vector<std::uint8_t> returnBytes(std::uint32_t call);
[[nodiscard]] std::vector<std::uint8_t> longReturnBytes(std::uint32_t call);
// The refresh as the loop calls it (BattleLoop :74), its return landing on the loop's next instruction.
[[nodiscard]] RoutineOnTheLoopsFrame theRefreshOnTheLoopsFrame(std::uint8_t partyZLevel);
// The bytes below the loop's down to ExecCmd's own pushes, top first, for an action of the battler at
// `actorOffset`: ExecAction's `pea BattleLoop-1` (:197), the return of its `jsr ExecCmd` (:267), and ExecCmd's
// `phx` and `php` (:3091-3092), the status the battle's narrow one.
[[nodiscard]] std::vector<std::uint8_t> execCmdsFrame(std::uint8_t actorOffset);
// A frame's bytes below the loop's, top first, from its parts in order.
[[nodiscard]] std::vector<std::uint8_t> frameOf(std::initializer_list<std::vector<std::uint8_t>> parts);

class FieldStack {
public:
    // A runner on `machine`, writing the frames through `cells`; `layAtTheLoopsWait` lays the frame interrupt's frame
    // at the loop's frame wait, given the wait's stack pointer, when a routine is entered on the loop's frame.
    // All three must outlive the runner.
    FieldStack(Machine& machine, CellWriter& cells, std::function<void(std::uint16_t)> layAtTheLoopsWait);

    FieldStack(const FieldStack&) = delete;
    FieldStack& operator=(const FieldStack&) = delete;

    // The run under way: a battle on the field's stack, a routine on the loop's frame, or none.
    [[nodiscard]] std::optional<FieldStackRun>& run() noexcept { return run_; }
    // The lowest cell of the stack page the last routine's frame holds, until a routine run takes it.
    [[nodiscard]] std::optional<std::uint16_t>& lastFrameBottom() noexcept { return lastFrameBottom_; }

    // `work` with a battle run on the field's stack: the field's frame laid for its first step, and nothing of the
    // run kept after, TerminateBattle's return disarmed.
    void runOnTheFieldsStack(const std::function<void()>& work);
    // The same run begun and ended apart, for a battle that runs across a host's frames: beginOnTheFieldsStack() opens
    // it, and endOnTheFieldsStack() keeps nothing of it and disarms TerminateBattle's return.
    void beginOnTheFieldsStack();
    void endOnTheFieldsStack();
    // One step of the battle being run on the field's stack: its first, from the field's call, or the next from the
    // loop's head.
    void stepOnTheFieldsStack();
    // `work` with `routine` entered on the frame its callers give it. `work` makes the call at Battle_ext
    // (Machine::Routines::fieldCall) with the routine's registers; the field-call escape lays the field's frame, the
    // field's call into the battle program, BattleMain's status, the bytes the routine's callers leave below them and
    // what lies below the records at the loop's wait, and enters the routine below them; the routine's return lands
    // where the routine's exit escape stands, which ends the call. Nothing of the run is kept after.
    void runOnTheLoopsFrame(RoutineOnTheLoopsFrame routine, const std::function<void()>& work);
    // `routine` called at Battle_ext on its frame with its registers, both register widths narrow, in the battle's
    // data bank and direct page.
    void callOnItsFrame(const RoutineOnTheLoopsFrame& routine);
    // A routine of the loop's frame wait's own work, `to`, entered where BtlGfx_01 enters it from the loop's frame
    // wait `call`: below the loop's ten bytes, the loop's `jsr ExecBtlGfx`, ExecBtlGfx's narrow X, Y and status as
    // the stack holds them, its long call of the graphics program, BtlGfx_01's two wide index registers — X the frame
    // wait's place in the command table (routines::kIndexAtTheFrameWait), Y the loop's own (GraphicsCall::y) — and
    // the routine's own call, `routineCall`, top first, the loop's bottom where `call`'s stack pointer puts it; its
    // return lands on the escape `exitKey` names.
    [[nodiscard]] RoutineOnTheLoopsFrame frameWorkOnTheLoopsFrame(const GraphicsCall& call,
                                                                  const std::vector<std::uint8_t>& routineCall,
                                                                  std::uint32_t to, const char* exitKey);
    // A graphics call made by a battle run on the field's stack: its registers are the ones the next step's entry
    // at the loop's head takes. Its close call (graphics command $09) arms TerminateBattle's return
    // (routines::kBattleClosedKey) where the battle closes on the field's stack (theBattleEndsOnTheFieldsStack()),
    // and disarms it where the battle program runs nested deeper, whose `plp` and `rtl` then run as the console's.
    void graphicsCalled(const GraphicsCall& call);
    // `routine`, part of the loop's frame wait's own work, run on the loop's frame from inside the wait's answer, in
    // `status`, so that its pushes land where the real machine's do: the call at Battle_ext is made again, the
    // field-call escape lays the bytes below the graphics call and enters the routine below them, laying nothing
    // below the records (the wait's answer laid it, and the frame's work before may have written over it since), and
    // the routine's return lands on its exit, which ends the nested call. The step's run is left as it stood.
    void runTheFrameWork(RoutineOnTheLoopsFrame routine, std::uint8_t status);

    // The field-call escape's answer, with `stackPointer` the call's, below its return: the field's frame laid and
    // its code entered for a battle's first step, a parked graphics call's own return popped for a call resumed, the
    // loop's head entered for every step after, a routine entered on its frame. Returns the stack pointer the return
    // standing in at Battle_ext pops from.
    [[nodiscard]] std::uint16_t enterTheBattle(std::uint16_t stackPointer);
    // The stack pointer a step's end returns from: the call's own return while a battle runs on the field's stack,
    // `stackPointer` itself (the routine's own caller) otherwise.
    [[nodiscard]] std::uint16_t leaveTheStep(std::uint16_t stackPointer);
    // The battle run on the field's stack goes no further from code outside the battle program's bank that returns
    // by `rtl` in its place — the graphics entry's answer, the reset vector's code: the way out of the call the machine
    // was given — the call's own return, in the battle program's bank — laid where that `rtl` pops it so that it
    // leaves the stack where the call began, and the stack pointer it pops from returned. Throws std::logic_error with
    // no battle running there.
    [[nodiscard]] std::uint16_t leaveByALongReturn();
    // The battle run on the field's stack parked at graphics call `call`, from the graphics entry's answer: the same
    // way out laid, the three bytes it lays over kept for the resume, and the call kept. The call counts returned and
    // the machine is parked with the whole stack below the call as the console holds it. Returns the stack pointer
    // the answer's `rtl` pops from. Throws std::logic_error with no battle running there.
    [[nodiscard]] std::uint16_t parkAtTheCall(const GraphicsCall& call);
    // The battle parked at a graphics call goes on from it: the call at Battle_ext made with the call's accumulator,
    // index registers and status, in the battle's data bank and direct page; its entry puts the three bytes back and
    // seats the stack pointer at the call's, so the return standing in at Battle_ext pops the call's own long return
    // and the battle program goes on at ExecBtlGfx's `plp; ply; plx; rts` (routines::kExecBtlGfxAfterItsCall), which
    // restores the rest. The call returns at the battle's next park or step's end. Throws std::logic_error with no
    // call parked.
    void resumeTheCall();
    // A graphics call is parked.
    [[nodiscard]] bool parked() const noexcept { return run_ && run_->parkedCall.has_value(); }

private:
    // The field-call escape's answer for the loop's frame wait's own work, with `stackPointer` the long call's, below
    // its return: the bytes below the graphics call laid and the routine entered below them.
    [[nodiscard]] std::uint16_t enterTheFrameWork(std::uint16_t stackPointer);
    void writeBytes(std::uint32_t at, std::span<const std::uint8_t> bytes);
    void writeByte(std::uint32_t at, std::uint8_t value);

    retropp::Vm::SNES& vm_;
    Machine::Routines& routines_;
    CellWriter& cells_;
    std::function<void(std::uint16_t)> layAtTheLoopsWait_;
    std::optional<FieldStackRun> run_;
    std::optional<std::uint16_t> lastFrameBottom_;
};

}  // namespace ostinato::cartridge
