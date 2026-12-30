# Battle core — behavioral contract

Behavioral specification for the battle core: battle time (the ATB gauges, the advance waits and the status timers), the lines battlers wait in, the battle loop that takes turns, what happens after every action, how a battle ends, a battle's start from a formation and the party — who stands in the party slots, each member's battle stats from their equipment, their commands and spells, the battle inventory, the monsters, the battle type and the starting gauges — the player's commands as the battle takes them in, what the game keeps when the battle ends, and a battle run from a frame tick. All citations point into the pinned reference tree `original-src/` (everything8215/ff6 @ `1ea47b5`); line numbers are into `src/battle/battle_main.asm` unless another file is named. This document is the test authority for `tests/test_battle_state.cpp`, `tests/test_battle_clock.cpp`, `tests/test_action_queue.cpp`, `tests/test_battle_loop.cpp`, `tests/test_party_setup.cpp`, `tests/test_spell_lists.cpp`, `tests/test_battle_start.cpp`, `tests/test_player_intake.cpp`, `tests/test_battle_sim.cpp` and `tests/test_item_menu_writes.cpp`.

What each command does, how actions are aimed, how an AI chooses, and the status effects that tie two battlers together are outside this contract: the battle core calls them through `ActionExecutor` and specifies only when.

## Sources

| Behavior | Source | Port surface |
|---|---|---|
| Battle time, per displayed frame | `UpdateBattleTime` `:2668-2722` | `tickBattleTime()` |
| The gauge | `actioncounter` `:2755-2779`, `_inputwindowopen` `:2785-2809` | `AtbGauge`, `Battler::gauge` |
| The advance wait | `gaugefull` `:2728-2749` | `Battler::advanceWait`, `advanceWaitCounter` |
| The ATB rate | `CalcSpeed` `:1539-1571` | `recalcAtbRate()` |
| The timer jobs | `DecCounters` `:14839-14905`, `timer` `:14939-14963`, `rigenetimer` `:14990-15035`, `GlobalCounter_00/01/05` `:15040-15114` | `tickBattleTime()` |
| Escaping | `CheckRunAway` `:15120-15143`, `CreateRunAwayAction` `:15083-15094`, `UpdateMonsterGfxBuf` `:15169-15250` | `refreshRunDifficulty()` |
| The loop | `BattleLoop` `:67-144` | `stepBattle()` |
| Adding actions | `CreateImmediateAction` … `CreateAction` `:12881-12964`, `GetMPCost` `:12970-13013`, the line writers `:12832-12871` | `addAction()` and its siblings |
| Advance wait for a command | `CalcCmdDelay` `:614-647`, `CmdDelayTbl` `:1060-1062` | `addAdvanceWait()` |
| A battler's turn | `ExecAction` `:194-290`, `InitPlayerAction` `:389-441`, Mimic `:298-368`, `EndAction` `:374-380` | `stepBattle()` |
| Starting the advance wait | `_c22188` `:5731-5790`, `QueueAction` `:488-568` | `stepBattle()` |
| Counterattacks | `ExecRetal` `:12410-12462`, `CheckRetal` `:12525-12614` | `stepBattle()` |
| Interrupting actions | `_c22163` `:5704-5723` | `stepBattle()` |
| After every command | `ExecCmd` `:3089-3129`, `AfterAction1` `:1068-1116`, `CheckDeadMonsters` `:3135-3153`, `UpdateDead` `:12291-12361`, `_timeenable` / `_timeenable2` `:3159-3212`, `AfterAction2` `:1324-1377` and the routines it calls `:1383-1533` | `stepBattle()`, `refreshAliveSets()` |
| Removing actions | `RemoveAction` `:469-482`, `RemoveAllActions` `:1579-1600`, `QuetzEffect` `:1779-1803` | `removeAction()`, `removeAllActions()` |
| The battle's end | `CheckBattleEnd` `:11891-12017`, `CheckFinalBattle` `:12245-12262` | `stepBattle()` → `BattleOutcome` |
| Random numbers | `Rand` `:12378`, `RandA` `:12390`, `RandCarry` `:12367`, `RandBit` `:13495` | `BattleRng` |
| Placing the party | `InitParty` `:7716-7919`, `GetCharID` `:7927-7934` | `placeParty()` |
| Loading the party | `InitChars` `:6201-6222` | `loadParty()` |
| Equipment into stats | `UpdateEquip` `:2289-2389`, `UpdateEquipTbl` `:2394-2450`, `CheckHPBoost` `:2456-2472`, `CalcEquipEffect` `:2480-2646`, `EquipEvadeTbl` `:2651-2662` | `deriveEquipment()` |
| Stats into the battler | `UpdateEquipBattle` `:6733-6834`, `InvertEvade` `:6719-6727`, `FixImmuneStatus` `:6359-6380` | `applyDerivedStats()` |
| HP, MP and statuses | `LoadCharProp` `:6602-6663`, `CalcMaxHPMP` `:6669-6712` | `loadPartyMember()`, `boostedMaximum()` |
| Battle commands | `InitCmdList` `:13697-13807`, `InitCmd_00`-`_05` `:13813-13868`, `RelicCmdTbl1/2` `:13879-13886` | `buildCommandList()` |
| Spell lists | `InitSpellList` `:14049-14200`, `ValidateSpellList` `:14206-14295`, `CalcMPCost` `:14321-14336`, `UpdateEnabledMagic` `:14362-14420` | `buildSpellLists()`, `loadSpellList()`, `refreshCastableSpells()` |
| Status immunity | `UpdateImmuneStatus` `:6386-6433` | `refreshStatusImmunity()` |
| The battle inventory | `InitInventory` `:13911-13956`, `LoadItemProp` `:13981-14037` | `loadBattleInventory()`, `battleItem()` |
| Known skills | `InitSkills` `:14473-14513` | `loadKnownSkills()` |
| Equipment changed mid-battle | `UpdateCharProp` `:5595-5631` | `applyEquipmentChanges()` |
| A battle's start, in order | `InitRAM` `:6317-6332`, `InitBattle` `:6053-6195` | `startBattle()` |
| The formation | `LoadBattleProp` `:7940-7992` | `chooseFormation()` |
| The monsters | `InitMonsters` `:7672-7710`, `LoadMonsterProp` `:7307-7436`, `InitAI` `:7442-7466`, `CheckFirstStrike` `:7483-7498`, `LoadRageProp` `:7504-7550`, `AddHalf` `:11864-11873` | `loadMonster()` |
| The battle type | `ChooseBattleType` `:7556-7578`, `RandBitWithRate` `:13525-13548`, `InitBattleType` `:7584-7666` | `chooseBattleType()`, `applyBattleType()` |
| Status immunity at the start | `InitStatus` `:6439-6445` | `refreshStatusImmunity()` |
| The starting gauges | `InitGauge` `:6228-6299` | `fillStartingGauges()` |
| The player's commands | `GetPlayerAction` `:12620-12653`, `FixPlayerCmd` `:12671-12680`, `FixPlayerAttack` `:12686-12795` | `takePlayerActions()` |
| What the game keeps | `UpdateSRAM` `:12092-12179`, `RemoveChar` `:11879-11885` | `writeBack()` |
| The final battle's stages | `CheckFinalBattle` `:12245-12262`, `BattleEnd_06` `:12204-12239` | `startNextFinalBattleStage()` |
| A battle from a frame tick | `BattleLoop` `:67-144`, `UpdateBattleTime` `:2668-2722`, `TerminateBattle` `:150-154` | `BattleSim` |

## The two clocks

A battle runs on two clocks.

