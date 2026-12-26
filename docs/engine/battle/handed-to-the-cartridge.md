# A battle handed to the cartridge

Two places in the battle jump through a table of routines by an index the battle's state holds: a level up's esper bonus and a command run. An index past the table's end lands in the middle of other code, and what the shipped game does from there depends on the bytes it finds — it may return and go on, start the battle over, stall or crash. The port does not write that code again. A battle that can reach either jump runs the cartridge's own battle program beside its own, on a machine hosting the player's cartridge, and from the step that jumps the battle shown is the cartridge's. The behavior itself, measured on the console, is in [`docs/Bugs.md`](../../Bugs.md) § "A level-up bonus or a command past its table jumps into the middle of other code".

This page is the battle's side: which battles can jump, how a host gives a battle the cartridge, and what `BattleSim` hands back once the cartridge has the battle. The machine, the run and the cells it is laid through are the cartridge library's ([`docs/engine/cartridge/`](../cartridge/README.md)).

## Files

| File | Holds |
|---|---|
| `src/battle/past_a_table.h` | `PastATable`, `JumpPastATable`, `jumpsPastTheCommandTable()`, `jumpsArePossible()`, `kLevelUpBonuses`, `kCommandTableRows` |
| `src/battle/leveling.h` | `jumpsPastTheBonusTable()` |
| `src/battle/battle_sim.h` | `BattleSim` with `run()`, `shownFromTheCartridge()`, `handedCourse()`, `showTheRunFromTheFirstTick()`; `BattleInput::lookRefreshed` |
| `src/battle/shown_battle.h` | `ShownBattle`, `ShownBattler`, `ShownRecord`, `shownBattleOf()`, `shownBattleDifferences()` |
| `src/battle/battle_start.h` | `BattleStart::cartridgeImage`, `BattleStart::aiScriptPointers` |
| `src/cartridge/battle_run.h` | `cartridge::BattleRun`, the run kept beside the battle ([battle-run.md](../cartridge/battle-run.md)) |

## The two jumps

A level up reads the bonus byte of the esper the leveled record holds; a byte from 17 to 127 jumps past the seventeen bonuses (`jumpsPastTheBonusTable()`), and a byte of 128 or more is no bonus. A command run picks one of the fifty-two command bodies; a command from 52 to 127 jumps past them (`jumpsPastTheCommandTable()`). Where the port's battle reaches either one it records the jump in `BattleState::handedToTheCartridge` and runs nothing more of that step — `reachEarnedLevels()` in `src/battle/battle_end.cpp` levels nothing, `CommandExecutor::execute()` runs nothing.

```cpp
if (battle::jumpsPastTheCommandTable(command.command)) {
    state.handedToTheCartridge = battle::JumpPastATable{.where = battle::PastATable::Command,
                                                        .index = static_cast<std::uint8_t>(command.command)};
}
```

Only a battle that starts a certain way can reach one. `jumpsArePossible(state)` reads the started battle: a party slot seating a character no record holds, whose loads, levels and commands go through the bytes past the party's records; a record with an esper byte past the espers (27 to 127); or a record with a command row past the command bodies. Every other battle never jumps, and nothing of this page applies to it.

## Giving a battle the cartridge

A battle that can jump needs the cartridge's whole image and its monster scripts' pointer table, which `assets::ingestCartridge()` reads in place and a host copies into the start:

```cpp
battle::BattleStart start = /* the formation, the background, the field's flags ... */;
start.cartridgeImage = cartridge.image;
start.aiScriptPointers = cartridge.aiScriptPointers;

battle::BattleSim sim{start, party, switches, cartridge.text, cartridge.monsterSprites, executor};
```

The battle itself never reads either. `BattleSim` hosts the image on a machine of its own when `jumpsArePossible()` holds for the started battle and the image is there; a battle that can jump with no image runs on its own, and its jump throws `std::logic_error` naming the cartridge. A jump in a battle `jumpsArePossible()` said could not reach one throws too. The image's lifetime is the host's: it must outlive the `BattleSim`.

## Running it

The host drives the battle exactly as any other ([presentation.md](presentation.md)): each frame it ticks the presentation with the battle as `shown()` reads it and the requests the battle made, then ticks the battle with what the presentation reports. One field of `BattleInput` matters for the cartridge's run alone: `lookRefreshed`, true on a frame the presentation refreshed a party member's look — a frame the battle waits on, or one of a script's tail frames — which the run spends as the graphics program spends that frame. `battleInput()` fills it with the rest.

