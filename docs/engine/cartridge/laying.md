# Laying the port's battle into the cartridge's cells

`cartridge::StateLayer` writes a `battle::BattleState` into the cells the cartridge's battle program keeps it in, every cell a field of the state determines, as the cartridge holds it. Where the writes go is a `CellWriter`: a machine's work RAM (`MachineCells`), or a writer that keeps what would be laid without writing anything, which a comparison of the port's state with the cartridge's reads. `ScriptPlaces` says where each monster script step lies in the cartridge, which a script's place cells hold.

## Files

| File | Holds |
|---|---|
| `src/cartridge/lay/state_layer.h` | `StateLayer`, `formationBytesAsTheBattleKeepsThem()`, `scriptPlacesOf()` |
| `src/cartridge/cell_writer.h` | `CellWriter`, `CellWrite`, `BattleCells` |
| `src/cartridge/machine_cells.h` | `MachineCells`, the writer onto a machine |
| `src/cartridge/lay/script_places.h` | `ScriptPlaces` |
| `src/cartridge/lay/laid.h` | the shapes a routine's reading of a battle takes: `DamageScenario`, `AiScenario`, `AiScriptPlaces`, `EndingScenario`, `StartScenario`, `PartyCells` |
| `src/cartridge/lay/first_step.h` | `FirstStepLaid`, `MorphLaid`, `GaugeLaid`: what is laid once as a battle's first loop step is reached |
| `src/cartridge/lay/party.h`, `item_records.h`, `bytes.h` | the party as the cartridge keeps it, an item record's bytes, and the conversions between the port's values and the cartridge's bytes |
| `src/cartridge/lay/*.cpp` | one file per part of the laying: the attack, the damage, the statuses, the effects, the AI, the ending, the rewards, the party, the start, and the state's menus, battlers, battle and actions as the cartridge holds them |
| `src/cartridge/cells/` | the cells' addresses by area (`battle/`, `damage/`, `status/`, `ai/`, `ending/`), namespace `cartridge::cells` |

## Laying a battle

```cpp
#include "cartridge/lay/state_layer.h"
#include "cartridge/machine_cells.h"

const cartridge::ScriptPlaces places{start.aiScriptPointers};
cartridge::MachineCells cells{machine};
cartridge::StateLayer layer{cells, places};

cells.beginALay();                    // the machine's cells as they stand: the lists' slots and positions
layer.writeBattleState(state);        // every cell the state determines, written to the machine
```

`writeBattleState()` lays the cells through the same writers each routine's own reading of a battle takes — the attack frame's, the AI's, the scripts' and the ending's — then, where the cartridge's encoding of the state is not theirs, as the cartridge holds it: the party members' hands' item records, the party's command menus, spell lists and skills; each battler's clocks and counters; the battle's flags, lines, records and memory; and the one list of actions, 128 slots, the interrupting actions and each battler's turn actions and counterattacks. Where a field says a place holds nothing, the cell holds what the cartridge's start leaves there. The writers take the rest of the cells as their own: `writeStartScenario()` the field's cells a battle's start reads, `writePastTheRecords()` work RAM's second bank past the party's records, `layChosenActions()` the player's records the battle's menus hand the battle program (the state's waiting actions from the record read next, the rest marked waiting for none), `layFinishedActions()` the records finished on a frame after those still waiting, `writeHands()`, `writeWeaponHand()` and `writeInventory()` what the Item menu writes into the records (an item used, a trade, a swap; the weapon hand alone where a trade with the list full writes the old record over the first party member's), each record the item's own bytes (`battle::recordOf()`), an empty one's as the battle's start made it or the menu emptied it, and the routine scenarios' writers (`writeAttackCells()`, `writeAiCells()`, `writeEndingScenario()` and the rest) what each routine reads. `byteAboveRngPosition`, when given, is laid at every step, and `facingsHandedOver` lays the facings from the state. Two cells of the graphics program's the port keeps as battle state are laid with it: the battle menu window's flag (`w7e7bca`, `BattleState::menuWindowOpen`) and the names last drawn (`w7eebff`, `BattleState::monsterNamesDrawn`, written out by `monsterNameBytesOf()`), which a name update's answer reads (`cartridge::Battle`).

Each write says what it lays (`CellWrite`): the battle's state; something a routine has in flight — an attack, a command, a script or a message — which is no part of the state; or the state as the cartridge holds it where another writer's encoding of the same cell differs, which overrules the others. A writer can also be told which cells and bits no field determines (`leaveOut()`, `leaveOutBits()`), which hold a ring's position (`holdPosition()`) and which are the graphics program's (`keptByTheGraphicsProgram()`).

## Onto a machine

`MachineCells` writes every write of the state onto the machine in the order it is made, and a write of what a routine has in flight nowhere, so a battle program running on the machine keeps its own leavings there. What the state does not mean stays the machine's: a cell the layer writes and then leaves out, or the bits of one it leaves out, are put back as the machine held them before the lay's first write of the cell.

The lists follow the machine's own cells. `beginALay()` keeps the machine's battle cells as they stand, and the lay takes the lists' positions from them (`CellWriter::positionsFrom()`): each action keeps the slot of the list of actions the battle program handed it out in, a line's empty places stay where they are, and a ring starts where the machine's starts. So a battle program kept running on the machine finds its lists where it left them, as a comparison with a cartridge finds them where the cartridge's cells hold them. A writer no lay has begun on lays a fresh machine and takes no positions: the lists from slot 127 down, as a start hands them out. Either way a free slot 127 is written with the port's top slot's targets (`BattleState::topActionSlot.targets`): the battle program frees the slot only by taking its holder off and leaves the bytes, which a Jump's ready stance reads, so both sides hold the last holder's targets there and the comparison proves them.

## Where each script step lies

```cpp
const cartridge::ScriptPlaces places{start.aiScriptPointers};
const std::uint16_t turn = places.of(aiScript(MonsterId::LOBO).turn.front());   // Lobo's pointer word
const AiStep* step = places.stepAt(turn);                                         // Lobo's first step
```

The places are worked out of the cartridge's monster script pointer table (`RomAsset::AI_SCRIPT_PTRS`, read in place) and the port's own steps: a script's turn part starts at its pointer word, each step after at the one before plus that step's bytes, and the counterattack part where the turn part's bytes end. The constructor throws `std::logic_error` for a table of the wrong size, and for one that puts one step at two places or two steps at one — the cartridge's table and the port's scripts disagreeing. `ScriptPlaces{}` knows nothing, and every question but `known()` then throws; `scriptPlacesOf()` throws for a slot holding a script when nothing is known.

## Where to change it

| To change | Edit |
|---|---|
| How a field is laid | the writer that lays it in `src/cartridge/lay/`, or `writeStateAsTheCartridgeHoldsIt()` and its four parts (`state_menus.cpp`, `state_battlers.cpp`, `state_battle.cpp`, `state_actions.cpp`) |
| A cell's address | the area's header in `src/cartridge/cells/` |
| What a machine keeps of its own | `MachineCells` in `src/cartridge/machine_cells.cpp` |
| Where the lists' slots come from | `CellWriter::positionsFrom()` and `layActionsAsTheCartridgeHoldsIt()` |