**Battle time** moves on every displayed frame, including the frames of an attack's animation and of the battle's end: the graphics program calls `UpdateBattleTime` from both its own frame wait (`BtlGfx_01` `btlgfx:392-409`, whoever asks for it — the loop or the wrap-up) and the one it uses inside animations (`WaitFrame` `btlgfx:425-439`), unless it has stopped time itself (battle events other than Gau's and Wrexsoul's, the entry animation, the final battle's scroll between its stages). `tickBattleTime(state, timeRunning, executor)` is called once per displayed frame; `timeRunning` carries the presentation's stop. Before anything else on a frame time runs, it takes in the commands the player has finished choosing (below, "The player's commands").

**The battle loop** takes one step per frame while no battle script is playing. Its first act in each pass is to wait for the next frame (`:73-74`), and every command it runs waits for the command's script to play (`ExecCmd` `:3120-3121`). `stepBattle()` runs from one wait to the next. A step that starts a script returns with `BattleState::waitingForScript` set; the next call, made once the presentation has finished playing it, carries on from there.

Within a frame, battle time runs first and then the loop (battle time runs inside the loop's frame wait). The loop's per-pass bookkeeping (the random-number advance and the Quick reset, `:68-71`) comes at the end of `stepBattle()`, just before the next wait. The first pass's advance comes as the loop is entered (`RestartBattle :63-64`, then `BattleLoop :67-68`), after the opening's frames (`InitBattle :6192-6193`): `enterTheLoop()`, which `BattleSim` makes on its first idle frame, before that frame's battle time. The opening's frames run battle time with the random numbers where the start's rolls left them, so a command the player finishes on one of them — a random Rage, Dance or esper, a run roll — draws from there, and the random numbers each clock draws come out in the original's sequence.

## Battle time

### The two-frame update

Battle time advances only when **the frame count is two or more past its value at the last update** (`:2675-2681`), so the gauges move at half the frame rate. The frame count is the graphics program's (`$0E`, stepped by its interrupt every frame, `btlgfx:1615-1617`, and once in each of the opening's four sheet rounds before any frame runs, `InitCharGfx btlgfx:8489-8499`), `BattleState::frameCount`, starting at `BattleStart::frameCount` plus the opening's four; its value at the last update is `$3A6C`, `BattleState::lastTimeUpdateFrame`, which the start's fill leaves 0 whatever the count holds (`InitBattle :6056-6060`). Both are bytes and the comparison is a byte's: a count 256*k* past the last update reads as equal and 256*k* + 1 past as one past, and neither updates. While time is stopped the frames still pass, so the first running frame afterwards updates at once. In wait mode, a command's sub-menu being open (`BattleState::timeStoppedByMenu`) holds time, and every frame it holds is stored as the last update's (`:2672-2674`, `:2717-2718`), so two running frames are needed after it closes. In active mode the sub-menu does not stop time.

### One update

1. The **turn counter** goes up by one (`:2682-2684`).
2. One **timer job** runs (below).
3. For each battler from slot 9 down to slot 0 (`:2686-2715`): the morphed battler's Morph meter runs down (`executor.tickMorph`); then a battler that is present, not the monster Zinger has taken, and not in its menu, held, or with an action ready (`:2690-2696`) —
   - if its gauge is stopped, its **advance wait** advances, unless the party is running and it is a character on the party's side, on the ground and not a zombie (`:2697-2710`);
   - then, if its gauge is not full, the **gauge** fills (`:2711-2713`).

### The gauge

The gauge is a 16-bit counter whose high byte is the meter: 1 is empty, it climbs to 255, and when the counter passes `$FFFF` it reads 0 — **full** (`:2758-2767`). The low byte carries the part of a step the gauge has gained and is kept when it fills, so the next turn starts that much ahead. The display shows the high byte less one: 0 empty, 255 full (`UpdateCounterGfxBuf` `:15153-15155`).

Each update adds the battler's **ATB rate**. When that fills it (`:2763-2809`):

- a character starts the party's escape if it is due (below);
- the advance-wait counter's high byte and the advance wait are cleared;
- the gauge stops; a battler that does not take menu input **joins the advance-wait line**;
- otherwise the battler's menu **may open**: a party member on the ground, with menus allowed, opens its battle menu (`OpenBattleMenu`); a monster reaching this point joins the advance-wait line. The menu shows the controlled monster's attacks when the character is controlling one: the English versions read the control-menu flag (`$3e4d.0`), the Japanese version the Chant status (`:2795-2801`).

### The ATB rate

`recalcAtbRate()` (`CalcSpeed`): let *c* be **32 under Slow, 84 under Haste, 64 otherwise** (Slow is tested first, `:1541-1549`). *c* is also the battler's status-timer step. Let *s* = (speed + 20) mod 256; a monster's *s* is first scaled by the battle-speed setting, *s* × (255 − 24 × setting) / 256, rounded down (`:1560-1563`). The rate is (*s* × ⌊1.5*c*⌋) / 16, rounded down (`:1565-1568`).

| Battler | Speed | Status | Rate |
|---|---|---|---|
| Character | 40 | — | 360 |
| Character | 40 | Haste | 472 |
| Character | 40 | Slow | 180 |
| Monster, setting 0 / 2 / 5 | 40 | — | 354 / 288 / 186 |

At speed 40 a character's empty gauge (counter `$0100`) fills on its 182nd update, 364 frames.

Speed + 20 is a byte addition (`lda $3b19,x; adc #$14` in the narrow accumulator, the carry clear, `:1551-1552`): a speed of 236 or more comes round, 255 to 19. A monster's speed is at most 99 and a record's stats stop at 128, but a seated character whose record index names a place past the records reads its speed there — an inventory item id for Kefka's and Gestahl's graphics bytes — and can hold any byte.

The rate is worked out again at a battler's next action, not the moment its speed changes: every action leaves a pending speed update (`:261-263`), applied after the action (`:1361-1363`).

### The advance wait

The advance wait is the pause between a battler's gauge filling and its action running. Each update it adds half the ATB rate to the 16-bit advance-wait counter (`:2731-2735`); when the counter overflows, or its high byte reaches the battler's advance wait, the action is **ready**: the wait is cleared, the battler joins the action line and is marked as having an action ready (`:2737-2747`). A wait not yet chosen counts as 255. At rate 360 a wait of 16 is ready on the 23rd update.

### The timer jobs

A phase counter goes up by one each update; the value before the increase, modulo 16, picks the job (`:14841-14845`): **0-9 runs battler 0-9's timers, 10-15 run the battle's own jobs.** Each battler's timers, and each battle job, therefore run once every 16 updates (32 frames).

**A battler's timers** (`:14848-14885`), only while it is present: its status timer adds its step (32/64/84); only when that passes 255 does anything below happen —

1. A running **Stop** timer counts down and nothing else happens; when it reaches 0, Stop ends and the Reflect, Freeze and Sleep timers take their step too (`:14858-14863`).
2. A battler held by Dead, Petrify or Stop stops here.
3. A **condemned count** of 2 or more counts down; reaching 1, Doom strikes (`SpellWithoutCaster` with Doom, an action that interrupts the line, `:14867-14874`, `CondemnDeath` `:15058-15062`).
4. A character **tries to get away** (below).
5. A due damage-over-time beat becomes an action (below).
6. The **Reflect, Freeze and Sleep** timers each count down while above 0; any that reaches 0, or Stop having just ended, creates one `StatusTimersExpired` action that interrupts the line, naming which ran out (`timer` `:14939-14963`). Every tick that reaches this step writes which ran out — a bit each for Stop, Reflect, Freeze and Sleep, 0 when none did — as the party's byte of the targets being made (below), an action made or not (`:14941`); the monsters' byte stays.
7. The **damage-over-time beat** moves on, and of eight beats, 0 and 4 make regen due and 2 makes poison due (`:14879-14884`, `StatusCounterTbl`).

**Damage over time** (`rigenetimer` `:14990-15035`), unless one is already waiting: poison due on a poisoned battler → `DamageOverTime{Poison}`; else regen due → `{Sap}` for Sap or Phantasm, `{Regen}` for Regen; else, holding a battler in **Seize** → `SeizeDrain`. Each goes on the battler's counterattack list (so it joins the counter line) and marks one as waiting. A due beat is used up whether or not it creates an action.

**The battle's jobs:** 10 — Roulette's choice, if any, is struck by Doom and cleared (`GlobalCounter_00`); 11 — the battle counter goes up, and so does the own timer of every present battler that is neither dead nor petrified (`GlobalCounter_01`); 15 — while the party is running: if it cannot run, the escape action (which shows "can't run away") starts; otherwise, once in every eight passes of this job (the phase after its increase has bits 4-6 clear, `:15073-15075`), the escape starts if a character has got away (`GlobalCounter_05`); 12-14 do nothing.

### Escaping

While the party is running, a character on the party's side that has not left the battle tries on each of its timer steps (`CheckRunAway`): with a **run difficulty** of 0 it gets away at once and the escape starts; otherwise its progress gains 1 + random(0 … run factor − 1) and it gets away when the progress reaches the difficulty.

The **escape** (`PartyEscape`, an action that interrupts the line) starts only while the party is running, at least one character has just got away and the battle is not in the colosseum, and only once until the loop's next pass (`:15083-15094`, `:111-112`). Three routes make it, and its slot stores as its attack the index register each leaves (`CreateImmediateAction` `:12885-12886`): a party member whose gauge fills while the party is running (`actioncounter` `:2757-2766`) and a member who gets away on a try (`CheckRunAway` `:15120-15132`) store twice that member's index, the one whose gauge filled even when another member is the one who got away; the battle's escape job (`GlobalCounter_05` `:15067-15076`) stores its own place in the table of battle-wide jobs, `$0A` (`DecCounters` `:14886-14891`). `PartyEscape::member` names the member, or no one when the job made it.

**Run difficulty** (`refreshRunDifficulty()`, from `UpdateMonsterGfxBuf` `:15179-15250`), worked out whenever the monster list changes: 2 for each monster present, not fallen, in play and not dead, petrified or a zombie, 6 for one that is harder to run from; 0 in a side attack or after a pre-emptive strike. The party cannot run (`cannotRun`, `$b1.1`) when a monster prevents it, when a pincer attack has monsters standing on both sides, or when a party member is fighting for the other side; only the first is a monster that cannot be run from (`escapeBlockedByMonster`, `$b1.2`, `:15205-15210`), which is what stops Warp and the Smoke Bomb.

## The lines and the lists

Each battler keeps its **actions** in the order they were chosen, and its **counterattacks** in the order they were triggered. The battle keeps three lines of battlers — the **advance-wait line**, the **action line**, the **counter line** — and one line of **actions that interrupt** everything else.

| Function | Source | Where the action goes |
|---|---|---|
| `addAction()` | `CreateNormalAction` `:12928-12938` | the end of the battler's list |
| `addCounterAction()` | `CreateRetalAction` `:12910-12922` | its counterattack list; a battler with none waiting joins the counter line |
| `addActionOrCounter()` | `CreateDefaultAction` `:12900-12904` | the counterattack list while a counterattack is running, the battler's list otherwise |
| `addImmediateAction()` | `CreateImmediateAction` `:12881-12894` | the interrupting line, behind any already there |

**MP cost** is set when an action is added (`GetMPCost`): Magic, X-Magic, Lore and Summon cost a party member what its own spell list says (nothing for a spell not in it) and a monster the spell's base cost; every other action costs nothing. An action added while Mimic is copying costs nothing, and the next action added, of any kind, uses that up (`:12975-12977`).

**The advance wait for a command** (`addAdvanceWait()`, `CalcCmdDelay`): the command's wait from the command table (16 for most; 32 for Magic, Lore, X-Magic, Health and Shock; 0 for Morph and Revert; 224 for Jump) adds to the battler's current wait, which stops at 254; a wait not yet set counts as 255. The command is then aimed (`executor.aim`). A command of `$1E` or above takes neither (`:621-622`). The command and attack are written as the attack being made first, whatever the command (`:617-619`; below, "The top action slot").

**Removing everything** (`removeAllActions()`): the battler's actions go (its counterattacks stay), it leaves the advance-wait line, a full gauge is set one step from full with the menu, stopped and ready marks cleared, and a party member goes back to standing normally (`ResetBattlePose`).

The original keeps the actions of all ten battlers in one shared pool of 128 entries and the lines in 256-entry rings, with an overflow rule for a full pool; neither size is reachable in a battle, and the port keeps each list and line as a growable sequence with the same order.

## The battle loop

Each `stepBattle()` serves, in this order, the first of these that has work, and that one thing is the step (`BattleLoop` `:67-144`):

1. Party members whose equipment the Item menu changed are worked out again (below, "Equipment changed mid-battle"; this never ends the step).
2. Characters whose menus need redrawing get `RefreshBattleMenu` (this never ends the step).
3. An **interrupting action**.
4. **Gau has just joined** on the Veldt: every living party member on the ground drops what it had chosen (`ResetForVeldtGau` `:1663-1673`).
5. A **counterattack** in progress, else the next battler in the counter line.
6. **Monsters that died** and are still standing leave the field.
7. If the monster list changed, run difficulty is worked out again and `RefreshMonsterNames` is requested. When the list differs from the names last drawn and no battle menu window is open, the redraw spends one frame, battle time running and no look refreshed, and the pass goes on after it (`UpdateMonsterNames` `btlgfx:321-337`); otherwise nothing is drawn and the pass goes on at once. The escape may start again.
8. **The battle's end** is checked.
9. The battle forgets who was attacked and whose counter AI ran this pass, and that a counterattack was running.
10. The next battler in the **advance-wait line** starts its wait.
11. A battler **mid-turn**, else the next in the **action line**, takes its turn.
12. With nothing in the action line, a battle that was being kept going may end.

After the step, the random-number position moves on by one entry, and a Quick count that has run out is cleared (`:68-71`). A step that waits on a script does this only when it finishes. The first pass's advance is made as the loop is entered, before the first step's frame (`enterTheLoop()`, above, "The two clocks").

### An interrupting action

The first interrupting action runs with no battler taking it (`_c22163`); a counterattack is marked as running, so nothing counters it.

### A battler's turn

`ExecAction` (`:194-290`). The battler stops being the one mid-turn. Then, while it has actions:

- A **Mimic** becomes the last command a character used — its last Jump, or its last command, with an X-Magic second spell added behind it at no MP cost (`:298-327`). With no command yet used, Mimic is a Fight with no targets.
- The action is prepared (`:389-441`). A command other than Magitek whose user's statuses have changed since it was chosen loses its targets, to be aimed again. An **Imp** using a command its Imp flag does not allow fights instead, for no MP, at one random target from those it had — never one on its own side unless that one fights for the other side.
- An **AI turn** is removed and the AI runs (`executor.runAi`); the loop goes round again for what it chose (`:211-224`).
- A **Jump** by a battler on the ground leaves the field: it is marked away, its gauge stops, it is no longer ready, its advance-wait counter's high byte is cleared, and it rejoins the advance-wait line; the turn ends there (`:225-230`, `:178-185`). A Jump by a battler already away lands now.
- If this is the battler's **last** action, battle menus are allowed again, and the Quick target's count goes down — reaching 0, Quick ends (`:232-244`).
- A battler **held** by status or control keeps the action and is marked to go back in line later; the turn ends (`:245-250`).
- The action is taken off its list.

A battler with no actions takes a turn with no effect (`NoAction`). Then it is no longer stopped or ready and is marked held-by-control while it acts (`:255-258`); if present, its speed update is set pending and the action runs; if not, the turn ends without one.

**After the turn** (`:269-290`), once its script has played: the monster list is marked changed and the battler as still acting. If it has more actions and Sonic Dive has not ended its turn, it stays mid-turn and the next pass runs the next one. Otherwise its gauge, unless stopped, starts again from empty (a full gauge to 1; any other one step on, unless one step from full), its advance wait and the counter's high byte are cleared, and it **steps back** (`StepBack`, a script the loop waits on).

**Mimic remembers** a party member's command when the command table marks it as copyable (`SaveForMimic` `:333-368`): X-Magic is remembered as the second spell; anything else is remembered as the last command, and clears the second spell. The targets remembered with it are `$3a30`, the targets the command's attacks were last aimed at: every command starts with none (`ExecCmd` `:3093`, `InitGfxScript` `:6346`) and each attack's aiming sets them unless its targets are drawn at random (`_c23865` `:9068-9081`, from `FightAttack` `:3454`, `CalcAttackEffect` `:8160` and Runic `:8493`). A command that makes no attack — a spell an Imp cannot cast, which fizzles before its aiming — is remembered with no targets. A monster's command is never remembered.

### Starting the advance wait

`_c22188` (`:5731-5790`). A held battler is marked to go back in line and stops. Otherwise it will skip the advance wait for its next action once it is ready, and its turn is set up (`QueueAction` `:488-568`): an unset wait becomes 0; Def, Runic and Retort end; a monster with nothing chosen gets an AI turn (with no wait added); a character's statuses-changed mark is cleared, a character with an AI script runs it, and a character with nothing chosen chooses on its own (`executor.chooseAutomaticAction`); otherwise every action it has waiting adds its command's wait and is aimed again.

If its first action is a command: a **Jump** (by a battler that may act after jumping) is remembered for Mimic when a party member makes it, and the battler is marked away and hidden; a monster's other commands show nothing; every party member's command, and every Jump, plays the **ready stance** (`ReadyStance` — stepping forward, or the leap), a script the loop waits on. A stance is aimed at its command's targets, except a Jump's: `UpdateCharGfxBuf` (`:5773`, `:15259-15275`) leaves Y at `$FE`, so `:5779` reads the targets of action slot 127, the top place, whatever action holds or last held it ([`docs/Bugs.md`](../Bugs.md)).

### The top action slot

Every action waits in one table of 128 slots: `AddToQueue` (`:12815-12826`) hands out the highest free slot, so an action takes slot 127 exactly when no waiting action holds it, through any of the four places that add one — a normal action (`CreateNormalAction` `:12932`), an interrupting action (`:12887`), a counterattack (`:12914`) and Palidor's jump (`TargetEffect_13` `:9217`). A slot is freed when its action is taken off (`:252`, `:480`, `:5720`, `:12434`), and its targets stay. The slot's targets are written when its action is made (`CreateAction` `:12960-12961`), by Palidor's zero (`:9229`), by Mimic's copies (`:307`, `:314`) and by a turn's chosen actions aimed again (`:526`). The port keeps slot 127 alone (`BattleState::topActionSlot`): which action holds it, by its list and place, and the targets it holds, kept in `actions.cpp` by every add and removal. A start fills none of the slots' targets (`InitBattle` `:6063-6067` fills `$2000-$341F`; `InitRAM` `:6317-6333` writes `$3ED4-$3F43`), so until the first action's store the top slot holds what the cell held before the battle — the field's leaving at a battle's start (`BattleStart::topSlotTargetsAtEntry`), the stage before's last targets at a later stage of the final battle — and nothing of the battle reads it before that store.

What a slot holds is what its maker stored: its command and attack (`storedWord()`) and its targets (`storedTargets()`):

| Action | Command, attack | Party's byte | Monsters' byte |
|---|---|---|---|
| A command | its command and attack | its targets | its targets |
| A Revert among the counterattacks (a morph running out, `:2827-2829`) | Revert, the attack being made | — | — |
| A stage start's Jump (`:6175-6176`) | Jump, the attack being made | its targets | its targets |
| An AI's turn or counterattack | `$1F`, the attack being made | the battler it answers | the battler it answers |
| A spell with no caster | `$26`, twice the target's index | the spell | — |
| Status timers running out | `$29`, twice the battler's index | which ran out | — |
| Seize's drain | `$2D`, 0 | the battler held | the battler held |
| Showing or hiding monsters | `$24`, how they are shown | the mode | the monsters |
| A monster animation | `$2B`, the animation | the pan, or the monsters | the sound, or 0 |
| A formation change, a switch | `$20`, `$2F`; the step's second byte | the step's third byte | its fourth |
| A dialog | `$21`, the step's second byte | the dialog's high byte | the next step's first byte |
| A variable change, an effect | `$2E`, `$30`; the step's second byte | the step's third byte | the next step's first byte |
| Damage over time | `$22`, the status bit that set it off | — | — |
| The party's escape | `$2A`; the member's offset, or the job's own, `$0A` | — | — |
| A pose reset | `$2C`, twice the character's index | — | — |
| A story event | `$23`, the event | — | — |
| A battle message | `$25`, the message | — | — |
| Scan | `$27`, twice the target's index | — | — |

A dash is the byte of the targets being made (below) as the maker found it, which the action stores as its own: the port's action carries it (`targetsStored`, or `monstersByteStored` for the two that write the party's byte). A script's actions store the step's bytes because `GetNextAICmd` (`:4255-4265`) reads every step four bytes wide whatever its size, and dialog (`$F3`), a variable (`$F8`) and an effect (`$FB`) are three bytes long (`AICmdSizeTbl` `:4999-5000`): their actions carry the next step's first byte (`nextStepByte`).