```cpp
battle::BattlePresentationState presentation;
while (!presentation.sceneClosed) {
    const std::vector<battle::BattleRequest> requests = sim.takeRequests();
    battle::tickBattlePresentation(presentation, sim.shown(), requests, context, confirmPressed);
    battle::BattleInput input = battle::battleInput(presentation);
    input.playerActions = menu.finishedActions();
    sim.tick(input);
}
```

Until the jump the battle shown is the port's. The cartridge's run begins on the first tick, runs the battle's start to the opening, and on every tick after the port's own spends the same frame: at each loop frame wait the port's state as the tick began is laid into the run's cells, so the run's battle program goes on from the port's battle and keeps its own leavings — the start's fills, the scratch a step leaves, the buffers for the graphics program — as the console's would. Nothing of the run reaches the presentation.

## At the jump

Where the port's step jumps, or a win's level-up will (found by playing the end on a copy as the win is found), the run's battle program takes the same jump on the same frame. `BattleSim` undoes the port's step to where it began, and from then on:

- `shown()` is the run's battle, read off the machine's cells after every frame (`cartridge::shownBattleFrom()`), in the same `ShownBattle` the port's own fills, so the battle screen draws the same way whichever battle program plays;
- `takeRequests()` hands on the requests of the run's graphics calls from the start of the frame it was shown on (`cartridge::requestsOf()`, [reading.md](../cartridge/reading.md));
- `tick()` spends each frame on the run, and the player's finished actions are laid into the run's player records at its next loop frame wait;
- `state()` stays the port's as the jumping step began;
- `shownFromTheCartridge()` is true, and `handedCourse()` names how the run goes.

```cpp
if (sim.shownFromTheCartridge()) {
    switch (*sim.handedCourse()) {
        case cartridge::HandedCourse::Running: break;                    // still playing
        case cartridge::HandedCourse::Ended: party = sim.result()->party; break;
        case cartridge::HandedCourse::Stalled: break;                    // the picture stays as it stands
        case cartridge::HandedCourse::Reset: break;                      // the console resets here
    }
}
```

A run that closes hands back what the game keeps, read off the machine's cells as the field takes a battle back, its outcome the ending its own end check decided (`cartridge::BattleRun::result()`). A run that stalls — the engine's guard abandoning a landing that runs on with no graphics call, a BRK crash, a loop frame wait the console's next interrupt crashes at or whose stack lies outside work RAM — leaves `result()` empty and the picture as it stands, which is what the console shows. A run that reaches the reset vector's code leaves `result()` empty, and the console resets.

`showTheRunFromTheFirstTick()` shows the run from the battle's start instead, the port's battle taking no step — the battle preview's `--esper-past-the-table` plays a battle that way.

## Where the run and the port's battle part

The two sides must take the same jump on the same frame. One jumping where the other does not throws `std::logic_error` naming the side, the jump and the frame. The oracle compares the two battle programs from the jump to where they settle, at every loop frame wait both reach — `tests/oracle/test_handed_to_the_cartridge_oracle.cpp` and the battle sweep ([`tools/damage-trace/README.md`](../../../tools/damage-trace/README.md#a-battle-handed-to-the-cartridge)).

## Where to change it

| To change | Edit |
|---|---|
| Which bonus bytes or commands jump | `jumpsPastTheBonusTable()` in `src/battle/leveling.h`, `jumpsPastTheCommandTable()` in `src/battle/past_a_table.h` |
| What the port's step does at a jump | `reachEarnedLevels()` in `src/battle/battle_end.cpp`, `CommandExecutor::execute()` in `src/battle/command_executor.cpp` |
| Which battles run the cartridge beside them | `jumpsArePossible()` in `src/battle/past_a_table.cpp` |
| When the run is shown and what is handed back | `BattleSim::tick()` and `showTheRun()` in `src/battle/battle_sim.cpp` |
| What the picture reads | `ShownBattle` in `src/battle/shown_battle.h`, `shownBattleOf()` and `cartridge::shownBattleFrom()` |

The rules, and the line of the original each is read from, are in [`docs/contracts/battle_core.md`](../../contracts/battle_core.md) § "A jump past a table".
