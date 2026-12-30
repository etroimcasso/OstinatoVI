# The battle core

The battle core decides **when** things happen in a battle: whose gauge fills, who waits, whose turn it is, what answers an attack, when a status runs out, when the battle is over. It does not decide **what** a command does — that is handed to an `ActionExecutor` — and it draws nothing: whatever needs showing becomes a `BattleRequest` for the presentation.

The behavior it reproduces is specified in [`docs/contracts/battle_core.md`](../../contracts/battle_core.md); this page is about using and changing the code.

## Files

| File | Holds |
|---|---|
| `src/battle/battle_sim.h` | `BattleSim`, `BattleInput`: a whole battle from a frame tick |
| `src/battle/battle_core.h` | `tickBattleTime()`, `enterTheLoop()`, `stepBattle()`, `recalcAtbRate()`, `refreshAliveSets()`, `refreshRunDifficulty()`, `monsterNameLines()`, `checkTheFallen()`, `settleAfterAction()` |
| `src/battle/battle_state.h` | `BattleState`, `Battler`, `AtbGauge`, `PendingUpdates`, `BattlerTriggers`, `BattleConfig`, `MonsterHp`, `BattleOutcome` and its parts |
| `src/battle/battler_set.h` | `BattlerSlot`, `BattlerSet` |
| `src/battle/action_queue.h` | `Action` and its alternatives, `BattlerQueue` |
| `src/battle/actions.h` | adding and removing actions, MP cost, advance wait |
| `src/battle/action_executor.h` | `ActionExecutor`, `NullExecutor` |
| `src/battle/battle_requests.h` | `BattleRequest` |
| `src/battle/battle_script.h` | `BattleScriptCommand`, `BattleScriptBuilder` ([commands.md](commands.md)) |
| `src/battle/battle_rng.h` | `BattleRng`, `RngEntries`, `kRngTableEntries`, `pickWeighted()` |
| `src/battle/player_intake.h` | `PlayerAction`, `takePlayerActions()` |
| `src/battle/battle_clock.cpp` | battle time |
| `src/battle/battle_loop.cpp` | the battle loop |

How a battle is built before its first frame — the party, the monsters, the battle type, the starting gauges — and what the game keeps when it ends are in [start.md](start.md).

## Driving a battle

`BattleSim` runs a battle from start to finish off the host's frame tick. Each frame, hand the presentation the requests the battle has made, then pass the battle what the presentation knows:

```cpp
#include "battle/battle_sim.h"

using namespace ostinato;
using namespace ostinato::battle;

BattleSim battle(start, party, switches, cartridge.text, cartridge.monsterSprites, executor);
while (!battle.result()) {
    for (const BattleRequest& request : battle.takeRequests()) {
        presentation.handle(request);
    }
    battle.tick({.timeRunning = presentation.timeRuns(),
                 .presentationIdle = presentation.idle(),
                 .playerActions = menu.finishedActions()});
}
for (const BattleRequest& request : battle.takeRequests()) {
    presentation.handle(request);  // the close
}
party = battle.result()->party;
```

A host's frame is the presentation's step and then the battle's: the requests a tick makes are taken on the next frame, before that frame's tick. The battle is built with its first request made — the scene's opening — so the first frame's presentation opens the scene before the battle's first step. `BattleInput::pastTheRecords` carries the bytes past the party's records when the first party member's sprite sheet changed them this frame, and is empty otherwise ([start.md](start.md#a-seat-no-record-holds), [presentation.md](presentation.md)). With the port's own presentation, `battleInput(shown)` builds the input from its state (`BattlePresentationState`), the bytes included, and the host adds the player's actions:

```cpp
const std::vector<BattleRequest> requests = battle.takeRequests();
tickBattlePresentation(shown, battle.shown(), requests, context, confirmPressed);
BattleInput input = battleInput(shown);
input.playerActions = menu.finishedActions();
battle.tick(input);
```

`battle.shown()` is the battle as the picture reads it (`ShownBattle`, `src/battle/shown_battle.h`): the port's own state, or, for a battle handed to the cartridge's battle program at a jump past one of its tables, the cartridge's cells ([handed-to-the-cartridge.md](handed-to-the-cartridge.md)). `BattleInput::lookRefreshed` says whether the frame refreshed a party member's look, which a battle running the cartridge's battle program beside it spends each frame by; `battleInput()` fills it.