**The targets being made** (`$B8-$B9`; `BattleState::targetsBeingMade`, the party's byte and the monsters' byte) are what the battle last aimed with, which `CreateAction` stores as a new action's targets (`:12960-12961`). They are written by:

- every action made, with what its maker wrote there before the store (`storedTargets()`); a maker that writes nothing leaves them, and its action stores them as they stand;
- an action about to run, which loads the targets it stores (`InitPlayerAction` `:390-393`), and a command aimed again there, which loads its new ones (`:400-407`, `:410-420`);
- the start: the slots the setup seats as the party's byte (`InitParty` `:7720-7830`) over the monsters' byte as the start finds it — the byte the field left (`BattleStart::targetsMonstersByteAtEntry`), or at a later stage of the final battle the stage before's leaving, since nothing from a stage's last wait to the next `InitBattle`'s checks writes it (`BattleEnd_06` `:12209-12234`, `RestartBattle` `:63-64`, `InitBattle` `:6053-6133`) — which the opening message and the pose resets the start's checks make (`RemoveAllActions` `:1599-1600`) store, then cleared (`InitBattle` `:6164-6165`);
- a turn's setup, which starts clear (`QueueAction` `:489-490`), and the aim, which leaves the command's targets as aimed, a command past the menu's included (`CalcCmdDelay` `:640-644`);
- a ready stance, which loads what it faces (`:5779-5780`);
- the status timers, on every tick that reaches them (above);
- a monster's script choosing targets, which leaves the battlers it named, none included (`CheckAITarget` `:5318-5398`), and the counterattack check, which leaves the battler answered or none (`CheckRetal` `:12532-12543`);
- an attack, whose live targets they are: written as it is aimed (`ExecSelfAttack` `:8007`; `ChooseTarget` and the routines it runs, `:14543-14832`, from `CalcAttackEffect` `:8152` and `CalcReflectDmg` `:8411`), where a bodyguard steps in (`SetCoverTarget` `:2905`), where Runic draws the spell in (`RunicEffect` `:8497`), where the old targets are put back (`_setupoldtarget` `:9075`) and where an effect picks a target of its own (`TargetEffect_35` `:9934`; `AttackerEffect_19` `:10410-10414`, `_33` `:10500-10501`, `_44` `:10828-10829`, `_30` `:10897`), so an action made inside the attack stores the targets as they stand — Scan's report (`TargetEffect_10` `:9700-9706`) the one target the aim picked; cleared for an attack that hits no one and for the AI's queued command (`ExecAttack` `:8059-8065`, `:8070-8076`), then its final targets (`:8106-8107`); a spell that fizzles leaves for its pose reset first (`:8077-8093`), with the clear standing;
- the bodies that read them: the status timers' action shifts the party's byte out as it reads it (`Cmd_29` `:13343-13355`), showing or hiding monsters keeps only the monster slots loaded (`Cmd_24` `:13068`), and a variable change drops the bits it reads (`Cmd_2e` `:5053-5058`).

A Jump's ready stance during the opening faces the message's word while the message holds the top place, so the byte the field left reaches the jumper's facing ([`docs/Bugs.md`](../Bugs.md)).

**The attack being made** (`$3A7A-$3A7B`; `BattleState::commandBeingMade` and `attackBeingMade`) is the command and attack of the action last made or aimed, which `CreateAction` copies into the new action's slot (`:12958-12959`). `CalcCmdDelay` writes both before anything else (`:617-619`), and every maker writes both before it adds its action: the AI's commands (`:4510-4514`, `:4528-4531`, `:4542-4545`), Retort, the Interceptor and a Black Belt (`:12579-12613`), a party member's chosen command (`FixPlayerCmd` `:12672-12674`), an interrupting action (`:12885-12886`), damage over time and Seize's drain (`:15015-15026`). The port's `addAction()`, `addCounterAction()` and `addImmediateAction()` write what `storedWord()` gives for the action added; Palidor's jump and Mimic's rewrite in place write neither (`:9217-9231`, `:305`, `:312`). Four makers write the command alone, so their action stores the attack the battle last made: a monster with nothing chosen (`QueueAction` `:504-505`), a counterattack script's turn (`CheckRetal` `:12561-12562`), a fighter still in the air as a final-battle stage starts (`InitBattle` `:6175-6176`) and a morph running out (`DecMorphCounter` `:2827-2828`). The battle's start and every later stage of the final battle write both 0 (`InitBattle` `:6056-6060`, run at each by `RestartBattle` `:63-64`), so a stage start's Jump stores what that stage's start made before it: the spell a near-fatal member's relic casts (`AfterAction2` `:6132`, `NearFatalEffect` `:1619-1653`; `$26`, twice the member's index), or 0, since the final battle's formations allow no battle type but the front and no preemptive strike (`$2F48`, `$2F4B` bit 2), and so no opening message. The byte reaches the action's slot, the attack byte of its script command and, through `$3A7B`, the next command-only maker's action, and nothing on screen: a Revert's animation plays the same whatever the byte (`CmdAnim_04` `btlgfx/btlgfx_main.asm:27862-27865`) ([`docs/Bugs.md`](../Bugs.md)).

### Counterattacks

`ExecRetal` (`:12410-12462`). A counterattack is marked as running. While the battler has counterattacks waiting, the first is prepared and taken off; an AI turn runs the counter AI (`executor.runCounterAi`) and goes round again. A party member's command runs only if it has not left the battle and, fighting for the party, the monsters are not all gone and it is not held; one fighting for the other side always runs it. Afterwards: with more counterattacks waiting it stays countering; otherwise, unless the battler whose turn it was is still acting, it steps back.

**Who answers a command** (`CheckRetal` `:12525-12614`), checked after every command for each present battler, slot 9 first, while the command has not disabled counters:

1. A battler hit by another (not itself) is marked as attacked this pass and will answer the attacker.
2. Unless it died this action and may answer from its AI, nothing answers during a counterattack or with no one to answer.
3. A battler with a counter AI script and no counterattack waiting adds an AI turn to its counterattack list.
4. Otherwise only a party member can answer, and only when the last attack was **physical**: bit 0 of `$11a2` (`:12565-12569`), `BattleState::lastAttackPhysical`. The attack's record sets it whenever an action loads one (`InitTarget` `:6452-6480`, the port's `initTargeting()`); an action that loads none — the pose reset, a battle message, Scan, a story event — leaves it, so the check reads the attack before. Queuing a command below `$1E` loads its record as well: `CalcCmdDelay` runs `InitTarget` for it before it looks at the targets (`:621-622`, `:637`, `:640-642`) — an automatic command (`:546-568`), a monster's own choice (`:1053-1054`), an AI's attack (`:4441-4442`) and, in turn, each action already waiting for the battler, the last one's record left (`:517-533`); the port's `CommandExecutor::aim()`. An item used as itself loads none (`InitTarget_01` `:6525-6527`). The byte is also spell-list and equipment scratch: the start fills it with `$FF` as it builds the spell lists (`InitSpellList` `:14055-14059`), then each party member's equipment refresh (`UpdateEquip` `:2334-2339`), at the start for party slot 3 down to 0 (`InitChars` `:6204-6221`) and after an equipment change (`UpdateCharProp` `:5621-5624`), leaves the member's stamina there. So the flag starts set when no member is refreshed, and otherwise reads whether the last refreshed member's stamina is odd until an attack loads its record. The same refresh leaves the last refreshed member's shield-hand hit rate where the last attack's level is kept (`$11af`, step 9 below), and the weapon-hand hit rate where its attack stat is kept (`$11ae`). **Retort** answers with Bushido's Retort; then, only against a monster: guarded by **Interceptor**, one random entry decides — odd: Interceptor answers, with Wild Fang if bit 1 is set and Takedown if not, both under the Magic command; and a **Black Belt** wearer the action allows, when the next entry is below **192** (three times in four) and it is not dead, petrified, in Magitek armor, a zombie, asleep, confused, dancing, stopped, frozen, chanting or hidden, answers with Fight.

### After every command

`ExecCmd` (`:3089-3129`), in this order:

1. The action's report is reset: counters enabled, no Interceptor guard, no Black Belt allowed, the targets it hit = its targets. The last attack's physical flag is not reset (above).
2. The command runs (`executor.execute`).
3. **The fallen** (`AfterAction1`), for each present battler not just joining, slot 9 first: control links are checked; a dead or zombie battler's HP is 0; a dead, petrified or zombie battler is marked fallen if it is a monster, releases its links, and ends Quick if it was the Quick target; a dead **Banon** sets the end-of-battle event; a dead battler away from the field (jumping, carried off, held in Seize) survives until it lands and is air-anchored; a dead zombie stays alive; a dead battler with **Reraise** loses it, stops standing, and gets Life (`SpellWithoutCaster`, interrupting the line). Then control links marked for release are released.
4. **Who answers** (above).
5. A fallen monster leaves the field at once if it is hidden, a piranha, or has no counterattack waiting; one with a counterattack still to make stays standing until it has made it (`CheckDeadMonsters`).
6. **The script plays**; the loop waits.
7. **Who is still fighting** (`refreshAliveSets()`, `UpdateDead`): from presence, the joining and leaving marks, Dead/Petrify/Zombie and the fallen mark; a party member fighting for the other side counts as an enemy. Ally count = party members alive; enemy count = monsters alive plus party members fighting for the other side.
8. **Battlers joining** the field become present, standing, and lose Dead, Petrify, Imp, Zombie and Hide; a monster with first strike stops its gauge full, its advance-wait counter's high byte at 255, and joins the advance-wait line.
9. **Settling** (`AfterAction2`), for each present battler, slot 9 first: its "hit, may answer" mark clears; a dead battler, or one whose action empties its gauge, has its menu, stopped and ready marks cleared and its gauge emptied, and its menu is canceled (below). Its pending updates run once each, in this order: carried off by Palidor (marked away, gauge stopped, out of the action line, may not act after jumping, an advance wait of 224); its castable spells; removing all its actions (and marking it to go back in line); a condemned count starts — with R = L + random(0 … L − 1), **81 − R while R is at most 60, and 20 above it**: 20 + (60 − R) with the subtraction's carry added in (`docs/Bugs.md`) — with L the level of the last attack made (`$11af`, `:1512-1525`, which keeps its value from one action to the next until an attack writes it; 20 for counts that start with the battle, `:6131`). A party member's equipment refresh writes it too: after an equipment change L is the hit rate of what the last refreshed member holds in the shield hand — a second weapon's, the empty hand's 200, or 0 (`UpdateEquip :2301-2304`, `CalcEquipEffect :2611-2641`; `docs/Bugs.md`); the condemned count stops; a party member's battle commands; its ATB rate; its menu after Morph. Then its menu may open (below); then whether it is held (below); a held battler loses Def; and the near-fatal relics may cast.
10. **Battlers leaving** the field are no longer present or standing, are hidden, release their links and end Quick if it was theirs.

**Its menu may open** (`CheckPlayerAction` `:1426-1463`), for party members other than Umaro, with no AI script, outside the colosseum: it takes menu input; the Quick target's gauge stops and its menu may open. Its menu is canceled if it is leaving, seized or charmed, or is dead, petrified, a zombie, asleep, confused, berserk, dancing, hidden or raging. Otherwise a battler whose menu may open and who has nothing chosen stops its gauge and opens its menu.

**Canceling the menu** (`CancelAction` `:1483-1506`): a battler not hidden, not a party member leaving, whose menu may open, loses that and joins the advance-wait line — it acts on its own; every battler stops taking menu input and leaves its menu; a party member's menu closes (`CloseBattleMenu`).

**Held** (`_countercheck` `:1383-1420`): held by both status and control while another battler has Quick; held by status when dead, petrified or stopped; otherwise held by control when held by a live Control link (`$32b9,x` with its top bit clear, `:1399-1400`; a link that is ending holds no one), asleep, frozen or seized; otherwise free, and a battler marked to go back in line with actions waiting rejoins the action line (when it was skipping its advance wait) or the advance-wait line.

## The battle's end

Checked every pass of the loop (`CheckBattleEnd`), in this order. Outside the final battle, an end-of-battle event ends the battle as that event says. A story countdown having run out ends it (`TimerExpired`). A hidden monster about to return keeps it going. Then:

