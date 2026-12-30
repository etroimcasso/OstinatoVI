# Reading a running battle

What a battle the cartridge's battle program runs is read back as, in the port's own types: the requests a graphics call asks of the presentation, the battle script it plays, the picture's view, the party's looks and place in the scene, the bytes past the party's records, and what the game keeps. And, for a landing past one of the battle program's tables, which program on the console last wrote each cell it reads.

## Files

| File | Holds |
|---|---|
| `src/cartridge/read/requests.h` | `requestsOf()` |
| `src/cartridge/read/script.h`, `script_families.h` | `readScript()`, `ScriptBytes`, `ScriptCommandRead`, `scriptSlotOf()` |
| `src/cartridge/read/params.h` | `frameParamsFromBytes()`, `reflectedShown()`: a params block and a bounce read back |
| `src/cartridge/read/shown_battle.h` | `shownBattleFrom()` |
| `src/cartridge/read/looks.h` | `looksOn()` |
| `src/cartridge/read/shown_party.h` | `shownPartyOn()`, `ShownPartyCells` |
| `src/cartridge/read/past_the_records.h` | `pastTheRecordsOn()` |
| `src/cartridge/read/write_back.h` | `writeBackOn()`, `WriteBackResult`, `partyOn()`, `itemsObtainedTailOn()`, `beginningOn()`, `RunBeginning`, `resultOn()`, `resultDifferences()` |
| `src/cartridge/read/reads.h` | a byte, a word or a run of the machine's memory |
| `src/cartridge/cells/cell_writers.h` | `writersOf()`, `cellWriters()`, `CellWriters`, `LandingReadWriter`, `LandingReadHolder`, `heldBy()`, `MeasuredBattle` |
| `src/cartridge/cells/landing_reads.h` | `cellALandingReads()`, `landingReadsOf()`, `cellsALandingReads()`, `landingReadsOfTheCells()` |

## What a graphics call asks for

```cpp
#include "cartridge/read/requests.h"

for (const battle::BattleRequest& request : cartridge::requestsOf(call, script)) {
    std::visit(presentation, request);
}
```

`requestsOf(call, script)` answers a graphics call with the battle requests the port's own battle makes where it does what the call does. `script` is the script the call plays, read at the call (`readScript()`), and is read only for `$04`. The command a call runs is its byte's low seven bits (`$84` plays a script as `$04` does).

| Command | Requests |
|---|---|
| `$00` | `OpenBattleScene` |
| `$01` | none: a frame wait, whose frame is the host's next |
| `$02` | `OpenBattleMenu` for the slot byte's party slot, the monster's menu where `kControllingMonsterBit` is set |
| `$03` | `CloseBattleMenu` for the slot byte's party slot |
| `$04` | `RunBattleScript` holding the script's commands; a command whose handler returns at once and the params step show nothing and are left out |
| `$05` | `AddItemObtained` of the item in the call's item record |
| `$06` | `RefreshMonsterNames` |
| `$07` | none: its handler returns at once |
| `$08` | the celebration as the port's end asks for it: `CloseBattleMenu` for slots 0 to 3 and a `RunBattleScript` holding a `Wait`; then, where the formation's fanfare bit (`$7E:2F49` bit 1) is clear, `VictoryFanfare` unless the field's music bit (`$7E:11E4` bit 3) is set, and a `RunBattleScript` holding battle event 1 |
| `$09` | `CloseBattleScene` |
| `$0A` | none: the items obtained join the inventory, which the battle program reads back itself |
| `$0B` | `RefreshBattleMenu` for the slot byte's party slot |
| `$0C` | `ScrollFinalBattleBackground` |

`requestsOf()` throws `std::logic_error` naming the byte for what the console would show and the port's script has no kind for — an attack's message text (`$0A` in a script), a name of a kind the port has none for, a script command past the script table's 27 rows — and for `$0D`, which the battle program never asks for, and a command of `$0E` or more, which the graphics program would jump past its table with.

## A battle script

```cpp
const cartridge::ScriptBytes bytes{.queue = queue, .paramsBlocks = blocks, .numeralBuffers = numerals,
                                   .messageVariables = variables};
const std::vector<cartridge::ScriptCommandRead> script = cartridge::readScript(bytes);
```

`readScript()` reads the queue as the graphics program reads it when the script starts to play: four bytes a command from `$7E:2D6E` up to the command `$FF`; an animation, a bounce off Reflect, a Launcher's hits and the pointer step each take the next sixteen-byte params block from `$7E:2C6E`; the ready stance reads the next block and leaves it; every numerals-at-once command takes the next twenty-byte buffer from `$7E:2BCE`; a message's two numbers are the first two of the four message variables. `script[i].command` is the port's command the queue's *i*-th command shows, or none. A command's slot is its byte's low seven bits (`scriptSlotOf()`).

## The picture's view and the scene

`shownBattleFrom(machine, version, ending)` reads `battle::ShownBattle` off the cells the battle program and the graphics program keep it in — the same view the port's own battle fills (`battle::shownBattleOf()`), so the battle screen draws either the same way. The version and the ending playing are the two fields that are no cells: the caller knows the version from the image it hosts, and the ending is the run's (`BattleRun::ending()`). A party member's record is the one of the sixteen its record offset names; an offset past them, or between two, names none.

