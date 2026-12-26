# Frames: the field's stack and the interrupt's

The shipped game calls its battle from the field, on the field's stack, and every loop step, graphics call and frame wait of the battle stands on that stack where the field's call left it. A machine with no field and no interrupt running has those frames laid instead. `cartridge::FieldStack` runs a battle there a step at a time, parks it at a graphics call and resumes it, and runs one routine of the battle on the frame its callers give it; `cartridge/frame/interrupt_frame.h` names what the frame interrupt leaves below a frame wait.

## Files

| File | Holds |
|---|---|
| `src/cartridge/frame/field_stack.h` | `FieldStack`, `FieldStackRun`, `RoutineOnTheLoopsFrame`, `RoutineRegisters`, `RegistersAtTheLastCall`, `theRefreshOnTheLoopsFrame()`, `execCmdsFrame()`, `returnBytes()`, `longReturnBytes()`, `frameOf()`, `theBattleEndsOnTheFieldsStack()`, `kLoopsFrameBytes` |
| `src/cartridge/frame/interrupt_frame.h` | `byteTheInterruptLeaves()`, `theInterruptLeavesAByteThere()`, `RegistersAtTheLoopsCall`, `statusTheInterruptPushesAtTheLoopsWait()`, `checkTheStatusAtACall()`, `theInterruptCrashesAtTheLoopsWait()`, `aWaitsStackLiesOutsideWorkRam()` |

## A battle on the field's stack

```cpp
#include "cartridge/frame/field_stack.h"

cartridge::FieldStack frames{machine, cells, layAtTheLoopsWait};
frames.runOnTheFieldsStack([&] {
    frames.stepOnTheFieldsStack();   // the field's call, to the loop's first frame wait or the step's end
    frames.stepOnTheFieldsStack();   // the next step, from the loop's head
});
```

`cells` is the `CellWriter` the frames are written through ([laying.md](laying.md)), and `layAtTheLoopsWait` lays the frame interrupt's frame at the loop's frame wait given its stack pointer. The machine's field-call escape enters the battle through `FieldStack::enterTheBattle()` and a step's end leaves it through `leaveTheStep()`; whoever answers the machine's hooks hands both on to the field stack. The first step lays the field's frame and enters the field's code; each step after enters the loop's head with the registers and status the battle program held at its last graphics call (`RegistersAtTheLastCall`), as the loop reaches its head from that call. The battle closes on the field's stack where its close call (graphics command `$09`) is made at the loop's own depth (`theBattleEndsOnTheFieldsStack()`): `graphicsCalled()` arms `TerminateBattle`'s return there, and a battle program running nested deeper is left to run its `plp` and `rtl` as the console's would.

`leaveByALongReturn()` ends the run from code outside the battle program's bank that returns by `rtl` in its place — the graphics entry's answer, the reset vector's code: the call's own return is laid where that `rtl` pops it, so the bound call comes back where it began.

## Parking at a graphics call

A battle a host plays a frame at a time is begun, parked at each graphics call whose answer spends frames, and resumed once the host has played them:

```cpp
frames.beginOnTheFieldsStack();
frames.stepOnTheFieldsStack();        // the field's call, to the battle's first park
return frames.parkAtTheCall(call);    // inside the graphics entry's answer
// ... on a later frame of the host's:
frames.resumeTheCall();               // on to the battle's next park or step's end
// ... once the battle has closed:
frames.endOnTheFieldsStack();
```

`parkAtTheCall()` lays the same way out, keeps the three bytes it lays over and the call, and returns the stack pointer the answer's `rtl` pops from: the bound call counts as returned, and the machine is parked with the whole stack below the call as the console holds it. `resumeTheCall()` makes the call at `Battle_ext` again with the parked call's accumulator, index registers and status; its entry puts the three bytes back and seats the stack pointer at the call's, so the return standing in at `Battle_ext` pops the call's own long return and the battle program goes on at `ExecBtlGfx`'s `plp; ply; plx; rts`. `parked()` says whether a call is parked.

## A routine on its callers' frame

`runOnTheLoopsFrame(routine, work)` enters one routine of the battle on the frame its callers give it, below the loop's ten bytes — the field's frame and the battle's status — with the bytes its callers leave on the stack, top first, and the registers it is entered with (`RoutineOnTheLoopsFrame`); its return lands on the exit escape the routine names, which ends the call. `theRefreshOnTheLoopsFrame()` is the loop's call of the equipment refresh, and `execCmdsFrame()` the frame below a command's body. `runTheFrameWork(routine, status)` runs a piece of the loop's frame wait's own work — the look refresh, the clock — on the loop's frame from inside the wait's answer, so its pushes land where the real machine's do; `frameWorkOnTheLoopsFrame()` lays that frame from the wait's call.

## The frame interrupt's frame

The interrupt that ends a frame wait pushes a sixteen-byte frame below the wait's stack pointer. `byteTheInterruptLeaves(cell, waitStackPointer, loopsCall)` names the byte it leaves at `cell`: the program bank, the status twice, the accumulator, X, Y, the data bank, the direct page and a zero word, each from the graphics program's registers at its wait or the battle's. The statuses and Y are known at the loop's own wait alone, from the loop's call (`RegistersAtTheLoopsCall`): Y its Y, and the status `kStatusTheInterruptPushesWithOverflowClear` (`$24`) with the call's overflow bit (`statusTheInterruptPushesAtTheLoopsWait()`). It throws `std::logic_error` for the program counter's two bytes, whose value depends on where in its wait the interrupt lands, for a status or Y byte with no loop's call given, and for a cell outside the frame.

```cpp
const std::uint8_t actor = cartridge::byteTheInterruptLeaves(cells::kBelowTheRecordsActor, 0x15E0);
// the accumulator's high byte: 0, the byte a win's or a loss's wrap-up waits leave at $15DB
```

`checkTheStatusAtACall(call, liveStatus)` holds the status every graphics call is made in to the four bits every call is made with (`kStatusBitsAtEveryCall`): the accumulator narrow and the index registers wide, interrupts disabled and decimal clear. It throws naming the command and the status when one differs.

Two waits are ones the console cannot go on from. `theInterruptCrashesAtTheLoopsWait(stackPointer)` is a loop frame wait so deep that the frame interrupt's handler, landing as deep below it as it lands at its deepest, writes over the interrupt trampolines at `$7E:1500-$1507`; `aWaitsStackLiesOutsideWorkRam(stackPointer)` is a wait whose stack lies outside work RAM's stack, where the console's pushes go into the register space. A battle run on a machine with no interrupt is stalled at either ([battle.md](battle.md#how-a-battle-settles)).

## Where to change it

| To change | Edit |
|---|---|
| The field's frame and the entry | `enterTheBattle()` in `src/cartridge/frame/field_stack.cpp` |
| How a park is laid and resumed | `parkAtTheCall()` and `resumeTheCall()` in `src/cartridge/frame/field_stack.cpp` |
| A frame for another routine | a `RoutineOnTheLoopsFrame` built as `theRefreshOnTheLoopsFrame()` builds one, its exit key in `src/cartridge/routines.h` |
| The interrupt's frame and the stall rules | `src/cartridge/frame/interrupt_frame.cpp` |