- **No party member fighting:** everyone swallowed by Zone Eater → `EatenByZoneEater`; a party member having left (escaped, sneezed away) → `RanOutOfTime`; otherwise **lost**, with the "annihilated" message (41), or none in the colosseum.
- **Enemies left:** the battle goes on.
- **No enemies left:** in the final battle, a stage with a next stage ends with `FinalBattleNextStage` and that stage's formation. Then, if Gau is in the party and may appear, that chance is used up, and with the next entry below **160** (five times in eight) and either Gau having joined the party before (the battle switch for it, `:11936-11938`) or two or more allies, **Gau joins**: he is set to join the field, fighting for the other side, his battle event (27) interrupts the line, and the pass ends; the next pass drops the party's choices. Otherwise, if Shadow is in the party: with the next entry below **16**, a front attack, two or more allies, Shadow not dead, petrified or a zombie, not kept, and available, **Shadow leaves** (`ShadowLeaves :11990-12007`): he is no longer available (`$1ede` bit 3), his record leaves the party there and then — its whole party byte cleared (`RemoveChar :11879-11885`) and its esper none (`:11993-11996`) — he is no longer present, there is no victory fanfare (`$2f49` bit 1), his battle event (11) interrupts the line, and the pass ends. Otherwise the battle is **won**.

| End-of-battle event | Outcome |
|---|---|
| Ran out of time (also Warp, and every character sneezed away) | `BattleEnded{RanOutOfTime}` |
| Gau leapt | `BattleEnded{GauLeapt}` |
| Banon fell | `BattleLost` with message 54 |
| End now | `BattleEnded{EndNow}` |
| Rages learned | `BattleEnded{RagesLearned}` |
| The final battle's next stage | `BattleEnded{FinalBattleNextStage}` |

The final battle's stages are `kFinalBattleFormations`; each but the last leads to the next (`CheckFinalBattle`). Once a battle has an outcome, `stepBattle()` returns it and does nothing more.

## The party at the battle's start

The party's records (`game::Party`, the sixteen character records and the party's inventory and learned abilities) are copied into `BattleState::party` when a battle starts; the battle reads and changes that copy.

### Placing the party

`placeParty()` (`InitParty` `:7716-7919`) fills the four party slots one of three ways:

- **The current party.** Every character record whose party is the current one stands in its lined-up slot. The records are walked from the last to the first (`:7757-7774`), so when two claim one slot the lower record wins. **Gau may return from the Veldt** only when he has not been recruited, the formation's sixth monster slot is empty, and fewer than four characters are in the party (`:7775-7785`); otherwise `gauMayAppear` is cleared. When he may, the Veldt setup (`GAU_VELDT`) is staged in place of the formation's own.
- **A colosseum match** (`:7748-7756`): the chosen fighter stands alone in the first slot, the battle is a colosseum battle, and the fighter enters at full strength like a scripted setup's cast.
- **A stage of the final battle** (`:7721-7747`): the fighters still standing keep their slots, and each empty slot takes the next character from `finalBattleReserve`, which is used up.

**A scripted setup** (`CharAI`, `:7793-7844`) then places its cast. A setup that hides the party empties every slot first. Each cast member takes the slot of a party member who is that character and stands as an ordinary ally; failing that, the first empty slot; with none empty, it sits the battle out. It brings its flags (not in the party, fighting for the other side), its sprite unless it uses the character's own, and its AI script — script *n* of the setup is script 256 + *n*, and the character then takes its turns from it. The slots a setup filled are returned, and those characters enter at full strength.

**Seating** (`:7845-7917`), for each filled slot: a character in the party is present; one fighting for the other side acts as an enemy. Every record holding the character supplies the row, the record, the sprite (unless the setup named one) and the bits an item's equippable-by mask must share for them to hold it in battle: Terra to Umaro each have a bit of their own; for anyone else it is the fifth and sixth bytes of their name (`:7891-7908` — see `docs/Bugs.md`). With two records holding the same character, the lower record's values are the ones kept.

A character seated with **no record holding them** is still present (`inc $3aa0,x`, `:7853`), but the record loop finds no match (`GetCharID`, `:7868-7870`), so the slot's record offset keeps the start's `$FFFF` (`:6063-6067`, `:7910`). Everything the start loads through that offset comes from past the battle's own memory, at `$7F:15FF` and up: the HP, MP, statuses and level (`LoadCharProp` `:6602-6661`), what the equipment gives (`UpdateEquipBattle` `:6745-6828`), the hands (`InitInventory` `:13919-13929`), the commands (`InitCmdList` `:13701-13708`) and the esper (`ValidateSpellList` `:14217-14218`). After the opening those bytes are the first party member's sprite sheet's (below, "What the graphics program hands the battle program"): zeros and the actor byte of the sheet's tile 67, so the record holds level 0 and esper 0, and a win's rewards — the experience, the level check and the spells learned — go through it too (`docs/contracts/battle_rewards.md`). The slot's record index is the graphics byte the setup gives the character, and the equipment refresh and the party byte go through that index counted in records from the first (`UpdateEquip :2295-2310`, `RemoveChar :11879-11885`, `MiscAIEffect_03 :5213-5226`): for Kefka's graphics the inventory's item ids from slot 160, for Gestahl's from slot 197, and for none the record below the first. The port does the same: `seat()` gives the slot `RecordIndex::ofSetupGraphics()` and no record, its loads, write-back and rewards go through `BattleState::recordOf()` — the record past the records, `PastTheRecords::recordForNoRecord` — and its refresh and party byte through `RecordIndex::refreshRecordPlace()` and `membershipPlace()` (see `docs/Bugs.md`). A record gets its character only from the event command that gives a character its properties (`field/event.asm:1079`), so a setup's character has a record whenever the story has created them before the battle.

**The party block** the graphics program reads, 32 bytes per party slot from `$2EAE`, has four parts the battle program writes at every start, a final-battle stage's included. Through a record match (`InitParty :7868-7903`) it writes the graphics index (byte 0, `:7893`: the setup's when it names one, else the record's), the actor (byte 24, `:7895-7896`) and the record's six name bytes (bytes 1-6, `:7898-7903`); for every slot it writes the row (byte 23, `$20` for the back row, else 0, `:7594-7603`). A slot no record match reaches keeps the start's fill, `$FF` (`:6061-6067`), in the first three, so a seat no record holds has graphics index `$FF`: it has no HUD line and no sprite. `$2F2E`, after the blocks, is 0 for the command window's Window setting and the fill `$FF` for Short (`:6108-6110`). The row byte is the graphics program's own after that: the row the picture shows the member in, by which the sheets' load places it (`InitCharGfxMain btlgfx:8279-8334`). The graphics program turns a back row's byte to 1 as it loads the sheets (`btlgfx:8279-8284`) and toggles it as a Row command's animation walks the attacker (`CmdAnim_14 btlgfx:27184-27229`) and as R. Polarity's animation walks each party member the attack was aimed at (`AnimCmd_80_54 btlgfx:30661-30673`, a thread per target aimed at, `InitAnim btlgfx:25747-25767`; [battle_presentation.md](battle_presentation.md) § Where a party member stands). The battle program's row is `$3AA1` bit 5, which the Row command (`Cmd_14 :4064-4070`) and R. Polarity's effect on each target it hits (`TargetEffect_2b :9280-9285`) toggle; nothing in the battle program reads the byte again. The port holds the four as `Battler::graphics` (none for a seat no record holds), the record's name, `Battler::backRowShown` and `Battler::actor`, the battle program's row as `Battler::backRow`, and `$2F2E` as the configuration's command set; `applyBattleType()` writes `backRowShown` from `backRow` once the battle type has moved the rows, as `InitBattleType` writes the byte, at the start and at each later final-battle stage.

**The scene** (`scene_init btlgfx:41240-41459`) works out how the presentation shows the party, at the opening (`InitBattleGfx` → `_c10fe0 btlgfx:2201`) and again at each later stage of the final battle (`_c10076 btlgfx:157` → `_c10fe0`), from the setup in force (`$2F49` bit 7, `$2F4A`, § The formation): which slots are in the party as shown (`w7e6192`), which is shown as an enemy (`$2F47`), each slot's place (`w7e6246`, and byte 25 of the slot's block, 1 for a slot with a place, `:41296-41300`) and the background shown. With no setup in force every slot is in the party, none an enemy, none placed. A setup that hides the party characters takes its cast entries to the slots in order, entry *n* to slot *n*, an unused entry setting nothing (`:41427-41459`). Any other walks each entry in turn to the first slot whose block holds its actor, which only a record match writes (`InitParty :7868-7890`), so a seat no record holds is matched by no entry; the first unused entry ends the walk (`:41375-41377`). An entry that goes to a slot shows it as an enemy if the entry is one, the last such entry's slot standing, and out of the party if the entry is not in the party, and stands it on the entry's place — twice its x past the angle's base, twice its y — unless the entry gives none and the slot has a place already (`_c2be6e btlgfx:41387-41411`, `:41430-41452`). A slot whose block holds Kefka's last form is out of the party, setup or none (`:41314-41320`). The HUD's party lines read the same two masks, and their hiding reads the setup byte with no test of the bit that turns the setup on (`InitCharMenuOrder btlgfx:2115-2126`; [battle_presentation.md](battle_presentation.md#which-party-slot-each-line-shows)). A formation change runs no scene setup (`GfxCmd_12 btlgfx:22118-22167`), so the scene stays as the last start left it while the setup in force becomes the new formation's, and no routine of the battle program writes the scene's cells. The port keeps the scene whole in `BattleState` — `slotsShownInTheParty`, `slotShownAsAnEnemy`, `castPlaces`, `partyLinesHidden` and `backgroundShown` — worked out by `showTheParty()` through `matchTheCast()` at the start and at each later stage, and left as it is by `changeFormation()`.

### Equipment into battle stats

`deriveEquipment()` (`UpdateEquip` `:2289-2389`) starts from the character's battle properties — battle power in both hands, defense, magic defense, evade and magic block — and the record's vigor, speed, stamina and magic power. The run factor is 5 down to 2 for a run-factor trait of 0 to 3 (`:2328-2332`).

Each of the six slots is then added, **relic 2 first and the weapon last** (`:2342-2348`). For every item (`CalcEquipEffect` `:2480-2646`): its protections, the statuses it keeps on its wearer and its relic effects are gathered; its four stat boosts (−7 to +7) and its evade and magic-block boosts (`EquipEvadeTbl`) are added. **Gear worn the wrong way round for an Imp** — imp gear on someone who is not an Imp, or any other gear on an Imp — **counts as power 1** (`:2533-2545`).

- A **weapon** (the empty slot is typed a weapon) in the weapon or shield slot sets that hand: its element, power added to the hand's battle power (capped at 255), hit rate, spell and weapon flags. In any other slot it adds nothing. A bare hand is the empty item: **power 10, hit rate 200**.
- **Anything else** adds its power to defense and its magic defense to magic defense (each capped at 255), and its elements and the statuses it inflicts on its wearer.
- An item that **raises magic damage** gives the single effect; a second one gives the double (`:2576-2582`; in the shipped data the Earrings and the Hero Ring).
- The weapon and shield slots' block effects are kept per hand, and a block graphic is noted for physical and for magic blocks.

An item's grant of the third status byte's first bit is Float, which the battle keeps among the fourth byte's statuses (`:6648-6659`).

**The field's equipment effects** (`$11DF`) are the field's sum of the relics' field effects, which the battle carries in as the field left it. Every item summed ORs its field effects into it (`CalcEquipEffect :2487-2488`), and nothing in the battle clears it — `UpdateEquip` clears `$11A0-$11DE` and stops below it (`:2302-2304`) — so the start ORs in every seated member's, a cast member out of the party and Gau coming back from the Veldt included, and so does every later refresh, a seat no record holds adding the items its record place names. The port carries it as `BattleStart::fieldEquipmentEffects`, ORs it in `deriveEquipment()` (`BattleState::fieldEquipmentEffects`) and hands it back.

After the items: **HP and MP boosts** — +50% before +25% before +12.5% (`CheckHPBoost`); every stat and the evade and magic-block ratings are clamped to 0-255 (`:2363-2373`); the hands are settled (`UpdateEquipTbl`); a **Hyper Wrist** adds half the vigor again (`:2376-2383`).

| Weapon slot | Shield slot | Attacks with | Two-handed grip |
|---|---|---|---|
| weapon | weapon | both (two weapons) | lost |
| weapon | shield | weapon slot | lost |
| weapon | bare | weapon slot | kept |
| bare | weapon | shield slot | kept |
| bare | shield | weapon slot | lost |
| bare | bare | weapon slot | lost |
| shield | weapon | shield slot | lost |
| shield | bare | shield slot | lost |
| shield | shield | both keep the character's battle power | kept |

"Attacks with" names the hand that keeps its battle power; the other's is 0.

### Stats into the battler

`applyDerivedStats()` (`UpdateEquipBattle` `:6733-6834`):

- A **Moogle Suit** draws its wearer as Mog.
- A **Genji Glove** lets the battle's Item menu give the wearer two weapons. Its effect stays among the relic effects only while the wearer does not hold two weapons (`:2749-2772`).
- **Vigor is twice the character's**, capped at 255. A Hyper Wrist takes the character's vigor past 255 only from 171, and the most a character can reach is 128 (the level-up cap, `:15936-15939`) plus 7 from each of six items, so the cap is never passed.
- **Evade and magic block** are stored as the hit check reads them: 255 for a rating of 0, 256 − 2 × the rating below 128, and 1 for 128 or more (`InvertEvade`).
- Relic effects; undead from a Relic Ring; every party member counts as human; the party's second relic effects are gathered and never taken away.
- Without a **Gauntlet** neither hand keeps the two-handed grip (`:6802-6806`).
- The first sixteen statuses can be put on the battler unless its equipment protects against them. Protection against **Dead** becomes protection against instant death instead, and Dead itself can still be put on; a battler that **nullifies poison** cannot be poisoned (`FixImmuneStatus`).
- A **Merit Award** lets the wearer hold heavy items (`:6830-6832`).

### HP, MP and statuses