`BattleInput::actorLeftBelowTheRecords` carries the byte the presentation's work on the frame left in the cell below the first record after the frame interrupt, and is empty otherwise: `battleInput()` hands `kActorASheetLoadLeaves`, the data bank a sheet load saves, on a frame whose look refresh loads a sheet, and nothing for the opening's refreshes. The battle's own work in the tick writes the byte over as it runs — taking a command in, a party member's run roll, a damage-over-time action queued and a gauge filling that opens a member's menu each leave a byte of their own (`src/battle/past_the_records.h`) — and the last written stands. A refresh on that tick of a party slot whose record index is none takes the byte as the actor of the record below the first, and the frame interrupt's when nothing wrote it ([start.md](start.md#a-seat-no-record-holds)). On a cartridge whose calls have no known place (the Japanese cartridge) the battle writes no byte for a menu opening or a run roll, and a refresh that would read the cell throws. A host with a presentation of its own hands what that presentation's frame work left:

```cpp
BattleInput input = battleInput(shown);
input.actorLeftBelowTheRecords = kActorASheetLoadLeaves;  // this frame's look refresh loaded a sheet
battle.tick(input);
```

A tick takes the bytes past the records, the byte left below the first record and the player's commands in first; the byte is kept in `BattleState::actorLeftBelowTheRecords` for that tick alone.

`tick()` runs battle time every frame and one loop step on a frame the presentation is idle. The first idle frame enters the loop (`enterTheLoop()`) before its battle time: the random numbers move on one entry there, so the opening's frames, whose battle time takes in the player's commands, draw from where the start's rolls left them. Once the battle has an outcome the loop takes no more steps: on that frame and on every idle frame after it, `tick()` plays the end on through the executor (`ActionExecutor::continueBattleEnd()`) to the next script it asks for, so the end's scripts — the step back, the celebration's wait as its menus close and its frames before battle event 1, the wrap-up's 32-frame wait, every message of a win — take their frames with battle time running ([rewards.md](rewards.md), The battle's end; the celebration's frames, [presentation.md](presentation.md)). When the end has nothing left to play, `tick()` hands the party back (`result()`, a `BattleResult`) and requests `CloseBattleScene`; `result()` is empty until then, so the loop above runs through the end's frames. A won stage of the final battle requests `ScrollFinalBattleBackground` instead and starts the next stage `kFramesFromTheScrollToTheNextStage` (130) frames later — the scroll's 129 frames and the one the stage's start crosses before it seeds its random numbers from the play clock — the play clock and the frame count stepping on every one of those frames with battle time stopped and no loop step taken. After the result is set, `tick()` does nothing. A battle whose start can reach a jump past one of the battle's tables runs the cartridge's battle program beside its own when the start carries the cartridge's image; where it jumps, the cartridge's battle is the one `tick()`, `takeRequests()`, `shown()` and `result()` answer from, and `handedCourse()` says whether it closed, stalled or reset ([handed-to-the-cartridge.md](handed-to-the-cartridge.md)).

A host can also drive the two clocks itself. Battle time runs on every displayed frame; the loop steps only while no battle script is playing, because each script it starts is something the original waited on.

```cpp
#include "battle/battle_core.h"
#include "battle/battle_end.h"

using namespace ostinato::battle;

void runBattleFrame(BattleState& state, ActionExecutor& executor, Presentation& presentation, bool& loopEntered) {
    for (const BattleRequest& request : state.requests) {
        presentation.handle(request);  // last frame's requests; a RunBattleScript starts a script playing
    }
    state.requests.clear();
    if (!presentation.playingScript() && !loopEntered) {
        enterTheLoop(state);  // the opening has played: the loop is entered before this frame's battle time
        loopEntered = true;
    }
    tickBattleTime(state, presentation.timeRuns(), executor);
    if (!presentation.playingScript()) {
        // Once the battle has an outcome, stepBattle() hands it back without stepping, and the end plays
        // on a part at a time.
        if (const auto outcome = stepBattle(state, executor)) {
            if (continueBattleEnd(state, executor, *outcome)) {
                presentation.endBattle(*outcome);
            }
        }
    }
}
```

`Presentation` stands for whatever plays scripts and opens menus. It reports two things back: whether time runs this frame (it stops time during a battle event or the entry animation) and whether a script is still playing. A step that starts a script returns with `state.waitingForScript` set; the next `stepBattle()` after the script has played carries on from there. Calling `stepBattle()` again while a script is still playing would finish the action before the player saw it.

Within a frame, call `tickBattleTime()` first and `stepBattle()` second, and call `enterTheLoop()` once, on the first frame no script plays, before either. The two clocks share the random numbers, and that order keeps their draws in the original's sequence: the start leaves the position where its rolls left it, the opening's frames draw from there, and the loop moves it on as it is entered and at the end of every step.

Battle time advances at most once every two frames. `tickBattleTime()` steps `state.frameCount` on every call, time running or not, and runs a time update only when the count is two or more past `state.lastTimeUpdateFrame`. Both are bytes and the difference is a byte's, so a count exactly 256 past the last update reads as just updated and waits two more frames. In wait mode an open sub-menu (`state.timeStoppedByMenu`) holds time and moves `lastTimeUpdateFrame` up to the count on every frame it holds. A battle starts with the count at `BattleStart::frameCount` plus four, the steps the opening's sheet rounds make before any frame, and the last update at 0 ([start.md](start.md)).

## Battle slots and sets

`BattlerSlot` names one of the ten places: `BattlerSlot::character(0..3)` and `BattlerSlot::monster(0..5)`, with `index()` 0-9 (the party first), `isCharacter()` and `position()` within its side. `state.at(slot)` is that slot's `Battler`.

`BattlerSet` is a set of slots — `of(slot)`, `has`, `add`, `remove`, `count`, `empty`, `|`, `&`, `without`, `charactersOnly()`, `monstersOnly()`, `allCharacters()`, `allMonsters()`. It is two bytes, the party's then the monsters', each a `BattleSlotMask`.

```cpp
BattlerSet targets = BattlerSet::of(BattlerSlot::monster(0)) | BattlerSet::of(BattlerSlot::monster(2));
targets.count();                         // 2
targets.has(BattlerSlot::monster(1));    // false
```

## The battler

The fields of `Battler` group as follows.

| Group | Fields |
|---|---|
| Whose turn it is | `present`, `takesMenuInput`, `inBattleMenu`, `atbStopped`, `heldByStatus`, `heldByControl`, `actionQueued`, `menuMayOpen`, `skipAdvanceWait`, `defending`, `dotActionPending`, `emptyGaugeAfterAction`, `requeuePending`, `pendingUpdates`, `nearFatalSpellAvailable`, `airAnchored`, `mayActAfterJump` |
| The clocks | `gauge`, `atbRate`, `advanceWait`, `advanceWaitCounter`, `statusTimer`, `statusTimerStep`, `stopTimer`, `reflectTimer`, `freezeTimer`, `sleepTimer`, `condemnedNumber`, `damageOverTimePhase`, `morphGauge`, `turnTimer`, `runProgress`, `runFactor` |
| Who it is | `actor`, `record`, `recordIndex` (the index the battle keeps for a party slot's record, [start.md](start.md#a-seat-no-record-holds)), `graphics` (none for a seat no record holds and for an empty seat), `level`, `hp`, `maxHp`, `mp`, `maxMp`, `speed`, `vigor`, `stamina`, `magicPower`, `defense`, `magicDefense`, `evadeFactor`, `magicBlockFactor`, `status`, `equipmentStatuses`, `inflictableStatuses`, `instantDeathProtected`, `backRow` (the row attacks read), `backRowShown` (a party member's row in the picture, which places it, [layout.md](layout.md#laying-out-a-battle)), `human`, `undead`, `triggers`, `actsAsEnemy`, `aiTakesTurns`, `hasCounterScript`, `aiScript` |
| A monster's record | `monster`, `fightsAs` (the monster it fights as: a monster's own from its load, a party member's rage from the Rage menu, the random draw or the copy of the last rager's; its special attack is that monster's and is named for it; a formation change leaves it, so a slot the change empties keeps it), `monsterFlags` (first strike, harder to run from, can't run, the immunities), `diesAtZeroMp`, `impCritical`, `nameHidden`, `nameGroup`, `rareSteal`, `commonSteal`, `experience`, `gold`, `metamorph`, `specialAttack`, `specialAttackAnimation` |
| Its two hands | `weaponHand`, `shieldHand`: a party member's weapon and shield slots as its equipment refresh lays them; a monster's attack graphic in its weapon hand (`ItemId::EMPTY` for 183 monsters) and the fill in its shield hand; a rager's monster's attack graphic in both. A hand nothing has written holds `kHandItemFilled`, item 0 — a monster's off hand, both hands of a monster slot the formation leaves empty and of a party seat no one sits in |
| A party member's equipment | `relics`, the four element sets, `physicalBlockGraphics`, `magicBlockGraphics`, `relicEffects1`-`5`, `mayHoldTwoWeapons` (a Genji Glove; `kMayHoldTwoWeaponsFilled`, true, until the member's equipment refresh writes it), `equipsAs`, `commands` (four `MenuCommand`s: a row nothing built is the start's fill — `NONE`, not usable, `kTargetingFilled` — which an empty slot keeps; a command taken away at the start is `kMenuRowRemoved`), `spells`, `spellCount` |
| What its command took up | `itemInHand`, `dance` |
| Links | `controlledBy`, `charmedBy`, `seizing`, `seizedBy`, `lastAttacker`, `retaliationPending`, `bodyguard` (who takes its hits for a Love Token) |
| What the action being run does to it | `statusesToSet`, `statusesToClear`, `statusForCounter` (the statuses it is to have, for its answer to an attack), `lastHit` (who last hit it, with which command, spell, item and elements) |
| What it has waiting | `actions`, `counterActions` |

`kFallen` is the set of statuses a battler is off the field with for the battle's checks — Wounded, Petrified or a Zombie: `battler.status.hasAny(kFallen)`.

`BattleState` holds the ten battlers and the battle as a whole: the lines (`advanceWaitQueue`, `actionQueue`, `counterQueue`, `immediateActions`), the top action slot (`topActionSlot`), what the battle is making (`commandBeingMade`, `attackBeingMade`, `targetsBeingMade`, below), who is mid-turn (`actingBattler`, `counteringBattler`), Quick (`quickTarget`, `quickTurnsLeft`), the clocks, the sets of who is alive, joining, leaving, standing and fallen, the battle's flags, the story facts its end depends on, the action's report (`scratch`), Mimic's memory (`mimic`), the player's finished commands waiting to come in (`chosenActions`), the requests, and the outcome. It keeps the monsters' name list as it last built it for the presentation (`monsterNameData`, built by `monsterNameLines()`), the list as the presentation last drew it (`monsterNamesDrawn`) and whether a battle menu's window is open (`menuWindowOpen`), which together decide whether a name update draws ([Requests](#requests)). It also holds the battle's copy of the party (`party`) and of the battle switches (`switches`), the battle inventory, what the party knows, the formation and the one the battle began with, the scripted setup in force (`scriptedSetup`), the monster slots a monster was loaded into (`monsterSlotsLoaded`) and where the monsters being loaded take their HP from (`monsterHp`), the colosseum match, Doom Gaze's slot and the characters Possess has taken ([start.md](start.md)). What the commands use up or learn is there too: the desperation attacks used, the lores Strago saw, the last rager and the Golem's HP; and so are the monsters a monster's AI has hidden from aiming and which way each battler faces, which aiming reads ([targeting.md](targeting.md)). The settings it runs with are `config` (`BattleConfig`, copied from the party's configuration at the start). What the field handed it it keeps beside the party: what lies past the party's records (`pastTheRecords`), the party's z-level (`partyZLevel`), the byte after the background, the field's battle flags and the seven bytes after them (`byteAfterTheBackground`, `fieldFlags`, `bytesAfterTheFieldFlags`), the field's direct page cells it writes (`fieldDirectPage`) and the field's equipment effects, with every member's OR'd in (`fieldEquipmentEffects`). The tables it reads past their rows are spans and runs over the cartridge's bytes (`characterProperties`, `esperProperties`, `commandProperties`, `magicOrderRun`, `randomPickRun`, `levelUpExpRun`, `monsterItemsRun`, `danceKeptRun`, [start.md](start.md)). The battle's background (`background`) is the battlefield a dance changes and matches; the scene, how the presentation shows the party, is kept beside it — the slots shown in the party and as an enemy (`slotsShownInTheParty`, `slotShownAsAnEnemy`), the cast's places (`castPlaces`), whether the HUD hides the party's lines (`partyLinesHidden`) and the background shown (`backgroundShown`), worked out at the start and at each later stage of the final battle ([start.md](start.md#the-scene)). `statusesForThePresentation` is each party member's statuses as the battle last copied them for its picture — after every action's checks and as a jumper leaves the ground — which the party's looks follow ([presentation.md](presentation.md)).

## The ATB gauge

`AtbGauge::counter` is 16 bits; its high byte is the meter. 1 is empty and the meter climbs toward 255; when the counter passes `$FFFF` the meter reads 0 — full. `fillLevel()` is what the display shows, 0 (empty) to 255 (full).

| Member | Does |
|---|---|
| `meter()` | the high byte |
| `isFull()` | the meter reads 0 |
| `fill(rate)` | adds one update's fill; returns true when that fills it, keeping the low byte |
| `empty()` | meter to 1, keeping the low byte |
| `setNearlyFull()` | meter to 255: it fills at the next update |
| `stepBackAfterTurn()` | after a turn: a full gauge starts again from empty; any other moves one step on, unless one step from full |

Each update fills it by the battler's `atbRate`. `recalcAtbRate(state, slot)` works that out from `speed` and Haste or Slow, and sets the status-timer step at the same time:

```cpp
battler.speed = 40;
recalcAtbRate(state, slot);   // a character: atbRate 360, statusTimerStep 64
```

At speed 40 a character's empty gauge fills in 182 updates, 364 frames. A monster's rate is scaled by `state.config.speedSetting` (`monsterSpeedFactor()`); a character's is not. The speed and the 20 added to it are one byte, so a speed of 236 or more comes round: at 236 the rate is 0 and the gauge never fills, and at 255 the sum is 19. Only a seated character whose record lies past the party's records reaches such a speed.

## The advance wait

When a battler's gauge fills, its action does not run at once: the battler joins the advance-wait line, its turn is set up, and its advance wait runs — half its ATB rate per update into `advanceWaitCounter` — until the counter's high byte reaches `advanceWait`. Then it joins the action line. Each command adds its own wait from the command table when its turn is set up (`addAdvanceWait()`); a wait stops at 254, and one not yet set counts as 255. A command past the menu's thirty takes no wait and no aim.

## The status timers

Once every 16 time updates each battler's timers get a turn: `statusTimer` adds `statusTimerStep` (32 under Slow, 64, 84 under Haste) and only when that passes 255 do the timers below it move — so Haste makes statuses run out sooner. Stop counts down alone while it runs; otherwise the condemned count, the escape try, the Reflect, Freeze and Sleep timers, and the poison and regen beat take their step. `tickStatusTimers()` writes which of Stop, Reflect, Freeze and Sleep ran out (`StatusTimersExpired::ranOut()`, 0 when none did) as `state.targetsBeingMade.characters` on every tick that reaches it, and adds a `StatusTimersExpired` only when one did; that action stores the same byte. The remaining six of the 16 turns are the battle's: Roulette's Doom, the battle counter and the battlers' own timers, and the party's escape.

A condemned count that starts is 81 − R while R is at most 60, and 20 above it, where R is L plus a random 0 … L − 1 and L is `state.lastAttackLevel`: the level the last attack was made at, 20 as the battle starts. The one more than 20 + (60 − R) is the original's ([`docs/Bugs.md`](../../Bugs.md)). `CommandExecutor` keeps it up to date; an action that makes no attack of its own level leaves it. A party member's equipment refresh writes it too: after an equipment change it is the hit rate of what the last member refreshed holds in the shield hand — a second weapon's, the empty hand's 200, or 0 — until the next attack sets a level ([`docs/Bugs.md`](../../Bugs.md)).

## Actions and the lines

An `Action` is one of: `CommandAction` (a battle command with its attack, targets and MP cost), `AiTurn` (a battler's AI script has its turn, or answers an attack; `answering` is the battler a counterattack answers, no one for a turn; `attack` is the byte its place stores, the attack being made when it was added), `DamageOverTime`, `SpellWithoutCaster`, `StatusTimersExpired`, `PartyEscape` (the characters who got away leave; `member` is the one whose gauge filled or who got away on a try, no one when the battle's escape job made it), `ResetBattlePose`, `SeizeDrain`, `BattleEventAction`, `BattleMessageAction` (the battle's opening message), `NoAction` (handed to the executor when a battler's turn comes with nothing chosen), and the ones a monster's AI asks for: `FormationChange`, `MonsterDialogAction`, `MonsterVisibilityAction`, `ScanAction`, `MonsterAnimationAction`, `BattleVariableAction`, `BattleSwitchAction` and `AiEffectAction` ([commands.md](commands.md#the-battles-own-actions)).

```cpp
#include "battle/actions.h"

addAction(state, slot, CommandAction{.command = BattleCommandId::FIGHT,
                                     .targets = BattlerSet::of(BattlerSlot::monster(0))});
addCounterAction(state, slot, AiTurn{.answering = BattlerSet::of(BattlerSlot::character(0))});
                                                            // joins the counter line
addImmediateAction(state, PartyEscape{});                   // runs before anything else
addAutomaticAction(state, executor, slot, CommandAction{.command = BattleCommandId::FIGHT});
removeAllActions(state, slot);
```

| Function | Puts the action |
|---|---|
| `addAction()` | at the end of the battler's list |
| `addCounterAction()` | on its counterattack list; a battler with none waiting joins the counter line |
| `addActionOrCounter()` | on the counterattack list while a counterattack is running, otherwise the battler's list |
| `addImmediateAction()` | in the line that runs before everything else |
| `addAutomaticAction()` | at the end of the battler's list, with its advance wait added and aimed |
| `addActionAtFront()` | at the front of the battler's list, as it is (Palidor's jump) |

Take actions off with `removeAction()`, `removeCounterAction()`, `takeImmediateAction()` and `removeAllActions()`, and re-aim a turn's chosen commands with `retimeChosenActions()`: never change the lists directly. These functions keep `state.topActionSlot`, the top place of the original's one table of waiting actions. The first action added while no waiting action holds it takes it and writes the targets `storedTargets()` gives for it there; taking that action off frees the place and leaves its targets. A Jump's ready stance faces those targets, whatever its own are ([`docs/Bugs.md`](../../Bugs.md)).

```cpp
addAction(state, slot, CommandAction{.command = BattleCommandId::FIGHT,
                                     .targets = BattlerSet::of(BattlerSlot::monster(0))});
state.topActionSlot.holder;   // {ActionList::Turn, slot, 0}, when no action held the place
state.topActionSlot.targets;  // monster 0
removeAction(state, slot);
state.topActionSlot.holder;   // none; the targets stay
storedTargets(MonsterDialogAction{.dialog = 0x149, .nextStepByte = 0xFB});  // {0x01, 0xFB}
```

They keep `state.commandBeingMade` and `state.attackBeingMade` too: the command and attack of the action last made or aimed. `addAdvanceWait()` writes both from the command it is handed, a command past the menu's included, and `addAction()`, `addCounterAction()` and `addImmediateAction()` write what `storedWord()` gives for the action added; `addActionAtFront()` writes nothing. Four actions are made knowing only their command and take `state.attackBeingMade` as their attack where they are made: a monster's `AiTurn` when its turn comes with nothing chosen, a counterattack script's `AiTurn`, the Jump of a fighter still in the air as a final-battle stage starts, and the Revert a morph running out makes ([`docs/Bugs.md`](../../Bugs.md)). A battle starts with both at 0, and so does each later stage of the final battle: that stage's Jump takes what the stage's own start made before it, a near-fatal member's relic spell or nothing.

```cpp
addImmediateAction(state, ResetBattlePose{.character = BattlerSlot::character(3)});
state.attackBeingMade;                                         // 6: twice party slot 3's index
storedWord(AiTurn{.attack = state.attackBeingMade});           // {kAiTurnCommand, 6}
storedWord(PartyEscape{.member = BattlerSlot::character(1)});  // {kPartyEscapeCommand, 2}
storedWord(PartyEscape{});                                     // {kPartyEscapeCommand, kEscapeJobOffset}
```

They keep `state.targetsBeingMade` as well: the two bytes the battle last aimed with, which every action added stores as its targets (`storedTargets()`) and which then become what it stored. An action that knows no targets of its own — a battle message, a pose reset, Scan, a story event, damage over time, the party's escape — takes them as they stand (`targetsStored`), and a spell no one cast and status timers running out take their monsters' byte (`monstersByteStored`). `addAdvanceWait()` leaves the command's targets there as aimed, a command past the menu's included. `loadTargetsBeingMade()` loads what an action stores, or a set of targets, as the targets being made; the battle loop calls it as it takes an action to run, so the action's body reads them as the action stored them. Other writers are the start (the setup's seats over the monsters' byte the start finds — `BattleStart::targetsMonstersByteAtEntry`, or at a later stage of the final battle the byte the stage before left — then cleared, [start.md](start.md)), a turn's setup, a ready stance, the status timers, a monster's script choosing targets, the counterattack check and the attack, whose live targets they are while it runs: `setAttackTargets()` (`attack.h`) sets `attack.targets` and writes them wherever the attack is aimed again — the aim and a bounce's aim, a bodyguard stepping in, Runic drawing a spell in, the old targets taken back, an effect that picks a target of its own — so an action made inside the attack (Scan's report, a monster fading out under Doom) stores the targets as they stand there; the attack ends with its final targets, or none where it hits no one or is the AI's queued command.

```cpp
state.targetsBeingMade = TargetsBeingMade{.characters = 0x05, .monsters = 0x21};
addImmediateAction(state, ResetBattlePose{.character = BattlerSlot::character(1)});
storedTargets(state.immediateActions.front());   // {0x05, 0x21}
addAction(state, slot, CommandAction{.command = BattleCommandId::FIGHT,
                                     .targets = BattlerSet::of(BattlerSlot::monster(2))});
state.targetsBeingMade;                           // {0x00, 0x04}
```

A command's MP cost is set when it is added (`commandMpCost()`): Magic, X-Magic, Lore and Summon cost a party member the cost in its spell list — a summon what its esper's entry costs, 255 with no esper equipped, a spell not in the list nothing — and a monster the spell's base cost from the attack table. Setting `state.mimicking` makes the next action added free.

`BattlerQueue` is a line of battlers: `push`, `pop`, `erase` (everywhere), `contains`, `size`, `at(i)`.

## The player's commands

When the player finishes a command in the battle menu, add it to `state.chosenActions` (or pass it in `BattleInput::playerActions`). On the frame it is handed, when battle time runs on that frame, `takePlayerActions()` takes in every one waiting: the character joins the advance-wait line, its menu closes (`closeBattleMenu()`, after which the names drawn are the list as last built, since the window's closing redraws them), and its command is added — settled the way the original settles it (X-Magic becomes two spells, a summon of the equipped esper names it, a slot reel names its spell, the counted commands add their base, the commands that aim again drop their targets).

```cpp
state.chosenActions.push_back(PlayerAction{.character = BattlerSlot::character(0),
                                           .command = BattleCommandId::X_MAGIC,
                                           .attack = AttackId::FIRE,
                                           .targets = BattlerSet::of(BattlerSlot::monster(0)),
                                           .secondAttack = AttackId::ICE,
                                           .secondTargets = BattlerSet::of(BattlerSlot::monster(1))});
```

`PlayerAction::attack` is what the menu chose: a spell or item by its id, a dance by `DanceId`, a rage by `MonsterId`, a slot reel outcome 0-7, and for Summon, Lore, Magitek, Blitz and Bushido the attack's place in its own list. `AttackId::NONE` asks for the equipped esper, a random dance or a random rage.

A Blitz the party has not learned becomes the plain attack. A Blitz number from 8 to 127 is checked as the place it lands on counting around nine places, the eight blitzes and one that is never learned: 12 is made as the fourth blitz when the party knows it, and 17 is always the plain attack. The battle menu writes only 0-7 or `AttackId::NONE` for a Blitz; the check the original makes on the larger numbers is in [`docs/Bugs.md`](../../Bugs.md).

## The battle loop

Each `stepBattle()` first works out again any party member whose equipment the Item menu changed, then does the first of: an interrupting action; dropping the party's choices when Gau has just joined; a counterattack; taking newly dead monsters off the field; the battle's end; a battler starting its advance wait; a battler's turn. A battler's turn runs its first action and, once the script has played, settles every battler (statuses, who is alive, who joins and leaves, pending updates, menus, who is held) and either stays mid-turn for its next action or steps back.

What happens in each, and in what order, is in the contract.

## The executor

`ActionExecutor` is the seam the rest of the battle plugs into. Every member has a default that does nothing.

| Member | Called when |
|---|---|
| `execute(state, actor, action)` | an action runs; returns the battle script that shows it |
| `aim(state, actor, command)` | a command is chosen or re-timed and has to be aimed |
| `chooseAutomaticAction(state, actor)` | a party member acting on its own has nothing chosen |
| `runAi(state, actor)` | a battler's AI takes its turn: a monster's `AiTurn` reaches the front of its actions, or a party member with a script fills its gauge |
| `runCounterAi(state, actor, answering)` | a battler's counter AI answers: its counterattack `AiTurn` reaches the front of the counter line, and `answering` is that action's `AiTurn::answering` |
| `checkControl`, `releaseLinks`, `clearControl` | after every command, for control, Zinger, Love Token and Charm |
| `refreshCommandList`, `refreshMorph` | an action left those updates pending for a battler; `refreshCommandList` also after an equipment change |
| `checkNearFatal(state, slot)` | the last thing for each battler as the battle settles after an action: a near-fatal battler's relics cast their spells |
| `tickMorph(state, slot)` | every time update, for the morphed battler |
| `applyStatusChanges(state)` | the battle's start and a formation change: the statuses waiting to be set go on |
| `initAi(state, slot)` | a monster is loaded, or a scripted battle seats a party member with a script: get its AI ready from `aiScript` and set `hasCounterScript` |
| `chooseDanceStep`, `chooseRageAttack`, `chooseRandomEsper` | a menu choice comes in: the dance step, the rage's attack, a slot reel's esper; each returns what it is given by default |
| `continueBattleEnd(state, outcome)` | `BattleSim`, on every idle tick from the one the battle has an outcome; it returns true once the end has nothing left to play, and the party is handed back then. `CommandExecutor` plays the win, the loss or the special ending on to its next script ([rewards.md](rewards.md#the-battles-end)); the default returns true at once |

Before `execute` runs, the battle resets `state.scratch`; the command reports there who it ended up hitting, whether Interceptor guarded someone, which characters a Black Belt may answer for, and whether counters are disabled. Whether the hit was physical is `state.lastAttackPhysical`, which only a loaded record sets — an action that makes an attack, and a command being aimed as it is queued (`aim`) — so after an action that makes none it still holds the last record's. The start sets it, and a party member's equipment refresh writes it too, at the battle's start and after an equipment change: it becomes whether that member's stamina is odd, and `state.lastAttackLevel` becomes their shield hand's hit rate (and `state.lastAttackStat` their weapon hand's). The counterattack checks read the flag and the level straight after.

```cpp
struct Swing : ActionExecutor {
    std::vector<BattleScriptCommand> execute(BattleState& state, std::optional<BattlerSlot> actor,
                                             const Action& action) override {
        if (const auto* command = std::get_if<CommandAction>(&action); command && actor) {
            for (int i = 0; i < kBattlerSlots; ++i) {
                const BattlerSlot target = BattlerSlot::fromIndex(i);
                if (command->targets.has(target)) {
                    Battler& hit = state.at(target);
                    hit.hp = hit.hp > 10 ? hit.hp - 10 : 0;
                    hit.lastAttacker = *actor;
                    hit.retaliationPending = true;
                }
            }
            state.lastAttackPhysical = true;
        }
        return {};
    }
};
```

`NullExecutor` is the base class itself: nothing happens, no AI acts. `CommandExecutor` ([commands.md](commands.md)) is the battle's own: it carries out every action, aims commands, chooses for the battlers no one chooses for, runs each battler's AI script on its turn, when it answers an attack and when it takes its slot ([ai.md](ai.md#in-a-battle)), settles the menu choices left to chance, puts on the statuses waiting at the start and at a formation change, casts the near-fatal relics' spells ([status.md](status.md)), lets go of the links between battlers after each action and runs Morph's meter ([effects.md](effects.md)).

## Requests

`state.requests` collects, in order, what the presentation has to do: `OpenBattleScene` (the battle begins), `OpenBattleMenu`, `CloseBattleMenu`, `RefreshBattleMenu`, `RunBattleScript`, `RefreshMonsterNames`, `ScrollFinalBattleBackground` (a final-battle stage is won), `CloseBattleScene` (the battle is over), `AddItemObtained` (a party member came away from an action holding an item, which joins the items obtained on its way into the battle inventory; the request carries the item; the loop asks for it once the action's script has played and the battle has settled) and `VictoryFanfare` (a won battle's fanfare, asked for by the battle's end). A `RunBattleScript` can also come during an action, ahead of the action's own: Scan plays each of its messages that way. A `RunBattleScript` holds `BattleScriptCommand`s and is the one request the loop waits on. `RefreshMonsterNames` says whether the redraw takes a frame (`takesAFrame`): it does when the list differs from the names last drawn and no battle menu window is open, and the loop's pass then waits that frame out, battle time running, before going on; otherwise nothing is drawn and no frame passes. The battle core writes `ReadyStance` (a character stepping forward for its command, or leaping for a Jump), `StepBack` and, as each stage of the final battle opens, `FormationChanges` (the background scrolling on and the stage's monsters coming in); the actions write the rest — names, animations, messages ([commands.md](commands.md)).

## The battle's end

`stepBattle()` returns a `BattleOutcome` once the battle is over, and keeps returning it: `BattleWon`, `BattleLost` (with the message shown, if any) or `BattleEnded` (with a `BattleEndReason`: the story's time ran out, Gau leapt, ended at once, rages learned, the final battle's next stage with its formation, a story countdown, Zone Eater). A story countdown ends the battle at the first check after `state.eventTimerExpired` is set: the host sets it on the frame the countdown runs out, and a battle entered with the countdown's switch (`game::kTimerExpiredSwitch`) set starts with it. Gau joining on the Veldt and Shadow walking off happen in place of a win (Gau, to a party of fewer than two standing, only once he has joined the party before — `state.gauObtained`); they start a battle event and the battle goes on until the next check finds it won. Shadow's record leaves `state.party` as he walks off — its membership cleared and its esper none — so the party the battle hands back holds him out of it.

Once there is an outcome the loop takes no more steps, and the end plays a part at a time (`continueBattleEnd()` in `src/battle/battle_end.h`, [rewards.md](rewards.md#the-battles-end)), battle time running through the frames of its scripts: the gauges fill, the timers run and Morph's meter runs down until the party is handed back.

## Random numbers

`BattleRng` reads the shipped RNG table: `next()` (0-255), `below(n)` (0 to n − 1), `coin()`, `pickFrom(set)` (one member, the party's counted first; an empty set draws nothing). The loop moves the position on by one entry without drawing as it is entered (`enterTheLoop()`) and at the end of every step after that (`stepBattle()`), so tests set `state.rng = BattleRng(position)` to fix what a battle will draw.

`nextFrom(entries)` steps the same position and reads a `RngEntries` (256 bytes, by position) instead of the table. The Chain Saw's kill rolls this way, from `state.chainSawRollEntries`: the original reads its number 256 × N bytes past the table's start, where N is a byte the field's dialog leaves above the position, so the entries are the table's own (`kRngTableEntries`) only while N is 0. The battle takes them from `BattleStart::chainSawRollEntries` ([start.md](start.md)), and nothing in a battle changes them. The original's behavior is in [`docs/Bugs.md`](../../Bugs.md).

```cpp
state.chainSawRollEntries.fill(0x04);   // every roll's low two bits clear: every Chain Saw kills
std::uint8_t roll = state.rng.nextFrom(state.chainSawRollEntries);
```

`pickWeighted(rng, weights, offered)` picks one of four choices by a row of `kRandomBitRates`: each offered choice reaches its weight + 1 further along a running byte total, and one draw below that total picks the first choice it falls short of. The battle type and Umaro's attack are chosen this way.

```cpp
const std::array<bool, 4> offered{true, true, false, false};
std::optional<std::size_t> picked = pickWeighted(state.rng, kRandomBitRates[0].weights, offered);
```

## Gotchas

- **Step only while no script plays.** A step that started a script expects the next call to come after the script has played; that is where the rest of the action happens.
- **A speed change takes effect at the battler's next action.** Set `pendingUpdates.speed`, or call `recalcAtbRate()` yourself if you need it now.
- **A Jump goes round twice.** The first time a Jump reaches the front of the action line the battler only leaves the field and goes back to the advance-wait line, where the leap plays; it lands with the attack the next time.
- **An interrupting action has no actor.** `execute()` receives an empty `actor` for it; the battler it concerns is in the action itself (`SpellWithoutCaster::target`, `StatusTimersExpired::battler`).
- **The player's choices come in only on frames battle time runs.** While the presentation has stopped time they wait in `state.chosenActions`; in wait mode an open sub-menu does not keep them out.
- **Gauge low bytes matter.** A gauge keeps the part-step it had gained when it filled; tests that pin the frame a gauge fills on set the whole counter.

## Where to change

| To change | Edit |
|---|---|
| How fast gauges fill, Haste and Slow | `recalcAtbRate()` and the timer steps in `battle_clock.cpp` |
| A command's advance wait | the command table (`commandAdvanceWait`, `data/battle_commands.h`) |
| When status timers run out | `runBattlerTimers()` in `battle_clock.cpp` |
| The order the loop serves things in | `runLoopStep()` in `battle_loop.cpp` |
| Who answers an attack | `checkCounterattacks()` in `battle_loop.cpp` |
| When the battle ends | `checkBattleEnd()` in `battle_loop.cpp` |
| When the loop moves the random numbers on | `enterTheLoop()` and `beginNextStep()` in `battle_loop.cpp`; when `BattleSim` enters the loop, `BattleSim::tick()` in `battle_sim.cpp` |
| How a chosen command is settled | `settleCommand()` in `player_intake.cpp` |
| What `BattleSim` does at the end | `BattleSim::finish()` in `battle_sim.cpp` |
| What a command does | `CommandExecutor::execute()` ([commands.md](commands.md)), or your own `ActionExecutor::execute()` |
