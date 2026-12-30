# The machine

`cartridge::Machine` is a SNES machine from the engine (`retropp::Vm::SNES`) with the player's cartridge image hosted on it, started as far as the game's reset code and parked there, the cartridge's routines bound where the US cartridges hold them, and the escapes a battle run on it needs declared. Nothing of a battle is kept in the machine: what its escapes find is handed to a `MachineHooks`, and whoever runs a battle on it — a `BattleRun` in the game, the oracle in the tests — answers them.

## Files

| File | Holds |
|---|---|
| `src/cartridge/machine.h` | `Machine`, `Machine::Routines` and its call shapes, `MachineHooks` |
| `src/cartridge/routines.h` | every routine's address and the calls that return to it, the opening bytes an image is checked by, the escapes' keys, the sites of a jump past a table, the BRK landing, the end check's decision points, the field stack's top |
| `src/cartridge/calls.h` | `GraphicsCall`, `SoundCall`: a call as the machine records it at the entry |
| `src/cartridge/graphics_commands.h` | the graphics program's commands by number (`cartridge::graphics`), `slotOf()` |
| `src/cartridge/past_a_table.h` | `indexPastTheTable()`: the index a jump past a table is about to take |
| `src/cartridge/course.h` | `HandedCourse`: how a battle the machine runs goes |

## Hosting and starting

```cpp
#include "cartridge/machine.h"

class Hooks final : public cartridge::MachineHooks { /* ... */ };

Hooks hooks;
cartridge::Machine machine{image, hooks};   // the image without a copier header
machine.start();                            // from a tick of a run loop, once
machine.routines().calcMagicDmg(x, status, dataBank, directPage);
```

The constructor hosts the image (`Vm::hostRom()`), checks the opening bytes of every routine it binds and the cartridge's three tables — the AI's conditions, the command bodies and the graphics commands — against the US cartridges', binds the routines and declares the escapes. A routine or a table anywhere else throws `std::runtime_error` naming it, and so the machine refuses the Japanese cartridge, whose code sits elsewhere. `start()` runs the machine on the run loop's tick until the reset code's switch to native mode is reached and parks it there, the processor in the mode the game's code is written for; it throws `std::runtime_error` when the reset code is not reached. `atReset()` says whether the machine is parked there, and `parkedState()` is the machine as `start()` parked it (`Vm::state()`): a host that runs a battle from the same start again restores it with `Vm::restore()`, and whatever an earlier run left in memory — a landing that ran work RAM as code among it — is gone, while the escapes, watches and routines stay as they are.

The machine is parked before the reset code loads the sound driver, so the sound program's entry is answered in its place (`MachineHooks::soundCalled()`).

## The routines

`Machine::Routines` binds each routine the port is held up against, by name: the damage and status routines, the special effects, the level-up and the spell learning, the AI's routines (the condition routines by the game's numbering, each where the cartridge's table points), the commands' bodies, a win's rewards and the items obtained, the write-back (`updateSram`) and the title program's decompressor. Each is a `retropp::Routine` of one of the call shapes the header names — the registers it is entered with and what it returns, the AI's answer read from the carry. Two are the battle's own entries: `fieldCall`, the field's call of the battle at `Battle_ext`, and `frameWorkCall`, the same call made long for the loop's frame wait's own work. The graphics program's routines for the party's sheets, looks and place in the scene (`initCharGfxMain`, `updateCharPal`, `refreshALook`, `copyStatusesForGraphics`, `sceneInit`, `initCharMenuOrder`) and its clock (`updateBattleTime`) are bound for `cartridge::Battle`, which runs them where the graphics program runs them.

## The escapes and the hooks

Each escape but the one `start()` parks at is declared disarmed. Whoever runs a battle arms the ones it needs through `vm().escapes()` by the keys in `cartridge/routines.h`, and the escapes hand on to the hooks, from inside a bound call while the machine runs:

| Hook | Called at |
|---|---|
| `enterTheBattle(stackPointer)` | the field's call of the battle at `Battle_ext`; returns the stack pointer the return standing in there pops from — into the field's code, the loop's head, or a parked call's own return |
| `battleProgramBegan()` | `BattleMain`'s first instruction |
| `loopResumed()` | the loop's head's first instruction on a step resumed there |
| `reachedTheFrameWait()` | the loop's frame wait next (`BattleLoop`'s graphics command `$01`) |
| `endTheStep(stackPointer, closed)` | the loop's head reached, or `TerminateBattle`'s return where the battle closes on the field's stack |
| `leaveTheStep(stackPointer)` | a routine run on its callers' frame reaching the exit its return landing names |
| `graphicsCalled(call)` | every call of the graphics program's entry, with the cells and registers it is made with (`GraphicsCall`); returns the stack pointer the answer returns from by RTL |
| `resetVectorReached(stackPointer)` | the reset vector's code (`routines::kJmpReset`, `$C0:FF00`) |
| `soundCalled(call)` | every call of the sound program's entry, made by the graphics program |

A `GraphicsCall` holds what the graphics program reads at its entry — the command, the party slot (`$7E:0010`), the battle script's first five bytes, the item record an obtained item is handed over in, the four message variables, the formation's and the field's flag bytes the celebration reads — and the registers the call is made with: the stack pointer, X, Y, the accumulator and the status `ExecBtlGfx` saved. The command a call runs is its byte's low seven bits (`graphics::slotOf()`).

## The jumps past a table

`indexPastTheTable(machine, where)`, read in the handler of the escape at `routines::kLevelUpBonusIndex`, `kCommandIndex` or `kAttacksCommandIndex`, is the index the next instruction takes when it lands past the table, and nothing when it lands in it:

```cpp
if (const std::optional<std::uint8_t> index = cartridge::indexPastTheTable(machine, battle::PastATable::Command)) {
    // the jump at routines::kCommandCall goes past the command bodies with *index
}
```

A level up's index is the bonus byte of the esper the leveled record holds, found through the party slot the level-up loop names; a slot no record holds reads the record past the records, across into the next bank. A command's is the command. Where a jump lands, a BRK or a COP lands on `routines::kBreakLanding` (`$C0:FFFF`, where both native vectors point), the level up's dispatch returns to `kLevelUpBonusDispatchReturn` and the command's to `kCommandDispatchReturn`.

## Where to change it

| To change | Edit |
|---|---|
| Bind another routine | `Machine::Routines` and `bindRoutines()` in `src/cartridge/machine.cpp`, its address and opening bytes in `src/cartridge/routines.h` |
| Watch another place | an escape in `declareTheEscapes()`, its key in `src/cartridge/routines.h`, and a hook in `MachineHooks` |
| What a graphics call records | `GraphicsCall` in `src/cartridge/calls.h` and the graphics escape in `src/cartridge/machine.cpp` |