`loadPartyMember()` (`LoadCharProp` `:6602-6663`): HP and MP are the record's; the maximums are the record's raised by the boosts — an eighth, a quarter or a half more, rounding down — and capped at **9999** and **999**. A character a setup brought in is **healed to full**, and their record keeps only Blind, Poison, Magitek and Imp of its first eight statuses (`:6622-6631`). The battle starts the battler with the record's first eight statuses, Interceptor and Float from the record, and the equipment's statuses. A record in **Magitek armor** leaves Mimic with Magitek's Fire Beam. Equipment that keeps **Condemned** on its wearer cancels the stop of the condemned count the battle's start leaves pending.

### Battle commands

`buildCommandList()` (`InitCmdList` `:13697-13807`), from the record's four commands:

1. In **Magitek armor**, or where **only magic** works (Fanatics' Tower), every command but Item, Mimic and Magic goes; Fight (and Gau's Rage) becomes Magitek. Where only magic works, Magitek then becomes Magic and Magic goes.
2. **Relic swaps** (`RelicCmdTbl1/2`): Fight → Jump, Magic → X-Magic, Sketch → Control, Slot → GP Rain, Steal → Capture.
3. **Commands with conditions:** Morph goes unless the story allows it, and with a permanent morph the character starts morphed, the Morph supply is filled and the command goes; Leap goes off the Veldt; Dance goes with no dance known; Magic and X-Magic go with no spell and no esper.
4. Each row keeps the command, shown usable, and its targeting. A row whose command goes is `NONE`, not usable, with no targeting (`:13786-13793`, `kMenuRowRemoved`), and a byte with bit 7 stays in the row; the row of a slot no one sits in is never built and keeps the start's fill, every byte `$FF` (`:6061-6067`; `MenuCommand`'s default, `kTargetingFilled`), which the refresh leaves as it is (`UpdateCmdList :13581-13611`).
5. A party member with no Magic, X-Magic or Lore has **no MP** (`:13797-13803`).

**Which command properties a reader reads.** The cartridge holds thirty-two rows of command properties, and a reader whose command byte can pass them reads on past them. Such a reader reads the cartridge's own rows (`BattleState::commandProperties`, the cartridge's table and the bytes after it read in place): the command list's rows read any byte under 128 (`InitCmdList :13701-13711`), and so does the menu's Imp check (`UpdateCmdList :13590-13597`). A reader the cartridge bounds under the table reads the compiled rows, which hold the table as the cartridge does: an attack's targeting is read only for one of the menu's thirty commands (`InitTarget :6460-6461` returns for `$1E` and up before the table is read; `initTargeting()`). A summon reads the attack table the same way: its row, the esper's number plus `$36`, stays inside the compiled table's 256 rows.

### Spell lists

`buildSpellLists()` (`InitSpellList` `:14049-14200`): the spells any party member among the first twelve characters has learned are laid out by the **spell-order setting** — black, effect and white magic each moved by their own offset (`BlackMagicOrderTbl`, `EffectMagicOrderTbl`, `WhiteMagicOrderTbl`) — then closed up **three at a time**: a group of three places with none known is left out. The offsets are read from the spell-order run, the three six-byte tables and the address after them (`:14342-14354`, `BattleState::magicOrderRun`), at byte 6 × band + the setting (`$1D54 & 7`, `:14101-14121`), and each spell's place is its number plus that byte, kept to a byte. A setting of 6 or 7, which the config menu never offers, reads the next table's first or second byte — and white magic the address's bytes — so most spells land past the list's fifty-four places: the compaction reads places 0-53 alone (`:14147`), and each spell past them is written at `$11A0` plus its place (`:14118-14120`). The places reached are `$11E3-$11EB` (white at 6: the byte after the battle background, the field's battle flags and the seven bytes after them), `$1224-$122C` (white at 7) and `$128B-$129F` (effect at 6 or 7, black at 7, black's number standing where both are known) — the last two inside the field's direct page, which `ExecBattle` keeps at `$1200` while the battle runs (`field/battle.asm:69`, `:85`). The port lays every known spell at its place over the 256, keeps the list's fifty-four, and writes the rest into `BattleState::byteAfterTheBackground`, `fieldFlags`, `bytesAfterTheFieldFlags` and `fieldDirectPage`, which `BattleResult` hands back (`docs/Bugs.md`). Lores have places of their own after the spells, Condemned first. Every party member gets the list with each spell's targeting and MP cost; **Step Mine** costs one MP per half hour of the play time **recorded at the last save** (`:14187-14192`, which reads the save's copy of the time).

`loadSpellList()` (`ValidateSpellList` `:14206-14295`): the equipped esper becomes the list's summon. The first twelve characters keep the spells they have learned themselves and every lore; Gogo keeps everything; anyone else keeps nothing. Each kept entry's cost is the member's own (`CalcMPCost`): a **Gold Hairpin** halves it rounding up, an **Economizer** makes it 1. The spells kept, not counting lores, are the member's spell count.

`refreshCastableSpells()` (`UpdateEnabledMagic` `:14362-14420`): an entry is castable when its cost is below the member's MP plus one, at most 255; an **Imp** can cast only Imp; an esper already summoned this battle cannot be summoned again. It runs whenever an action leaves it pending.

**What a party member's spell costs** (`GetMPCost` `:12970-13013`): its entry's cost; a summon costs the list's summon; a spell not in the list costs nothing. Every esper's place in the list is its first entry, the equipped esper's (`InitSpellList :14052-14054`), and a member with no esper keeps that entry as the start's fill (`ValidateSpellList :14217-14220`): a summon costs it 255.

### Status immunity

`refreshStatusImmunity()` (`UpdateImmuneStatus` `:6386-6433`): Float can no longer be put on a battler whose equipment keeps Float on, nor Morph with a permanent morph, nor any of Silence, Berserk, Confuse, Sap, Regen, Slow, Haste, Shell, Protect and Reflect that its equipment keeps on it. Then **Regen and Sap**, and **Slow and Haste**, can each be put on only if both can. Nothing here makes a status possible again.

### The battle inventory

`loadBattleInventory()` (`InitInventory` `:13911-13956`): the party's 256 inventory slots, then what each party member holds in each hand (quantity 1). `battleItem()` (`LoadItemProp` `:13981-14037`) gives each item its targeting, whether it can be used in battle and thrown, whether it is a tool, a weapon or a shield (`ItemTypeMaskTbl`), and — for weapons, shields and consumables — which party slots' members can hold it: those whose equippable-by bits it shares. The tools the inventory holds are noted.

Each item's record is five bytes: the item, its flags, its targeting, the quantity and a fifth byte for the hand check (`handCheckByte()`). The fifth byte starts as `$FF` (`:13989-13994`), and stays so for no item and for an item whose type makes no hand check — a tool, armor, a helmet, a relic (`ItemTypeMaskTbl :14042-14043` with `:14011-14020`); for a weapon, a shield or a consumable item it is one bit per party slot that cannot hold it, under four zero bits (`:14021-14033`). A hand whose weapon broke keeps the weapon's (`AttackerEffect_0e :10210-10218`). The flags' low three bits are set by no record and read by no routine.

A record made for no item is `FF 80 <targeting> <quantity> FF`: `LoadItemProp` returns before the targeting (`:13993-13994`), so `$2E74` keeps what the item loaded before it wrote (`:13999-14000`), the start's fill `$FF` before any (`:6063-6067`). The records are made in one order — each shield hand from the fourth party slot down (`:13917-13925`), each weapon hand (`:13926-13934`), then the inventory from slot 255 down (`:13935-13941`) — with `$2E75` 1 for a hand (`:13915`) and the slot's quantity for the inventory (`:13936-13937`). The battle program reads of these records a hand's item at the refresh (`:5610`, `:5612`), the weapon hand at the Ogre Nix break (`:10212-10218`) and the item and quantity at the write-back (`:12126-12131`); the targeting and the fifth byte are the graphics program's, which the Item menu carries with each record it moves. `BattleItem` keeps every byte (`handCheckMade` for the fifth), and `loadBattleInventory()` lays them once.

The Item menu's writes to the records (`battle/item_menu_writes.h`, `tests/test_item_menu_writes.cpp`), all in the graphics program:

- **A use.** An Item (`$01`) or Throw (`$08`) record written, the first place from 0 whose item byte matches the record's — `$FF` matching an empty place — loses one, or, below 2, is written `FF 80 00 00 00` (`btlgfx:17361-17381`, `useAnItemFromTheList()`).
- **A hand traded with a place** (`hand_r2item`, `hand_l2item` `btlgfx:21621-21785` with the list item chosen first; `@8b4d`, `@8c02` `btlgfx:21092-21237` with the hand first): the hand takes the place's bytes 0, 1, 2 and 4 and quantity 1; the place loses one or, below 2, is written `FF 80 00 00 00`; the old record goes on the first place holding its item, one more unless 99 or more (`cmp #$63; bcs`), or, its item held nowhere — `$FF` counting as held nowhere (`FindInventoryItem btlgfx:21243-21256`) — whole into the first empty place (`CheckInventoryFull btlgfx:21262-21273`). With no empty place the hand-first routines drop it (`bcs`, `btlgfx:21142`, `:21215`) and the item-first ones write it over the first party slot's weapon hand (`btlgfx:21687-21694`, `:21772-21779`; [`docs/Bugs.md`](../Bugs.md)). The check before it, `check_equip` (`btlgfx:20916-20950`), sets the slot's flag (`theItemMenuLetsItIn()`, `tradeAHandForAListPlace()`).
- **The same item chosen for the hand holding it.** Hand first: the hand is written `FF 80 00 00 00` and the place gains one (`btlgfx:21103-21114`, `:21176-21187`). List item first: nothing is written (`btlgfx:21625-21628`, `:21710-21713`).
- **The two hands swapped** whole, the flag set (`SelectEquipItem btlgfx:21496-21545`, `swapTheHands()`), and **two places swapped** whole, no flag (`btlgfx:21036-21061`, the same place twice nothing, `swapTwoListPlaces()`).

### Known skills

`loadKnownSkills()` (`InitSkills` `:14473-14513`): how many swdtechs and blitzes the party knows, which dances, and the rages known **among the first 255**, in order. The number of lores known is counted with the spell lists.

### Equipment changed mid-battle

Each party slot has an equipment-change flag, one byte (`BattleState::equipmentChangeFlags`, `$2F30-$2F33`). At the start of every loop step `applyEquipmentChanges()` (`UpdateCharProp` `:5597-5631`) walks the slots from the fourth to the first. For each whose flag is not zero it zeroes the flag, writes the hands into the member's record, copies their first eight statuses into it, works out their stats again (above), asks for their battle commands to be refreshed, and works out their status immunity again.

Three things ask for it:

- The battle's Item menu sets the slot's flag to 1 (`btlgfx:20947`, `:21435`, `:21543`): a trade or a hand swap, and A pressed on a hand with nothing changed; an item used and two places swapped set none.
- Imp going on or coming off, and Rage coming off, add one to the flag (`RemoveStatus_18` `:11423-11432`, which `SetStatus_05` and `RemoveStatus_05` fall into, `:11413-11417`). The status handlers run inside `UpdateStatus`, whose accumulator is sixteen bits wide (`:11034-11035`), so the flag and the byte above it are added to as one number (`statusChangeAsksForEquipmentRefresh()`): a flag at `$FF` goes to 0 and carries one into the next slot's flag, or, from the fourth slot, into the windows' wallpaper at `$2F34` (`BattleState::menuWindowDesign`).
- An Ogre Nix breaking adds one to the wielder's flag alone: its handler runs with an eight-bit accumulator (`AttackerEffect_0e` `:10177-10199`; `brokenWeaponAsksForEquipmentRefresh()`).

In a fight the flags are 0 or small and nothing carries. The opening zeroes all four (`btlgfx:2488-2490`); a final-battle stage after the first does not, so each starts at the `$FF` `InitBattle`'s fill leaves (`:6061-6067`, `kEquipmentChangeFlagFilled`). The stage's statuses are put on again from the records (`LoadCharProp` `:6640-6641`, `UpdateStatus` `:6128`), and a member in Imp takes `SetStatus_05` over that `$FF`: its flag goes to 0 and carries into the next slot's, which goes to 0 too. At the stage's first step neither member is refreshed, and every other seated member is. `UpdateStatus` walks the battlers from the last (`:11036`), so two members in Imp in slots 2 and 3 leave `$FF $FF $00 $01`: slot 3 is refreshed and slot 2 is not ([`docs/Bugs.md`](../Bugs.md)). A carry out of the fourth slot reaches nothing: the stage's graphics init lays the configuration's wallpaper over `$2F34` (`_c10fe0` `btlgfx:2193-2195`, run from `_c10076` `btlgfx:155-157`) before either of its readers runs (`GetWindowGfxPtr` `btlgfx:8843-8848`, `LoadMenuGfx` `btlgfx:8901-8906`), and the port's start lays `menuWindowDesign` from `BattleConfig::wallpaper` after its statuses are put on.