`looksOn()` reads the party's looks (`battle::PartyLooks`) from the graphics program's cells, `shownPartyOn()` the cells past `$7E:3FFF` that show the party as the scene sets it up — the slots shown in the party, the HUD's lines, the cast's places, the background shown — and `pastTheRecordsOn()` the bytes past the party's records in work RAM's second bank.

## What the game keeps

`writeBackOn(vm)` reads what the game keeps as the write-back (`UpdateSRAM`) leaves it: the party as its cells hold it, the inventory, the battle switches, the battles Gau can find on the Veldt, what lies past the party's records, and the field's cells the battle hands back. `resultOn(vm, beginning, ending)` reads the same cells as the field takes a battle back, as a `battle::BattleResult`:

```cpp
const cartridge::RunBeginning beginning = cartridge::beginningOn(machine.vm());   // the start laid
// ... the battle runs to its close ...
const battle::BattleResult result = cartridge::resultOn(machine.vm(), beginning, endingObserved);
```

The field's direct page is read as the cells that differ from the beginning's, the Veldt formation as the one Veldt bit set since (a `std::logic_error` for more than one), and Shadow and Gau leaving as their bits cleared since. The outcome is the ending the battle program decided; a battle that reached its close with none decided is read from the switches as the field reads them. `resultDifferences(port, run, pageBefore)` names, a line each, where two results of one battle differ.

## The cells another program left

A battle kept running beside the port's holds a cell's own byte where the battle program or its clock wrote it last. What the graphics program, the field and the other programs, the sound program or nothing since power-on left in a cell is what the console holds there and a machine laid from the port's state does not. A landing past a table can read any of those cells first, and what it does next turns on them.

`writersOf(cell)` names the last writer of a cell of work RAM (`$7E:0000-$7F:FFFF`) at the loop frame wait before a jump, on the two battles the landings were measured from on the real machine — the first fight, and a second battle at another formation (`MeasuredBattle`). The table is `cellWriters()`, runs of consecutive cells whose two writers are the same, in address order, covering work RAM whole; `writersOf()` throws `std::logic_error` for a cell outside it.

```cpp
using namespace ostinato::cartridge::cells;
const CellWriters& writers = writersOf(0x7E1069);
writers.onTheFirstFight;           // LandingReadWriter::TheScanlineInterruptInTheField
heldBy(writers.onTheFirstFight);   // LandingReadHolder::TheFieldAndTheOtherPrograms
```

| `LandingReadWriter` | What it is | `heldBy()` |
|---|---|---|
| `TheBattlesStart`, `ABattleStep`, `TheBattlesClock` | the battle program: its start, a loop step, its clock | the battle program |
| `TheGraphicsProgram`, `TheFrameInterruptInTheGraphicsProgram` | the graphics program and its frame interrupt | the graphics program |
| `TheFieldsRoutinesOtherProgramsCall` | the field's code entered through its extension entries: in a battle, the field's timer routine the graphics program calls on every frame of its frame work it does not pause and once at its opening — its register saves and the call's return on the field stack's page, and the timer flag byte `$1DD1` | the graphics program |
| `TheField`, `TheFieldsReset`, `TheFrameInterruptInTheField` | the field program, its reset code and its frame interrupt | the field and the other programs |
| `TheScanlineInterruptInTheField` | the field's scanline interrupt, which advances the map's eight BG1/BG2 animation counters (`$1069` + 13*i*) and the BG3 counter (`$10D1`) on the field's frames, the last of them just before a battle's entry | the field and the other programs |
| `TheMenu`, `TheWorld`, `TheCutscene` | the menu, the world map and the cutscene programs | the field and the other programs |
| `TheSoundProgram` | the sound program | the sound program |
| `NothingSincePowerOn` | no write since the console was switched on | power-on |

`cellALandingReads(cell)` is a cell of the battle program's own (`$7E:0000-3FFF`) that a landing read before anything wrote it, in the measured runs from the last loop frame wait before the jump until the course settled, with its writer on each battle; `landingReadsOf(cell)` every such read with the landing that made it — the battle, the table, the index — and the byte read.

A check of a battle handed to the cartridge passes a landing's read of a cell another program left by those writers and counts the cells it passed by the program whose port holds each, which it reports as "the landing's reads by holder: the battle program …, the graphics program …, the field and the other programs …, the sound program …, power-on …" ([`tools/damage-trace/README.md`](../../../tools/damage-trace/README.md#a-battle-handed-to-the-cartridge)).

## Where to change it

| To change | Edit |
|---|---|
| What a call asks of the presentation | `requestsOf()` in `src/cartridge/read/requests.cpp` |
| How a script command reads | the family's file in `src/cartridge/read/` (`script_attack.cpp`, `script_monsters.cpp`, `script_party.cpp`, `script_text.cpp`) |
| What the view reads from which cell | `shownBattleFrom()` in `src/cartridge/read/shown_battle.cpp` |
| What the game keeps | `writeBackOn()` and `resultOn()` in `src/cartridge/read/write_back.cpp` |
| A writer's holder | `heldBy()` in `src/cartridge/cells/cell_writers.h`; the runs are `src/cartridge/cells/cell_writers_data.inc` |
