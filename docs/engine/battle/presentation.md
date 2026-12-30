# The battle's presentation

The presentation decides **what the player sees, and for how long**: which name or message is up at the top of the screen and how much of its text has appeared, which damage numerals are bouncing and how far, which monsters are fading out, which monsters stand on the field, what the list of monster names reads, which pose each party member stands in and which sheet it is drawn from. It plays the battle's requests frame by frame and tells the battle when it may take its next step. It draws nothing — the rendering components read it ([../rendering/battle.md](../rendering/battle.md)).

The behavior it reproduces is specified in [`docs/contracts/battle_presentation.md`](../../contracts/battle_presentation.md); this page is about using and changing the code.

## Files

| File | Holds |
|---|---|
| `src/battle/presentation.h` | `BattlePresentationState`, `BattlePresentationContext`, `tickBattlePresentation()`, `battleInput()`, `awaitingKey()`, `monsterNameList()`, `partyMemberPose()`, `poseStep()`, `battleMessageSteps()`, `monsterDialogSteps()`, and what they hold: `MessagePlayback`, `ShownMessage`, `ShownGlyph`, `MessageStep`, `ShownNumeral`, `DeathFade` |
| `src/battle/battle_script.h` | `DamageNumbersShown`, `DamageNumber`, `DamageNumberWait` — the numerals an attack shows; `Wait` and `BattleWait` |
| `src/battle/party_looks.h` | `PartyLooks`, `PartyMemberLook`, `loadPartySheets()`, `refreshPartyMemberLook()`, `countVanishFade()`, `kVanishFadeStart`, `kVanishFadeATurn` |
| `src/battle/first_slot_sheet_tiles.h` | `FirstSlotSheetTiles`, the three tiles of the first member's sheet the battle writes into, and where the bytes past the party's records lie in them |

## Running it

Each frame, tick the presentation with the requests the battle made, then tick the battle with what the presentation reports:

```cpp
#include "battle/battle_sim.h"
#include "battle/presentation.h"

battle::BattlePresentationState shown;
const battle::BattlePresentationContext context{
    .text = content.text,
    .metrics = content.dialogFont.metrics,
    .sheets = content.characterSheets,
};

while (!shown.sceneClosed) {
    const std::vector<battle::BattleRequest> requests = sim.takeRequests();
    battle::tickBattlePresentation(shown, sim.shown(), requests, context, confirmPressed);
    battle::BattleInput input = battle::battleInput(shown);  // time runs; idle or not; a look refreshed; the bytes past the records
    input.playerActions = menu.finishedActions();
    sim.tick(input);
    // draw from sim.shown() and shown
}
```

The presentation's tick comes first in a frame. The battle is built with its first request made, the scene's opening, so the first frame opens the scene — the party's sheets loaded — before the battle's first step, and that step reads what the first member's sheet left past the party's records; a script the battle asks for in its tick starts playing on the next frame.

`tickBattlePresentation` takes in the requests first, then advances one frame:

- `OpenBattleScene` shows the monsters standing and builds the list of names; `RefreshMonsterNames` builds it again from the battle as it stands; `CloseBattleScene` sets `sceneClosed` once every script asked for before it has played (a won battle's messages come first); `RunBattleScript` queues the script. The menu requests, `VictoryFanfare` and the rest show nothing here.
- Each party member's pose counter counts one, the vanish fade counts one, and every numeral on the screen moves one frame on.
- If a script is playing or queued, it plays: commands that take no frames run straight through in this frame, and the frame ends on the first command that takes frames. Once a script's last command has finished, its tail follows: `kScriptTailFrames` (4) frames the battle waits on, counted down in `shown.tailLeft`, before the next script starts and the battle goes on. A script that is one `Wait` or one `BattleWait` and nothing else has no tail.
- Otherwise the frame is one the battle waits on — between the loop's steps, or one of a script's tail: one party member's look is refreshed (below), then the monsters that have fallen fade out, and a monster back on the field is shown again. A fade's own frames lie inside the frame that began it: they refresh no look and count no frame of a tail.

`battleInput(shown).presentationIdle` is false while anything is playing — a command, a queued script, a script's tail, a fade, the final battle's scroll — so the battle loop waits for it. The scroll holds `kFinalBattleScrollFrames` (129) frames with battle time stopped and no look refreshed (`scrollLeft`); the opening and a battle event, which stop time too, take no frames here, so time runs on every other frame. `battleInput(shown).lookRefreshed` is true on a frame that refreshed a party member's look — a frame the battle waits on, or one of a script's tail — and false on a script's own frames and a fade's; a battle running the cartridge's battle program beside its own spends each frame by it ([handed-to-the-cartridge.md](handed-to-the-cartridge.md)).

The presentation reads the battle through `ShownBattle` (`src/battle/shown_battle.h`), the view `BattleSim::shown()` answers with: the port's own battle, or the cartridge's battle program once the battle has been handed to it. Every field the presentation, the battle screen's components and the previews read is there, and nothing else.

`confirmPressed` is the player confirming a message that waits for a key; `awaitingKey(shown)` says whether one is waiting.

## A script's commands

| Command | Shown as | Frames |
|---|---|---|
| `AttackNameShown`, `ItemNameShown`, `EsperNameShown`, `BushidoNameShown`, `CommandNameShown` | the name in the narrow window, whole at once | the frame it appears and the message time after |
| `MonsterSpecialAttackNameShown` | the name in the narrow window | the frame it appears and 32 after |
| `BattleMessage` | the battle message in the wide window, whole at once | the frame it appears and the message time after |
| `MonsterDialogShown` | the monster's words in the wide window, one letter a frame | the letters, then the message time |
| `DamageNumbersShown` with `UntilGone` | every numeral at once | until every numeral on the screen has gone |
| `DamageNumbersShown` with `CarryOn` | one numeral at a time | two frames each, ten when one is already over that battler |
| `ReadyStance` | the actor's waiting pose (`commandWaitingPose`) | none |
| `StepBack` | every waiting pose cleared | none |
| `PoseReset` | that battler's waiting pose cleared | none |
| `FormationChanges` | the new formation's monsters shown | none |
| `MonstersEnterOrLeave` | the revived shown, or the hidden no longer shown | none |
| `Wait` | nothing new | its `frames`, the frame it starts counting as the first; a script that is one `Wait` alone has no tail |
| `BattleWait` | the battle itself waiting, as between its loop's steps: one party member's look refreshed on each frame | its `frames`; a script that is one `BattleWait` alone has no tail |
| `BattleEventPlays` of `kVictoryEvent` in a won battle's end — the celebration | nothing | `kCelebrationFanfareFrames` (2) before the event, as the fanfare starts; the menus' closing frame is the `Wait` before it |
| `AttackAnimation`, any other `BattleEventPlays`, `MonsterAnimationPlays`, `ReflectedAttackShown`, `ScatteredHitsShown` | nothing | none |

The message time is `messageHoldFrames(battle.party.config.messageSpeed)`, read from the party's configuration as each message starts: 32 frames at speed 0, 16 more a step, 64 at a new game's speed 2 and 112 at the menu's slowest, 5; a speed of 6 or 7, which the menu never offers, holds 128 or 144. A speed a battle writes holds from the next message; nothing writes it while a message is up. A message that waited for a key closes the frame after the player confirms, without the message time.

### Messages

The text of a message is played as `MessageStep`s: a letter (`MessageGlyph`, a dialog-font glyph), a line break, a pause, or a key wait. `battleMessageSteps` and `monsterDialogSteps` build them from the cartridge's text with every name and number filled in — a character's name by their record, an item's, attack's or command's by its index, the message's numbers without leading zeros.

While a message plays, `shown.message->shown` holds what is on screen: the window, each letter with the pen's x for it, and in the narrow window the `centering` that moves the text to sit in the middle. A line break raises every letter on the line one pixel a frame (`ShownGlyph::rise`) for 16 frames, then the line is gone and the next starts at the left. A pause holds the text for its frames.

### Damage numerals

`DamageNumbersShown` carries one `DamageNumber` per battler: the amount (up to 9999), or `miss`, and `heals` for a green numeral. With `UntilGone` every numeral starts at once over its battler and the script waits until all are gone; with `CarryOn` they start one at a time and the script goes on while they bounce, up to four of them on the screen with a fifth replacing the oldest. Each lives 64 frames (`ShownNumeral::frame` 0 to 63). A numeral over a battler not on the field is not shown.

`ShownNumeral::offset` is where the numeral starts left of its battler: four pixels a digit, so a number sits centered; "Miss" takes 8 shown on its own and 0 shown with the others, and starts one cell further right still.

### A monster's death

Between scripts, every monster shown that the battle no longer has standing starts a `DeathFade` together: one frame as it was (`frame` 0), then 32 in the death palette (`inDeathPalette()`), its colors `darkening()` 31sts darker each frame; then it is no longer shown.

## How the party looks

`shown.looks` (`PartyLooks`) holds the sheet each party member is drawn from and whether it is drawn in the Clear look (`PartyMemberLook`: `sheetLoaded`, `clearLook`, `vanishFadeLeft`), the fade lock (`vanishFading`), whose look and whose fade count next (`nextLookSlot`, `fadeTurn`), the three tiles of the first member's sheet the battle writes into (`firstSlotTiles`) what a load or a redraw left this frame in the bytes past the party's records (`pastTheRecordsFromTheSheet`) and the byte a look refresh's load left below the first record (`actorLeftBelowTheRecords`), both of which `battleInput()` hands to the battle.

- **The loads.** As the scene opens, every slot's sheet is loaded from its member's graphics (`loadPartySheets()`: none where the member has none or no one sits), and the looks are refreshed five times; the final battle's scroll to its next stage loads them again as it ends. A load starts the pose counters again.
- **The refresh.** On each frame the battle waits on — between the loop's steps, each frame of a `BattleWait` and each of a script's tail — one member's look is refreshed, the four slots in turn (`refreshPartyMemberLook()`): the sheet becomes Esper Terra's under Morph, else the imp's for an imp, else the member's own, always its own where the formation turns running off; then a member with Clear is redrawn in the Clear look, and one without it whose sheet is in the look is loaded again. A script's own frames and a monster's death fade refresh no one. A refresh that loads a sheet hands the battle the data bank the load leaves below the first record, `kActorASheetLoadLeaves` (`$7E`), for that frame's tick ([start.md](start.md#a-seat-no-record-holds)); the opening's refreshes hand nothing, the loop's first frame wait coming after them. A look the battle copies for the picture at an action's end is loaded by a refresh on that action's script's tail; at the final battle's next stage the scroll loads every member's own sheet again as it ends, and the stage script's tail loads a carried Morph's or Imp's before the stage's first step.
- **The statuses it follows** are the battle's copy for its picture (`BattleState::statusesForThePresentation`), taken after every action's checks and as a jumper leaves the ground, so a status set at another moment shows from the next copy on, and up to four refreshes later.
- **The vanish fade.** A Clear look coming or going starts its member's fade at `kVanishFadeStart` (30); every frame one slot's fade turn comes round and takes `kVanishFadeATurn` (2) off a running fade, so a fade lasts sixty frames. While any fade runs no member's Clear look changes, and the fading member's look is not refreshed at all. The final battle's scroll zeroes every count and leaves the lock, so no Clear look changes again that battle ([`docs/Bugs.md`](../../Bugs.md)).
- **The first slot's tiles.** A load of the first member's sheet lays its three tiles from the sheet and a Clear redraw rewrites them; either hands their bytes on to the battle the same frame ([start.md](start.md#a-seat-no-record-holds)).

The sheet to draw a member from follows from the look ([../rendering/battle.md](../rendering/battle.md#the-battlers)).

## What the presentation works out

```cpp
const battle::ShownBattle battle = sim.shown();   // the battle as the presentation reads it
const battle::MonsterNameList names = battle::monsterNameList(battle);
const std::uint8_t pose = battle::partyMemberPose(battle.at(slot), shown.waitingPoses[slot.position()]);
const int step = battle::poseStep(shown.poseCounters[slot.position()]);
const std::vector<int> lines = battle::hudLineOrder(sim.state());   // lines[n]: the party slot on HUD line n
```

- **The list of names** has a line per name group, in the order the monsters stand in their slots, for every monster present, not fallen, counted in the battle, not petrified, dead or a zombie and not hidden from the list; at most four lines.
- **A party member's pose**: fallen when dead, the wounded pose when asleep, poisoned or near death, the confused pose, the chanting pose; otherwise the pose it waits in before acting, or the idle pose (6).
- **The pose step**: each party member's counter starts at 0, 2, 4 or 6 by slot and counts every frame; a pose takes its next step every eight counts.
- **The HUD's party lines** (`hudLineOrder()`): in slot order, each slot whose member has graphics, is shown in the party (`BattleState::slotsShownInTheParty`) and is not the slot shown as an enemy (`slotShownAsAnEnemy`), the first on line 0; none when the scene hides the party's lines (`partyLinesHidden`, which six setups set, among them Terra's flashback). A seat no record holds has no graphics, so it has no line. The scene is the battle's state, worked out as the battle and each later stage of the final battle start ([start.md](start.md#the-scene)), so the lines stay as they are through a formation change.
- **The background shown** is the battle's state too (`BattleState::backgroundShown`): the presentation draws it, not the battle's own `background` ([../rendering/battle.md](../rendering/battle.md#the-background)).

## Gotchas

- **Tick the presentation before the battle, every frame.** The battle's next step waits on `presentationIdle`, a fade or a message only advances when the presentation is ticked, and the battle takes the bytes the first member's sheet left from the same frame's input; ticking the battle first runs its first step before the scene has opened.
- **The context outlives nothing.** `BattlePresentationContext` holds references to the text, the font's widths and the party's sheets; keep the cartridge content alive while the battle runs.
- **The monsters drawn are `shown.monstersShown`.** A monster that has fallen stays in it until its fade ends, so draw from it rather than from the battle's `monstersStanding`.
- **Names and numbers come from the message.** A `BattleMessage`'s numbers are its text's first two variables: they fill in its numbers and name the item, attack, command or party slot its text reads from them.

## Where to change things

| To do this | Edit |
|---|---|
| Change how long a message stays up | `messageHoldFrames` ([../data-layer/battle-gfx-tables.md](../data-layer/battle-gfx-tables.md)); the special attack name's `kSpecialAttackNameFrames` in `presentation.h` |
| Change what a script command shows | `startCommand()` in `src/battle/presentation.cpp` |
| Change the celebration's frames | the menus' closing wait, `kCelebrationMenuCloseFrames` in `battle_end.h`; the fanfare's, `kCelebrationFanfareFrames` in `presentation.h`; which script is the celebration's, `celebrates()` in `src/battle/presentation.cpp` |
| Change how a message's text is read | `textSteps()` in `src/battle/presentation.cpp` |
| Change a numeral's life or wait | `kDamageNumberLife`, `kSameTargetWaitFrames` in `presentation.h` |
| Change the fade | `kDeathFadeFrames` in `presentation.h`; how it looks is `MonsterDeathFade` ([../rendering/battle.md](../rendering/battle.md)) |
| Change which sheet a status shows, or the Clear look's fade | `refreshPartyMemberLook()` and `countVanishFade()` in `src/battle/party_looks.cpp`; the fade's numbers in `party_looks.h` |
| Change when the looks are refreshed | `tickBattlePresentation()` and the opening in `src/battle/presentation.cpp` |
| Change which party slot each HUD line shows | `hudLineOrder()` in `src/battle/presentation.cpp`; the scene it reads, `showTheParty()` in `src/battle/party_setup.cpp` |

## See also

- [core.md](core.md) — the battle, its requests and `BattleSim`
- [commands.md](commands.md) — the battle script and what writes it
- [../rendering/battle.md](../rendering/battle.md) — drawing what the presentation shows
- [../../contracts/battle_presentation.md](../../contracts/battle_presentation.md) — the rules and where each comes from