An empty slot at such a stage keeps its `$FF` too, and the refresh does not ask whether anyone is in the slot. It reads the slot's record offset, the fill's `$FFFF` (`:5615`), so its three stores of the hands and the first status byte land in bank `$7F`; `UpdateEquip` masks the slot's `$FF` and then pulls the unmasked byte back (`:2295-2300`), so it sums the thirty-seven bytes below the first character record, `$15DB-$15FF` (`:2305-2348`). They are the top of the field program's stack (`field/reset.asm:17-18`): the field's call into the battle and the battle's own calls keep their return addresses and saved flags there (`field/reset.asm:124-128`, `field/battle.asm:77-80`; `BattleMain` `:55-61`, `BattleLoop` `:74`, `UpdateCharProp` `:5623`). The shield and helmet are item 0, the armor the item the field's saved flags number, and the relics items 21 and 1. The stats are bytes of two return addresses and the battle's saved flags, the first status byte a return address's low byte, and the actor, at `$15DB`, the byte last left there: the high byte of the direct page the frame interrupt saves as it breaks into the loop's frame wait (`BattleNMI` `btlgfx:1636`; the wait `:72-73`, `WaitVblank` `btlgfx:3566-3570`, at a stack pointer of `$15E7`), 0, the battle running on direct page 0, unless the graphics program's frame work after the wait, which runs from `$15E9` with the look step first and the clock last (`BtlGfx_01` `btlgfx:396-406`), pushes fifteen bytes deep and writes it again, the last writer standing: the clock's intake (`GetPlayerAction` `:12620`, from `:2671`) leaves the command taken in (`GetBitPtr` `:13475-13476`) or, for Magic, Lore, Summon and X-Magic, the high byte of the slot offset, 0 (`GetMPCost` `:12978-12991`; a command priced under Mimic's mark returns first, `:12975-12977`); a party member's run roll `$75` (`CheckRunAway` `:15133-15134`, `RandA` `:12391-12399`); a damage-over-time action its battler's slot offset (`GetMPCost` `:12972`); a gauge filling that opens a member's menu `$02` (`_c211ef` `:2785-2806`, `btlgfx:513`); and a look's sheet load the data bank, `$7E` (`LoadCharGfx` `btlgfx:8531`), which a menu opening on the same frame covers. The Morph timer's Revert and the run-away action stop above the cell (`:2829`, `:15094`). At a later stage's first step the interrupt's byte stands: the stage's start runs `CheckPlayerAction` for every character (`:6132`) and clears `$B1` (`:6072`), and the stage's script runs the clock and the look step on the scroll's end, the monsters' entry and its four closing frames (`btlgfx:22093`, `:22104`, `:22413-22418`), all before the loop's first wait. The actor picks the character properties row the refresh takes the slot's battle power, defense, magic defense, evade, magic block and run factor from. With the index wrapped to `$FFFF` the weapon is read from `$7F:15FA`, a byte of the first party member's sprite sheet once the battle has opened (below, "What the graphics program hands the battle program"), and the two boost bytes are written at `$7F:15EB` and `$7F:15E7`, since absolute indexed addressing carries the index into the bank (`:2343-2362`). `UpdateEquipBattle`, `FixImmuneStatus`, `UpdateImmuneStatus` and `UpdateCmdList` then write the empty slot's stat, equipment and immunity cells, its command rows and the party's relic byte from those sums (`:6733-6834`, `:6359-6433`, `:13560-13617`). The slot's command rows stay the start's fill, which `UpdateCmdList` leaves for a slot with no character (`:13581-13611`), and its Genji Glove byte is written (`UpdateEquipBattle` `:6749-6751`); its menu is marked to be drawn again (`tsb $3a58`, `:13568-13569`). Where the empty slot is the last the refresh takes, its sums also stand in `$11A0-$11DE`: the last attack's level at `$11AF` is item 0's hit rate, 180, its stat at `$11AE` the hit rate of the item the byte at `$7F:15FA` names, and its physical bit at `$11A2` the low bit of the stamina sum, until the next refresh or action writes them; a Possess made as the stage's first action, which sets up no attack (`Cmd_1c :3847-3854`), is made with them. The port does the same: `applyEquipmentChanges()` stores the slot's hands and first status byte into the record past the party's records and works the slot out through the record below the first as a loop step leaves it (`recordBelowTheFirstAtALoopStep()`: the field's frame and the battle's calls from the cartridge's call sites, the actor `BattleState::actorLeftBelowTheRecords` — the presentation's hand, `kActorASheetLoadLeaves` on a frame its look refresh loads a sheet, with the tick's own writers over it (`actorTheIntakeLeaves()`, `actorTheRunRollLeaves()`, `actorADamageOverTimeActionLeaves()`, `actorAMenuOpeningLeaves()`) — or the interrupt's, `kActorTheInterruptLeaves`, when nothing wrote it, the weapon and the maxima's high bytes from `BattleState::pastTheRecords`), and the oracle checks every cell it writes against the cartridge ([`docs/Bugs.md`](../Bugs.md)). On a cartridge whose calls have no known place (the Japanese cartridge) the battle writes no byte for a menu opening or a run roll, and a refresh that would read the cell throws. The battle's wrap-up refreshes a flagged slot through the frame of the call that reached it (`docs/contracts/battle_rewards.md` § C).

## A battle's start

`startBattle()` builds a battle from a `BattleStart` (the formation, the background, what the field allows), the party, the battle switches and the game's text, in the original's order (`InitBattle` `:6053-6195`), so its random numbers are drawn in the same sequence.

The settings a battle runs with are the party's configuration (`game::Configuration`, the saved game's `$1D4D-$1D56`), read at every start, a final-battle stage's included: the battle mode, the battle speed and the gauge (`:6108-6123`), the spell order (`$1D54 & 7`, `:14101`) and, by the graphics program, the wallpaper (`$1D4E & 7`, `btlgfx:2193-2195`). The port copies them into `BattleState::config` from `party.config` at `startBattle()` and `startNextFinalBattleStage()`, so a byte a battle writes into the configuration changes the next stage's settings. The battle speed is three bits, 0 to 7, and a monster's ATB scale (255 − 24 × setting) holds for all eight (above, "The ATB rate").

In order:

1. Mimic's memory starts as a **Fight with attack 0 at no one** — the start zeroes `$3EE4-$3F43` (`InitRAM` `:6319-6323`) — with Mimic's own command, which names nothing, in the places for X-Magic's second spell and for a Jump (`:6329-6331`); a party member in Magitek armor then leaves Fire Beam (below, "HP, MP and statuses"). The final battle is recognized when the formation asked for is its first stage (`:6078-6082`).
2. The random numbers start at **four times the play clock's frames** (`:6088-6090`), the cell the graphics program's interrupt steps from 1 to 60 (below, "What the graphics program hands the battle program"); `BattleState::playClockFrames` starts at it. The Chain Saw's entries are the start's (`BattleStart::chainSawRollEntries`, below, "Random numbers").
3. The formation (below).
4. The party is placed (above, "Placing the party"): a final-battle stage, a colosseum match when the formation is one of the last two, or the current party; the formation's scripted setup, if it has one.
5. Battle switches 63 and 64, 68 and 71 — party defeated, ran out of time, swallowed by Zone Eater — are cleared (`:6093-6096`). The battle's rules are read from the switches: only magic, a permanent morph, Morph available, Gau having joined before, Shadow kept.
6. For every slot from the last to the first, one draw sets its **damage-over-time beat**, and the updates for its castable spells, a condemned count's start and stop, its battle commands and its ATB rate are left pending — its menu after Morph too, for a morphed battler (`:6097-6106`). Every battler starts **waiting to answer, with no last attacker**: `:6061-6067` fill `$2000-$341f` with `$ff`, so each last-attacker mark (`$32e0,x`) has its top bit set and names no battler (`Battler::retaliationPending`, `lastAttacker` empty). The same fill is every battler's **special attack** until a monster's record, a Rage or a caught Sketch writes it (`$322d,x`; `LoadRageProp :7506-7507`, `Cmd_0d :3312-3313`): no damage, cannot be dodged, Reflect lifted (`CalcAttackEffect :8195-8224`; `kNoMonsterSpecialAttack`). The monster the battler fights as, which that attack is named for (`$33a8-$33a9,x`, `Battler::fightsAs`), is `$ffff` — empty — until a monster's load or a Rage writes it (`ShowAttackName_06 :8742-8748`; `MonsterSpecialAttackNameShown::monster` empty). A party member makes that attack when a scripted battle's AI has it use the Special attack: the Sealed Gate's Kefka (`docs/Bugs.md`).
7. The party is loaded (above), then the battle inventory and the known skills.
8. The monsters (below).
9. The statuses waiting to be set are put on (`executor.applyStatusChanges`); the after-command checks run once — the fallen, then settling with condemned counts worked out at **level 20** (`:6129-6132`); who is still fighting is worked out.
10. The battle type (below); status immunity for every battler (`InitStatus`); what the battle type does; the starting gauges (below); the opening message (below); run difficulty.
11. A fighter still away from the field from the final battle's last stage comes down as the stage opens: its gauge full and stopped, in the action line with a Jump (`:6166-6179`).
12. The opening: `OpenBattleScene`. The random numbers stay where the start's rolls left them: the opening's frames run battle time from there (`WaitFrame btlgfx:425-439`), and the loop's first advance comes as the loop is entered, after the opening (`:67-68`, above, "The two clocks"). What the opening lays for the battle program is the start's too: **no party member's equipment is to be worked out again**, whatever a status put on at the start asked for (`btlgfx:2488-2490` clear `$2F30-$2F33`; a later final-battle stage keeps the fill's `$FF`, above). A final-battle stage after the first instead plays `FormationChanges` from the stage's byte of `kFinalBattleScroll` — bit 7 scrolls the background on, the low bits are the departing monsters' exit (`GfxCmd_12 btlgfx:22118-22167`) — with the stage's monsters still fighting, and the loop waits for it (`:6180-6193`). Both lay two sets for the battle program, from the same routine (`_c10fe0`, which the opening's `InitBattleGfx` runs at `btlgfx:2252` and the next stage's `_c10076` at `btlgfx:155-157`): the windows' wallpaper (`menuWindowDesign`) is the configuration's (`btlgfx:2193-2195`); the **monsters standing** become the formation's monsters present (`btlgfx:2011-2013`, `:2203-2205`) — until then every monster stands, which is what the run check above reads — and the monsters the scripted setup in force leaves out of its reach byte are **out of the AI's reach** (`aiUntargetable`; `btlgfx:2197-2201`, `:41253-41267`). The setup in force is Gau's return (`setupInForce()`), when Gau may appear, or the formation's own.

### The formation

**The setup in force** is two cells the graphics program reads: `$2F49` bit 7, a setup is in force, and `$2F4A`, its number. `LoadBattleProp` copies the formation's own (`:7973-7976`), at the start and at a formation change (`Cmd_20 :13217`); Gau coming back from the Veldt writes the Veldt's, `$0A`, and sets the bit (`InitParty :7786-7791`). The port's `BattleState::scriptedSetup` is the setup in force, none when the bit is clear, written as the party is seated, at each later stage of the final battle and by a formation change.

`chooseFormation()` (`LoadBattleProp` `:7940-7992`): the eight **conditional battles** are checked from the last to the first; battle switch 48 + *n* turns on row *n*, and a turned-on row whose trigger is the formation asked for — its randomize flag included — replaces it with the row's replacement, which a lower row may replace again (`:7943-7955`). A formation with the randomize flag becomes itself plus the low two bits of one draw (`:7956-7965`). The formation the battle began with is remembered (`:7966-7970`): in the final battle it stays the first stage's, and Doom Gaze, the colosseum and the Veldt look at it.

### The monsters

Every monster slot is present or not by the formation (`:7675-7682`). The slots are then loaded from the last to the first (`:7686-7708`): a slot with a monster loads it; in a colosseum match every slot whose monster number is below 256 loads the opponent instead. The byte of the slots a monster was loaded into (`$3a73`, `BattleState::monsterSlotsLoaded`) is shifted up one place before each slot and counted up for each monster loaded (`:7689`, `:7705`): bit k for slot k, from the start's zero fill (`InitBattle :6056-6060`). The monsters' HP and MP come from their records at a start: the bit that keeps a slot's (`$3a47` bit 7, `BattleState::monsterHp`) holds the zero fill until a formation change sets it (`docs/contracts/battle_commands.md` § A formation change). Every battler's two hands' items (`$3ca8-$3cbb`, `Battler::weaponHand.item` and `shieldHand.item`) hold the zero fill too, item 0 (`kHandItemFilled`), until something writes them: a monster's load writes its main hand alone (`:7395-7396`), a Rage both (`SetRage :1010-1012`), a party member's refresh both (`UpdateEquipBattle :6821-6822`). So a monster's off hand, both hands of a slot the formation leaves empty and both of a seat no one sits in (`InitChars :6204-6206` refreshes no empty seat) hold item 0 through the battle; a Jump reads it as no spear (`Cmd_16 :3874-3877`).

`loadMonster()` (`LoadMonsterProp` `:7307-7436`) gives a monster, from its record:

- its AI script, which is the monster's own (`executor.initAi` gets it ready, `InitAI`); its two steal items;
- its **name group**: the monster in the highest slot loaded so far, itself included, whose name compares equal — the battle's list of monsters' names counts the group on one line (`:7325-7359`). Names are compared eight bytes at a time, eight bytes into the name table per monster. The Japanese table's names are eight bytes long; the English table's are ten, so in the English versions two monsters with the same name are counted on separate lines unless the eight bytes at their own offsets happen to match (`docs/Bugs.md`);
- defense, magic defense, experience, gold, HP and MP (both full); Doom Gaze, in his own formation, takes the HP he last fled with, kept in the battle switches, unless that is 0 (`:7378-7384`);
- **stamina: 16 plus one for each 512 of maximum HP, at most 40** (`:7385-7392`);
- attack power and the item whose animation its Fight borrows, as its weapon hand; evade and magic block as the hit check reads them (`InvertEvade`); hit rate, level and speed; **magic power half again, at most 255** (`AddHalf`);
- its own Runic and its piranha mark (`:7412-7415`); its battle flags — first strike, harder to run from, can't run, and the immunities to Suplex, Scan, Sketch and Control;
- from `LoadRageProp` (`:7504-7550`): its special attack; its weak, absorbed and nullified elements; which of the first three status bytes' statuses can be put on it; the statuses it starts with — the record's first two status bytes, its third less the first bit, which is the monster's flying flag and becomes **Float**, and of the fourth byte only Reraise and Float; its second and third status bytes kept on it the way equipment keeps statuses, the flying flag again as Float; the True Knight cover effect from the fourth byte's first bit; its Metamorph information and its traits (dies at 0 MP, not shown in the list of names, human, Imp critical, undead);
- its special attack's animation;
- **first strike** (`CheckFirstStrike`): a monster with first strike that is present starts with its gauge full and stopped, its advance-wait counter's high byte at 255, in the advance-wait line, and the battle menus shut until a battler finishes its last action (`:7423-7426`);
- **vigor: 56 plus the low three bits of one draw** (`:7427-7431`);
- protection from instant death and from poison as for a party member (`FixImmuneStatus`).

