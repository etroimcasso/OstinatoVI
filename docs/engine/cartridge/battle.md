# The graphics program's answers

The cartridge's battle program asks its graphics program for everything the player sees and waits on it: a frame, a script, a menu, the opening, the celebration. `cartridge::Battle` is the graphics program's side of a battle the cartridge's battle program runs on a machine: every graphics call answered as the graphics program answers it — what it writes for the battle program written, its own routines run where it runs them — and the frames it spends run as its interrupt and its frame waits run them. What it writes goes through a `CellWriter` ([laying.md](laying.md)); what it reads comes from the cells as they stand.

## Files

| File | Holds |
|---|---|
| `src/cartridge/battle.h` | `Battle`, `Battle::Answer`, `Battle::FrameWait`, `BattleHooks` |
| `src/cartridge/battle.cpp`, `battle_opening.cpp`, `battle_scripts.cpp`, `battle_first_step.cpp` | the answers, the opening's lays, a script's lays, the first step's lays |
| `src/cartridge/frame_source.h` | `Frame`, `FrameSource`, `ScriptTime` |
| `src/cartridge/course.h` | `HandedCourse` |

## The answers

| Call | `Answer` | What it lays and runs |
|---|---|---|
| the opening (`$00`) | `TheOpening` | the field's background word copied, the scene set up (the wallpaper, the monsters aimed at, `scene_init`, the monsters standing), the pincer sides, the HUD's lines worked out, the equipment-changed flags cleared, the items obtained emptied; then the party's sheets loaded and looks opened by the cartridge's own routines; then the opening's frames |
| the loop's frame wait (`$01` at the loop) | `TheLoopsWait` | the frame interrupt's frame below the wait with the loop's call's Y and overflow, and the byte handed for `$15DB`; then one frame whose look refresh and clock run on the loop's frame, below the loop's |
| a wrap-up's frame wait (`$01` elsewhere) | `AWrapUpWait` | the interrupt's frame below the wait; one frame on the battle's |
| a script (`$04`) | `AScript` | the script read as it starts to play (`BattleHooks::scriptRead()`); the party rows its animations walk and the background a dance changes; a formation change's lay and the final battle's next stage between its frames; its own frames, then its four-frame tail, each with a look refresh and the clock |
| the celebration (`$08`) | `TheCelebration` | the frames its menus take to close, then, with the fanfare on, the fanfare's frames and battle event 1 played as a script |
| a monster-name update (`$06`) that draws | `ANamesRedraw` | one frame with the clock when the name data (`$200D-$201C`) differs from the names last drawn (`$EBFF-$EC0E`) and no menu window is open; the data copied into the drawn buffer as the answer ends. An update with the names unchanged or a window open is `None` |
| the final battle's scroll (`$0C`) | `TheScroll` | the party's running and battle time stopped until the script that follows has played, every vanish fade's count zeroed; then `battle::kFramesFromTheScrollToTheNextStage` (130) frames of the graphics program's own — the scroll's 129 and the one the next stage's start crosses before it seeds its random numbers from the play clock |
| any other | `None` | nothing; the run's owner then calls `runTheCommandsRoutine(call)`, which runs the graphics program's routine for an item obtained added or the items obtained merged as its handler is entered, and answers false for the menu queue's position (`$0D`), which has no answer |

A menu the clock opens on the loop's frame leaves the menu queue update's returns where the real machine's do. The menu window's flag is the machine's own cell (`w7e7bca`): the answers set it at a menu opening (`$02`) and clear it as a record lands or a menu closes (`$03`), each clearing redrawing the names if they changed, and a lay of the battle's state (`StateLayer::writeBattleState()`) writes the port's flag and the port's names last drawn over the machine's, so a battle laid at every frame wait answers a name update by the port's view of the window.

## Two drivers

An answer has three parts. `take(call)` lays what the call lays and names the frames the answer spends; `spend(frame)` runs one of them; `finish()` ends it. `answer(call)` runs the three inside the call, its frames from a `FrameSource`:

```cpp
#include "cartridge/battle.h"

cartridge::Battle battle{machine, cells, stack, hooks, danceKeptRun};
battle.useMonsterSprites(sprites);
battle.begin(frames);                 // a cartridge::FrameSource, which outlives the run
// ... in the machine's graphics hook:
const cartridge::Battle::Answer answer = battle.answer(call);
// ...
battle.end();
```

A host that plays the battle a frame at a time begins the run with no `FrameSource` and spends a frame of its own on each of the answer's:

```cpp
battle.begin();
if (battle.take(call) != cartridge::Battle::Answer::None) {
    // ... on each of the host's frames while the answer lasts:
    battle.spend(cartridge::Frame{.clockCalled = timeRunning, .refreshesALook = lookRefreshed,
                                  .partyRuns = partyRuns, .countdownRunsOut = countdownRunsOut,
                                  .facings = facings, .playerActions = finished,
                                  .timeStoppedByMenu = subMenuOpen, .itemMenuChange = trade});
    // ... and once the host's presentation is idle again:
    battle.finish();
}
```

`spend()` lays what the answer lays between its frames before the frame it comes before: in a script, the final battle's next stage before the first frame with the clock or a look refresh where the scroll was asked for before the script, and a formation change before the first frame with a look refresh, the tail's first. The loop's frame wait's first frame runs on the loop's frame (`FrameWait::TheLoops`); a wrap-up's runs on the battle's; every frame after either is the graphics program's own. Whatever answer a frame belongs to, what the battle menus do on it is in the cells as it begins, before anything else of the frame: the actions the player finished on it in the player's records after those still waiting, its time stop in `$2F41`, and what the Item menu writes in the member's hands and the inventory, with the member's equipment-change flag where the write sets it. `finish()` throws `std::logic_error` for a frame wait's answer that has spent no frame, or a script's with a lay still to come; `take()` throws while another answer is taken and not finished, and `answer()` for an answer that spends frames in a run begun with no `FrameSource`. An answer taken and not finished stands across a call made while it runs — the clock, run inside a frame wait, can make one — which is answered whole.

## A frame

A `Frame` is one run of the interrupt's body: whether the battle program's clock is called in it, whether a party member's look is refreshed (a whole frame of the graphics program: the loop's frame wait, the wrap-up's, the four of a script's tail), whether the party runs, whether a story countdown runs out as it begins, the battlers facing right, and what the battle menus do on it, which they do inside the frame interrupt: the actions the player finished choosing on the frame (`playerActions`), whether a sub-menu stops battle time under wait mode (`timeStoppedByMenu`), and what the Item menu writes into the records (`itemMenuChange`, an `ItemMenuChange`: the member's party slot, its two hands' item records and the inventory's as `battle/item_menu_writes.h` leaves them, and `equipmentChangeFlagged` — true for a trade or a hand swap, which set the member's flag to `kEquipmentChangedByTheItemMenu`, false for an item used or two places swapped, which set none). The actions go into the player's records after those still waiting, the ring wrapping, so the frame's clock takes them in whether the frame is the loop's wait, a script's own or its tail's; a stop is laid as its first frame begins and cleared as the frame after its last begins. A `FrameSource` gives the frames of the opening, of each script by its place among the battle's scripts and whether battle time runs on its own frames (`ScriptTime`), of the celebration's menus and fanfare, and answers the interrupt's facts — the party running, the countdown, the facings, the player's actions, the time stop and the trade — by the frame's count from the battle's first as each frame runs (`playerActionsFinishedOn()`, `timeStoppedByMenuOn()`, `itemMenuChangeOn()`). The oracle's frame model is one; a host playing frames supplies the same facts in each `Frame` it spends.

## What the run's owner hears

`BattleHooks` is told, from inside a graphics call's answer, of the loop's frame wait before anything of its frame is laid (`atTheLoopsFrameWait()`) and after its frame has run (`afterTheLoopsFrame()`), of each script as it is read (`scriptRead()`), and of the battle program's clock starting and returning inside an answer (`clockRuns()`), whose reads and writes are the battle program's.

## How a battle settles

`course()` is `HandedCourse::Running` from `begin()` until the battle settles:

- **Ended** — `TerminateBattle`'s return reached where its close call armed it (`close()`): the battle's result is in the cells ([reading.md](reading.md#what-the-game-keeps)).
- **Stalled** — the step under way went no further: the engine's guard abandoned the bound call it ran in (`stall()`), or a loop frame wait is one the console crashes at on its next interrupt or whose stack lies outside work RAM ([frames.md](frames.md#the-frame-interrupts-frame)), which `answer()` and `take()` stall at and answer with nothing; `stalledAtTheWait()` is that wait's stack pointer. No result comes, and the picture stays as it stands.
- **Reset** — the reset vector's code reached (`endInAReset()`): the console resets, and no result comes.

`framesRun()` counts the frames run since the run began.

## Where to change it

| To change | Edit |
|---|---|
| What a call's answer lays | `take()` in `src/cartridge/battle.cpp`; the opening's lays in `battle_opening.cpp`; a script's in `battle_scripts.cpp` |
| What a frame runs | `runFrame()` in `src/cartridge/battle.cpp` |
| The frames each answer spends | the `FrameSource` the run is given, or the host's `Frame`s |
