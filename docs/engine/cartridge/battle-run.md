# The run kept beside a battle

`cartridge::BattleRun` is the shipped game's battle program kept running beside the port's own battle, a host frame at a time, on a machine hosting the player's cartridge, and shown from the step where the battle jumps through one of its tables past the table's end. `battle::BattleSim` makes one for every battle that can reach such a jump and drives it ([../battle/handed-to-the-cartridge.md](../battle/handed-to-the-cartridge.md)); this page is what the run does with each frame.

## Files

| File | Holds |
|---|---|
| `src/cartridge/battle_run.h` | `BattleRun`, `FrameShown`, `RunJump`, `WaitReached` |
| `src/cartridge/battle_run.cpp` | the run: its machine's and its battle's hooks, the park at each call, the frames spent, the jumps and the ending observed, the result |

A run composes the pieces of the library: a `Machine` ([machine.md](machine.md)), `MachineCells` and a `StateLayer` ([laying.md](laying.md)), a `FieldStack` ([frames.md](frames.md)) and a `Battle` ([battle.md](battle.md)), answering the machine's and the battle's hooks itself.

## Running it

```cpp
#include "cartridge/battle_run.h"

cartridge::BattleRun run{start, party, switches, sprites};   // start.cartridgeImage hosted on a machine
run.begin();                          // on the host's first frame: the battle's start, to the opening's call
// ... on every host frame, after the port's own battle has run its frame:
run.spend(frameShown, stateAsTheFrameBegan);
if (run.jumpedThisFrame()) {
    run.show();                       // the port's step jumped too: its battle is the run's from here
}
// ... once shown, the presentation plays the run's requests:
for (const battle::BattleRequest& request : run.takeRequests()) presentation.handle(request);
```

The constructor throws `std::logic_error` with no image in `start`, and whatever `Machine` throws for an image whose routines are not where the US cartridges hold them; `start`'s image and `sprites` must outlive the run. `begin()` starts the machine to its reset code, lays the field's cells the start reads and makes the field's call: the battle's start runs to the opening's call, where the machine parks.

A graphics call whose answer spends frames parks the machine at the call, and the host's frames spend the answer (`FrameShown`: whether battle time ran, whether a look was refreshed, whether the presentation is idle, the party running, a story countdown run out, the facings, the byte the presentation's work left below the first record, the player's finished actions):

- **the opening** — each frame the presentation is still busy spends one of the opening's frames, no look refreshed; the first idle frame ends the opening, the battle goes on to the loop's frame wait, and that frame is the wait's;
- **the loop's frame wait** — until the run is shown, the port's state as the frame began is laid first (`layTheWait()`: the battle's cells, what lies past the party's records, and the frame interrupt's frame with the handed byte over `$15DB`); once shown, the actions the player finished choosing since the run's last loop frame wait are laid into the player's records, and nothing else of the port's; the frame is the wait's own, its look refresh and clock run on the loop's frame; while the presentation is busy after it (a fade), each frame is the graphics program's own; the first idle frame ends the wait, and the battle runs its step on to the next call that spends frames;
- **a wrap-up's frame wait** — one frame, and the battle goes on;
- **a script and the celebration** — each frame is theirs, the first with a look refreshed the script's tail's first; the first idle frame ends them.

Every other call is answered inside it and the battle goes on at once. A call that comes back neither parked nor settled is the engine's guard's stall.

The port's state laid at each loop frame wait keeps the run's battle the port's battle: the run's battle program goes on from it, and what the state does not determine — the start's fills, the scratch a step leaves, the buffers for the graphics program — stays as the run's own battle program left it, as the console's would. The lay follows the machine's own lists: each action keeps the slot the run's battle program handed out for it.

## Shown

`show()` makes the run the battle shown: from the start of the current frame on, its calls are handed on as the port's requests (`takeRequests()`, through `requestsOf()`, [reading.md](reading.md#what-a-graphics-call-asks-for)), but for an item added once the end has merged the items obtained — a drop, the colosseum's prize — which the port's end obtains and merges with its message alone and so asks nothing for. `takeRequests()` throws `std::logic_error` for a call with no request. Before the run is shown its calls ask nothing of the presentation, and `takeRequests()` hands back none.

Once shown, the player plays the run's battle: the actions of `FrameShown::playerActions` are kept until the next loop frame wait lays them into the player's records, where the run's clock takes them in. `shownBattle()` is the run's battle as the picture reads it, read off the cells when the run is shown and after every frame spent from then on; a run that has settled keeps the last one read.

## The jumps, the waits and the ending

`jumps()` are the jumps past a table the run's battle program took, each with the host frame it took it on, and `jumpedThisFrame()` whether it took one on the current frame. `waitsReached()` counts the loop frame waits reached, and `takeWaitsReached()` hands back the cells as the battle program reached each (`WaitReached`: the battle's cells before anything is laid at the wait, the machine's frames run, the wait's call among the run's calls, and how many of a taking's requests the calls before it made) — what a comparison of the run with another battle program reads.

The run watches the nine places its end check decides how the battle ends — the special endings' entries, the timer's and Zone Eater's marks, the loss's and the win's calls — and the first it reaches is the battle's ending (`ending()`).

## How it settles, and the result

`course()` is the battle's ([battle.md](battle.md#how-a-battle-settles)). When the run closes (`HandedCourse::Ended`), `result()` is what the game keeps, read off the cells as the field takes the battle back with that ending as its outcome (`resultOn()`, [reading.md](reading.md#what-the-game-keeps)), against the cells as they stood when the battle program began (`beginning()`):

```cpp
if (run.course() == cartridge::HandedCourse::Ended) {
    party = run.result()->party;
}
```

A run that stalls or ends in a reset has no result. `stalledAtTheGuard()` says a stalled run stalled where the engine's guard abandoned its battle program — a landing that runs on without reaching a graphics call — rather than at a loop frame wait by rule. `framesSpent()` counts the host frames spent since `begin()`, `framesRun()` the machine's, `parkedAnswer()` names the answer the run is parked in, and `runningStopped()` whether the battle program has stopped the party's running for the rest of the battle.

## Where to change it

| To change | Edit |
|---|---|
| What a host frame spends | `spendTheFrame()` and `frameOf()` in `src/cartridge/battle_run.cpp` |
| What is laid at the loop's frame wait | `layTheWait()` |
| Which calls are handed on once shown | `takeRequests()` and the calls kept in `graphicsCalled()` |
| How the ending is observed | the decision points' escapes in `src/cartridge/routines.h` and `endingDecided()` |