### The battle type

`chooseBattleType()` (`ChooseBattleType` `:7556-7578`) starts from the formation's possible types. A party wearing a **Back Guard** loses pincer attacks, then back attacks, each unless nothing else is left; a party of **fewer than three** allies loses side attacks, unless nothing else is left. Then `RandBitWithRate` (`:13525-13548`) with the battle-type row of `kRandomBitRates` (30, 7, 7, 207): each possible type takes its weight plus one, in the order side, pincer, back, front; one draw scaled to the total picks the first type whose running total it is below. With all four possible the bands are side below 31, pincer below 39, back below 47 and front up to 255 — a front attack four times in five.

`applyBattleType()` (`InitBattleType` `:7584-7666`): anything but a front attack keeps Gau from appearing. In a front or side attack, unless the battle menus are shut or the formation forbids it, one draw below **32 (front) or 56 (side)** — twice that with a **Gale Hairpin** — is a **preemptive strike** (`:7621-7641`): the chance is the battle type doubled for the effect's jump table (`:7590-7592`), times four, with 32 set. A pincer attack puts every party slot in the front row; a back attack swaps every party slot's row; both are back attacks for the battle (`:7646-7666`).

### The starting gauges

`fillStartingGauges()` (`InitGauge` `:6228-6299`). Each of the ten slots, from the last to the first, is given one of the places 0-9 by a draw over the places left. A slot whose gauge is already set (a first strike) keeps it, and in a final-battle stage after the first no gauge is set at all, so every battler fills from one step short of full. Otherwise — empty slots included — with the place *p* and *e* the number of empty slots:

| Side | Front | Back, pincer | Side attack | Preemptive strike |
|---|---|---|---|---|
| Party | random | 8*p* | not set | not set |
| Monsters, and party members fighting for them | random | random | 1 | 1 |

"Random" is speed + random(0 … speed − 1), then + 8*p*, then + 16*e*, stopping at 255 as soon as a sum passes it. The gauge's meter is that value plus one, or 255; a gauge **not set** fills at the battler's first update, so after a preemptive strike or in a side attack the party acts first and the monsters' meters start at 2.

### The opening

The opening message (`:6138-6161`) is a battle message action that interrupts the line: **35** for a back attack, **37** for a pincer, **36** for a side attack and **34** for a preemptive strike, which takes the side attack's place; a front attack without one shows none. A formation that forbids preemptive strikes shows no opening message at all.

## The player's commands

When the player finishes choosing a command, the battle menu adds a `PlayerAction` to `BattleState::chosenActions`. `takePlayerActions()` (`GetPlayerAction` `:12620-12653`) takes every one waiting, in the order chosen, on each frame battle time runs — first thing, before the wait-mode stop (`:2671`). Under wait mode the menu sets that stop (`$2F41`) as A chooses a command on the command menu (`btlgfx:18875`, `:18912`): Fight's entry and Row's clear it at once (`btlgfx:18254`, `:9437`) and SwdTech's state on every frame (`btlgfx:19064`); every other command keeps it set through its window or target cursor and the confirm that writes the record, until the command menu has closed (`btlgfx:9437`, `:18753`), so a record lands inside the stop and is taken in on its frame while the gauges and counters stand until the close. A window left with B stops time while open; the celebration's call closes every menu (`BtlGfx_08 btlgfx:246`), ending a stop that stands at the battle's end. For each: the character joins the advance-wait line, its menu is closed and may not open again until its gauge fills, and its command, settled as below, is added to its list. X-Magic adds two actions: the first spell as **Magic**, then the second as X-Magic.

Settling a command (`FixPlayerAttack` `:12686-12785`, `FixPlayerCmd` `:12671-12680`):

- **Summon** of the equipped esper becomes that esper, and the character is marked as having summoned (`:12694-12704`).
- **Item** and **Throw** put the item in the character's hand (`:12705-12711`).
- **Slot**: the reel outcome becomes its spell (`kSlotOutcomes`). The two Joker Dooms take their side's targets from `kJokerDoomTargets` — the first the party's, the second the monsters' — and the party's targets then have every party member fighting for the other side switched; an outcome whose spell is none calls a random esper (`executor.chooseRandomEsper`) (`:12712-12731`).
- **Dance** remembers the dance for the dancer and as the last dance chosen, and the dancer's step is chosen (`executor.chooseDanceStep`); **Rage** remembers the monster and its attack is chosen (`executor.chooseRageAttack`). A dance or rage of none is chosen at random when it is used (`:12732-12748`). The last dance is the record's own byte (`$3a6f`): a record carrying a dance of none (`$ff`) leaves none — a byte the battle menu does not write, since a list entry below zero is refused (`UpdateMenuState_21` `btlgfx_main.asm:20364-20373`; the rage menu the same, `:20264-20275`) — and until the menu chooses one it is the start's zero, Wind Song (`state.lastDance`).
- **Blitz**: a blitz the party has not learned becomes none (`:12749-12763`). A number below `$80` is checked as the bit `_c21e57` (`:5119-5126`) leaves for it, one bit rotated through the eight bits of A and the carry: number n tests blitz n mod 9, and a number whose n mod 9 is 8 tests none and becomes none. A number from `$80` up is not checked. The battle menu writes 0-7 or `$ff` (`CheckBlitzCode` `btlgfx_main.asm:17193-17204`, stored at `:17243-17247`), so a number from 8 to 127 reaches the check only from a record the menu does not write (`docs/Bugs.md`).
- **Summon, Lore, Magitek, Blitz and Bushido** count their attack from a base (`kCommandAttackBases`): the attack's place in its own list plus the base, and one that runs past the last attack becomes the plain attack, `BATTLE` (`:12764-12774`).
- The commands that **aim again** when they run (`kRetargetCommands`: Bushido, Blitz, Rage, Leap, Dance) drop their targets (`:12775-12781`).
- A **confused** or **zombie** character's targets are dropped, for both of X-Magic's spells.

The command being made has a fourth byte (`$B7`) that `ExecCmd` does not set: each command's own scratch — the hand's item plus one (`:6958-6960`), a monster's special attack (`:8193-8194`), `$FF` (`:3303`, `:3712`), the Dance's battlefield (`:3724`), the sketched target (`:9541`), the dice (`:10685-10694`). It is copied into the fourth byte of the command queued for the graphics program (`_c235d4 :8562-8572`, `_c2629e :16132-16149`), which reads it in nine routines; the port carries it in the field of the script command each of them plays, the Dance's as `AttackAnimation::newBackground`.

## What the game keeps

`writeBack()` (`UpdateSRAM` `:12092-12179`) runs once a battle has an outcome, and returns a `BattleResult`:

- For each party slot with a character: a **ghost** that is dead, petrified or a zombie, and anyone **Possess** has taken, **leaves the party**. The record keeps the first eight statuses, and Float and Interceptor; its HP; and its MP, unless the character has no MP at all.
- The inventory is the battle inventory's 256 slots, an empty slot holding 0.
- In the colosseum, the **wager is given up** — one from every inventory slot holding it, a slot reaching 0 emptied — unless the match ran out of time, which forgets the wager (`:12135-12150`, `:11972-11976`).
- Doom Gaze's HP is kept in the battle switches.
- The field's equipment effects as the battle leaves them (`$11DF`, above). The field sums them again as it loads a map (`field/init.asm:462` → `UpdateEquip field/obj.asm:3176`) before anything reads them; the world map's random-battle check reads their low two bits every step (`world/move.asm:883` → `field/battle.asm:157`) and never writes them, so a battle started from the world map leaves its OR in force until the next field map loads (`BattleResult::fieldEquipmentEffects`).
- The battle switches go back, with how the battle ended: **64** for a loss (`:15590`), **68** for running out of time, **69** for a story countdown reaching zero, **71** for Zone Eater (`:11900-11914`, `:11975`).
- Shadow walking off has taken his record out of the party and unequipped his esper as he left (`:11990-11997`, above); the party handed back holds that.
- **The Veldt**: unless the formation is kept off it, and if a monster slot holds a monster numbered below 256, the formation the battle began with joins those Gau can find on the Veldt — if it is one of the first 512 (`:12163-12178`).

## The final battle's stages

A won stage that has a next stage ends with `FinalBattleNextStage` (above). The stage after it starts with `startNextFinalBattleStage()` (`BattleEnd_06` `:12204-12239`, then `InitBattle` again without `InitRAM`):

- The background scroll for the next stage is entry 2*n* of `kFinalBattleScroll`, *n* being the stage just won (`CheckFinalBattle` `:12245-12262`).
- A party member who is present and not dead, petrified, a zombie or air-anchored **stands**: it keeps its slot and its statuses, less Dance, Rage and Chant. Every other party member makes way, and is no longer away from the field or marked as having summoned. Every monster's statuses are cleared.
- What lasts the whole final battle is carried on: statuses as above, the Reflect and Freeze timers, Mimic's memory, who is away from the field, who has summoned, who has used their desperation attack (`$3F2F`, kept for a member who stays and cleared with `$3F2C` and `$3F2E` for one who leaves, `BattleEnd_06 :12226-12231`), the morphed battler, the formation the battle began with and the characters still waiting their turn.
- The battle's background (`$11E2`) is carried as the stage before left it: the battle program writes it at a dance alone, and `InitBattle` leaves it, so the next stage's dance that matches reads a dance's battlefield. The background shown is the stage before's stepped to the next tier (`last_scene_chg btlgfx:22044`), with the setup's over it; `startNextFinalBattleStage()` carries both.
- The scene is worked out again (`_c10076 btlgfx:157` runs the scene setup and the HUD's line order, § Placing the party).
- Then the stage starts like any battle, with the standing fighters in their slots and the next characters in line in the empty ones. `InitBattle` seeds its random numbers from the play clock's frames as the stage's end left them (`:6088-6090`), and the frame counter counts on: the next stage starts from the stage's own `playClockFrames` and `frameCount`, the frames its end took included. That seed is the position's own byte, written one byte wide (`shortai :6080`, `sta $be :6090`); nothing in `InitBattle` writes the byte above it that the Chain Saw's roll also reads (`:6053-6195`), so the stage keeps the stage before's `chainSawRollEntries`.

## A battle from a frame tick

`BattleSim` runs one battle from the host's frame. `tick(BattleInput)` takes the bytes past the records and the byte left below the first record the frame hands it (below), adds the player's finished commands to the battle, runs `tickBattleTime()` with the presentation's `timeRunning`, and — only when the presentation is idle, no script still playing — one `stepBattle()`. Once the battle has an outcome the loop takes no more steps (`stepBattle()` hands the outcome back), and on that tick and every idle tick after it `executor.continueBattleEnd` plays the end on to the next script it asks for (`docs/contracts/battle_rewards.md` § A, Time through the end): battle time runs through the end's scripts as through a fight's. When the end has nothing left to play, `writeBack()` hands the party back and `CloseBattleScene` is requested (`TerminateBattle` `:150-154`); the result stays and nothing more runs. A won final-battle stage instead requests `ScrollFinalBattleBackground` (`:12235-12236`): the scroll spends 129 frames with battle time and the party's running stopped (`BtlGfx_0c btlgfx:120-149`, `:135`, `:137`), and the next stage's start, entered as it returns, fills the battle's cells across one more frame's interrupt before it seeds its random numbers from the play clock (`InitBattle :6056-6067`, `:6088-6090`), so the next stage starts in its place `kFramesFromTheScrollToTheNextStage` (130) ticks after the stage's end, each of those ticks stepping the play clock and the frame count and nothing else (measured on the first stage's recording). Requests come out of `takeRequests()` in the order they were made.

## A jump past a table

Two dispatches take an index from the battle's state and check it against nothing:

- A level up's esper bonus: `DoLevelUp` reads `GenjuProp+10` of the leveled record's esper row, skips a byte with bit 7, doubles the byte and jumps through `GenjuBonusTbl` (`:15782-15786`), a table of seventeen (`:15842-15859`). The leveled record is found through the party slot the level-up loop names at `$2F38` (`:15426-15428`); a slot no record holds reads the record past the records. The port: `jumpsPastTheBonusTable()` (17 to 127) in `reachEarnedLevels()`.
- A command run: `ExecCmd` doubles the command at `$B5` and jumps through `CmdTbl` (`:3110-3113`), a table of fifty-two (`:4157-4209`); an attack's command is taken by a `jmp` at `_c21554` (`:3323-3328`). The port: `jumpsPastTheCommandTable()` (52 to 127) in `CommandExecutor::execute()`.

An index past either table jumps into the middle of other code. The port records the jump (`BattleState::handedToTheCartridge`) and runs nothing more of the step. A battle can reach a jump only through what its start holds (`jumpsArePossible()`): a seat no record holds (the bytes past the party's records, read through a `$FFFF` record offset), an esper byte from 27 to 127 (read past the 27 rows of `GenjuProp`), or a command row from 52 to 127. Such a battle, given the cartridge's image (`BattleStart::cartridgeImage`), runs the cartridge's battle program beside its own from its first frame (`cartridge::BattleRun`): entered as the field enters it (`ExecBattle` `field/battle.asm:68`, `Battle_ext`), answered as the graphics program answers it, its frames the host's, and at every loop frame wait (`:72-73`) the port's state as the frame began laid into its cells — every cell a field of the state determines, the action list's slots, a line's empty places and a ring's positions taken from the cells the run's own battle program handed them out in (`AddToQueue` `:12815-12826`). What the state does not determine stays the run's. At the step that jumps the two sides must take the same jump on the same frame; the port's step is undone to where it began, and the run's battle is the one shown from there. The run's graphics calls become the port's requests (`cartridge::requestsOf()`, § What the graphics program hands the battle program), the player's finished actions are laid into the player's records (`$2BAE-$2BCD`) as the frame they are finished on begins, after those still waiting, as the battle menus write them (below), and the picture is read off its cells (`cartridge::shownBattleFrom()`).

How a run settles: ended, where `TerminateBattle`'s close call (`$09`) was made at the loop's own depth and its `plp` reached (`:150-154`), the result read off the cells as `UpdateSRAM` (`:12092-12179`) leaves them, its outcome the first of the end check's nine decisions reached (`CheckBattleEnd` `:11891-11964`); stalled, where the engine's guard abandons a landing that runs on with no graphics call, where a BRK or a COP lands (both native vectors `$FFFF`, the cartridge header's `$FFE4-$FFE7`), or at a loop frame wait whose stack the frame interrupt's handler would push onto the interrupt trampolines (`$7E:1500-$1507`) or that lies outside work RAM; or reset, at `JmpReset` (`$C0:FF00`). A stalled or reset run hands back nothing.

## What the graphics program hands the battle program

The battle program asks the graphics program for a frame, a script or a menu (`ExecBtlGfx` `:16369-16387` → `ExecBtlGfx_ext` `btlgfx:76-82`), and the graphics program, with its interrupt (`BattleNMI` `btlgfx:1629-1790`), writes cells the battle program then reads. Measured over seven fights played on the cartridge and over eight more recorded whole from their start to their end (`tests/fixtures/battles/`), those cells are the rows below, and no others besides the stack: the pincer among the eight reads the pincer's sides and the side attack reads the facings. The Fixed Dice's read of the play clock's frames is read from the listing alone, since no recorded fight throws them.

| Cells | Written by | Read by the battle program | The port |
|---|---|---|---|
| `$0E` the frame counter | the interrupt, each frame (`btlgfx:1615-1617`), and the opening's four sheet rounds, once each (`InitCharGfx btlgfx:8497`) | the clock (`:2677`, `:2717`) | the tick; the start's four (`startBattle()`) |
| `$2BAE-$2BCD` the player's records | the interrupt, on any frame: the battle menu's state runs in it (`UpdateMenuState` `btlgfx:1747`) and writes a confirmed command's attack, targets and slot byte at its own count of records written, four places round (`btlgfx:17247-17253`, `_c16d56` `btlgfx:16724-16730`); measured, every record is taken in by the same frame's clock, on the loop's frame wait or on a script's own frames | `GetPlayerAction` (`:12620-12653`), first thing in the clock (`:2671`) | `BattleState::chosenActions` |
| `$2F41` a sub-menu is open | the graphics program and the interrupt | the clock (`:2672`) | `BattleState::timeStoppedByMenu` |
| `$2F45` the run buttons are held | the interrupt (`btlgfx:1603`, `:1614`) | the clock (`:2699`) and `CheckRunAway` | `BattleState::partyRunning` |
| `$2F30-$2F33` a party member's equipment changed | the start's fill, `$FF` (`:6061-6067`); the graphics program: cleared by the opening (`btlgfx:2488-2490`), set to 1 by the Item menu (`btlgfx:20947`, `:21435`, `:21543`); the battle program: one added by a status handler, sixteen bits wide (`:11423-11432`), and by the Ogre Nix's break, eight bits wide (`:10194-10197`); zeroed by the refresh (`:5600`) | `UpdateCharProp` (`:5597-5631`) | `BattleState::equipmentChangeFlags` |
| `$2F34` the windows' wallpaper | the graphics program: the configuration's (`$1D4E` & 7) at the opening and at each final-battle stage (`_c10fe0` `btlgfx:2193-2195`); the battle program: a status handler's carry out of `$2F33` | the graphics program, loading the menu and top message windows (`btlgfx:8843-8848`, `:8901-8906`) | `BattleState::menuWindowDesign`, from `BattleConfig::wallpaper` |
| the inventory (`$2686-$2B85`) | the graphics program, merging the items obtained (command `$0A`) and the Item menu | `UpdateSRAM` and the commands | `BattleState::inventory` |
| `$1DD1` the field's timer flags, byte 8 of the field's battle switches (bit 5 is switch 69, `game::kTimerExpiredSwitch`) | the interrupt, each unpaused frame (`btlgfx:1622` → the field's timers), and the opening (`btlgfx:2219`) | `CheckBattleEnd` (`:11900`, bit 5: a story countdown ran out) | `BattleState::eventTimerExpired`, which the start takes from the switch: `InitBattle` clears bits 7, 4 and 0 of its own copy only (`:6095-6096`), so a battle entered with it set ends at its first end check |
| `$7F:15FF-$7F:1633` the bytes past the party's records | the graphics program: every load of the first party slot's sheet — the opening's and a final-battle stage's as its scroll ends (`InitCharGfxMain` `btlgfx:8418-8426`) — lays the sheet's tile 67 and two tiles of zeros over them, and the look step's Clear redraw rewrites them (`_c13106` `btlgfx:6904-6945`), each on a frame the battle program waits on | every read and write through a `$FFFF` record offset (above, "Placing the party"), and the empty slot's refresh through the record below the first | `BattleState::pastTheRecords`, taken from `BattleInput::pastTheRecords` at the top of the tick after the presentation's |
| `$7E:15DB` the cell below the first record | the frame interrupt at every frame wait (`BattleNMI` `btlgfx:1632-1636`): the direct page's high byte, 0, at the loop's wait (`$15E7`), the accumulator's high byte, 0, at a win's or a loss's wrap-up waits (`$15E0`), X's low byte, 2, at a special ending's (`$15E3`); after it, any piece of that frame's work that pushes as deep, the last standing — at a loop wait the clock's intake (the command, or 0 for one with a spell cost), a run roll (`$75`), a damage-over-time action (the slot offset), a gauge opening a member's menu (`$02`), a look's sheet load (the data bank, `$7E`), the opening's `$02` standing where both come on one frame; at the wrap-up the status window's update (`UpdateCharText` `btlgfx:9518-9536`) | the refresh of a slot with no record index, as its actor (`UpdateEquip` `:2311`) | `BattleState::actorLeftBelowTheRecords`, taken from `BattleInput::actorLeftBelowTheRecords` at the top of every tick — the presentation's `kActorASheetLoadLeaves` when its look refresh loads a sheet, empty otherwise — and written over by the tick's intake, run roll, damage-over-time action and menu opening; the interrupt's by the wait when nothing wrote it; on the Japanese cartridge no byte for a menu opening or a run roll, and the refresh throws (`recordBelowTheFirstAtALoopStep()`, `recordBelowTheFirstAtTheWrapUp()`) |
| `$2F2F` the monsters standing | the opening and a final-battle stage's start: the formation's monsters present (`btlgfx:2011-2013`, `:2203-2205`); a formation change (`btlgfx:22142`, `:22157`) | the loop (`:100-103`), the monsters' names (`:15185-15188`) | `BattleState::monstersStanding` |
| `$2F46` the monsters that can be aimed at | the opening and a final-battle stage's start: every one, or the reach byte of the scripted setup in force — the formation's own, or Gau's return, which `InitParty` turns on when Gau may appear (`:7786-7792`) — (`btlgfx:2197-2201`, `:41253-41267`) | the aim (`:14635`) | `BattleState::aiUntargetable` (its complement) |
| `$021E` the play clock's frames | the interrupt, each frame its body runs — not while one is in progress (`btlgfx:1642-1643`) nor while the battle is paused (`btlgfx:1717-1718`) — through `IncGameTime` (`btlgfx:1751`, `menu_common.asm:3488-3519`): a cell at 60 goes to 0 and the seconds step, then the cell steps by one, so it reads 1 to 60 in turn | the start's seed (`:6088`), the Fixed Dice's third die (`:10705-10710`) | `BattleState::playClockFrames`, stepped by `tickBattleTime()` on every frame |
| `$2EAC`, `$2EAD` the monsters on each side of a pincer | the opening and a formation change (`InitMonsterPos` `btlgfx:2854-2857`, from `btlgfx:2310` and `:22149`) | `CheckTargetsBattleType` (`:14748-14753`) and the run check (`:15181-15189`), both only in a pincer (`$201F` = 2) | `BattleState::pincerSides`, from `layOutMonsters()` |
| `$2F50-$2F51` the battlers facing right | every frame wait, from the graphics program's own sprites' facings, just before the clock is called (`UpdateFacingDir` `btlgfx:39958-39976`, from `BtlGfx_01` `btlgfx:403` and `WaitFrame` `btlgfx:433`); the start's fill leaves `$FF` (`:6063-6067`) | `UpdateFacingDirection` (`:3229-3236`, `:3253-3260`), finding who is hit in the back: a party member's blow in a side attack, a monster's in a pincer (`:3226-3228`, `:3250-3252`) | `BattleState::facingRight`, from `layOutParty()` and `layOutMonsters()`, and turned as each script's attackers face their targets (`turnToFaceTargets()`) |

The battle program waits on the graphics program in two ways. Between the loop's steps, and in the battle end's waits, it waits for a frame (`BtlGfx_01` `btlgfx:392-409`): on each, battle time runs, one party member's look is stepped and the fallen monsters begin to fade. Inside a script it waits until the script is done (`ShowMsg` `:15602-15615`), and a script's own frames step no look (`docs/contracts/battle_presentation.md` § Its look); every script then ends in four frames of the first kind, each with the look step, the fade and the clock (`btlgfx:22413-22418`), the port's `kScriptTailFrames`. The port's `BattleWait` script command is the first kind and `Wait` the second; a port script that is one of them alone is no script of the graphics program's and has no tail.

A call hands the graphics program the command in the accumulator and the cells its handler reads at the entry: the party slot (`$10`), the battle script's first five bytes (`$2D6E`), the item record an obtained item is handed over in (`$2E72`), the four message variables (`$2F35`), and the two flag bytes the celebration reads (`BtlGfx_08` `btlgfx:248-250`, `:259-261`) — the formation's flags (`$2F49`), whose bit 1 turns the fanfare and battle event 1 off, and the field's battle flags (`$11E4`), whose bit 3 lets the field's music play on in place of the fanfare. Both are settled before the win's call: `$2F49` is written with the formation's data at the start and at a formation change (`LoadBattleProp` `:7973-7976`), by Gau's return (`:7792`) and by Shadow leaving (`:12001`), and of `$11E4` the battle program clears Gau's bit alone (`:7589`, `:7785`, `:11931`). The port records a call as `cartridge::GraphicsCall`, those cells as the entry finds them, and `cartridge::requestsOf()` answers it with the requests the port's battle makes where it does the same: the celebration's call the four menu closes and their wait, then, with the fanfare on, the fanfare unless the field's music plays on and battle event 1; an item obtained's call the item its record holds.

The opening, graphics command `$00`, is not one frame: from the call at the end of `InitBattle` (`:6193`) to its return it runs 159 pictures on the first fight in Narshe, the interrupt off for most of them (`$46` = `$FF`, `btlgfx:2249-2250`, tested at `btlgfx:1642-1643`). Its body runs 75 times: 37 with no clock call, then the graphics program's waits call the battle's clock (`UpdateBattleTime`, with `GetPlayerAction`) 36 times over the last 38, two of the waits taking two frames. So the gauges and the timer jobs move during the monsters' entrance, before the loop's first frame wait. The same counts came from all seven recorded fights, which start from one machine.

## The battle switches

`game::BattleSwitches` are the numbered switches and small counters the battle shares with event scripts and monster AI: switch *n* is bit *n* mod 8 of variable *n* / 8 of twenty. The battle reads 48-55 (the conditional battles), 56 (only magic), 58 (permanent morph), 66 (Morph available), 73 (Gau has joined before) and 75 (Shadow stays); it clears 63, 64, 68 and 71 as it starts and sets 64, 68, 69 or 71 as it ends; variables 10 and 11 hold Doom Gaze's HP.

## Random numbers

`BattleRng` reads the 256-entry RNG table (`rngByte`). `next()` moves the position on one entry, then reads it (`Rand`); `below(n)` is the entry × *n* / 256, rounded down, and draws even for *n* of 1 (`RandA`); `coin()` is the low bit (`RandCarry`); `pickFrom(set)` counts the set's members, draws `below(count)`, and takes that member counting the party's slots first (`RandBit`) — an empty set draws nothing. The position also moves on once per loop pass without drawing.

`nextFrom(entries)` moves the position on one entry and reads `entries` there. It is `Rand` called with the index registers sixteen bits wide, which reads `RNGTbl + $bf × 256 + $be` (`:12378-12384`): the Chain Saw's draw alone (`ToolsEffect_03 :7127`, inside `CalcItemEffect`'s `longi` `:7015-7091`, `battle_commands.md`). `BattleStart::chainSawRollEntries` holds the 256 bytes the byte above the position picks — `kRngTableEntries`, the table's own, by default and while that byte is 0 — and the battle keeps them in `BattleState::chainSawRollEntries`, a later final-battle stage included, since no battle writes `$bf` (`docs/Bugs.md`).

## Version differences

The control-menu choice when a character's menu opens is the one place the code differs: the English versions read the control-menu flag and the Japanese version the Chant status (`:2795-2801`). The monsters' name groups come out differently from the same code, because the English name table's records are longer (above, "The monsters").
