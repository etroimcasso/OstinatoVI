// The battle core: the two clocks that drive a battle.
//
// A battle runs on two clocks at once. Battle time fills the ATB gauges and runs the status
// timers; it moves on every displayed frame, attack animations included, and advances the gauges
// at most once every two frames. The battle loop takes turns: one step per frame, in which it
// runs the most urgent thing waiting — an action that interrupted the line, a counterattack, a
// battler finishing its advance wait, a battler's turn — and checks whether the battle is over.
// While a battle script plays, the loop waits for it and time keeps running. Once the battle has an
// outcome the loop takes no more steps, and its end plays part by part (battle/battle_end.h), time
// running through the end's scripts as through a fight's.
//
// A host drives both from its frame tick:
//
//     if (presentation.idle() && !loopEntered) {   // the opening has played
//         enterTheLoop(state);
//         loopEntered = true;
//     }
//     tickBattleTime(state, presentation.timeRuns(), executor);
//     if (presentation.idle()) {
//         if (auto outcome = stepBattle(state, executor)) {               // the battle is over
//             if (continueBattleEnd(state, executor, *outcome)) { ... }  // and its end has played
//         }
//     }
//     presentation.consume(state.requests);
//     state.requests.clear();
//
// BattleSim (battle/battle_sim.h) does this for a whole battle, from its start to its end.
//
// The rules, and the line in the original each comes from, are specified in
// docs/contracts/battle_core.md.
#pragma once

#include <optional>

#include "battle/action_executor.h"
#include "battle/battle_state.h"

namespace ostinato::battle {

// Advance battle time by one displayed frame. `timeRunning` is false while the presentation has
// stopped time (a battle event, the entry animation). Time also stops while a command's sub-menu
// is open in wait mode (BattleState::timeStoppedByMenu). The play clock's frames
// (BattleState::playClockFrames) and the frame count (BattleState::frameCount) step on every frame,
// time running or not; a time update runs only when the count is two or more past
// BattleState::lastTimeUpdateFrame.
void tickBattleTime(BattleState& state, bool timeRunning, ActionExecutor& executor);

// The battle loop is entered: the random numbers' position moves on one entry, the loop's first pass's
// advance. Call it once, on the first frame the loop takes its step, before that frame's battle time — the
// battle's start leaves the position where its rolls left it, and the opening's frames, whose battle time
// takes in what the player chose, read the numbers from there. stepBattle() moves the position on at the end
// of every step after that.
void enterTheLoop(BattleState& state);

// Run the battle loop for one frame: from where it is waiting until it next waits — for the next
// frame or for a battle script to finish. Call it only when no battle script is playing. Returns
// the outcome once the battle is over, and keeps returning it.
std::optional<BattleOutcome> stepBattle(BattleState& state, ActionExecutor& executor);

// The battler taken from the front of the advance-wait line starts its advance wait: unless a status
// holds it, its turn is set up (an AI's turn, an automatic choice, or what it chose given its wait and
// aimed again), and a party member's first command, or anyone's Jump, plays its ready stance. A Jump's
// stance faces the top action slot's targets (BattleState::topActionSlot). Called by stepBattle().
void startAdvanceWait(BattleState& state, ActionExecutor& executor, BattlerSlot slot);

// Work out the battler's ATB rate and status-timer step from its speed and Haste or Slow.
void recalcAtbRate(BattleState& state, BattlerSlot slot);

// Work out who is still fighting on each side (BattleState::alive and the counts).
void refreshAliveSets(BattleState& state);

// Work out how hard it is to run from the monsters standing, and whether the party can run.
void refreshRunDifficulty(BattleState& state);

// The monsters' name list as the battle builds it (UpdateMonsterGfxBuf battle_main.asm:15169-15262): one line per
// name among the monsters present, counted in the battle, not fallen and not name-hidden, in slot order, with how
// many share it; the lines after the last name empty.
[[nodiscard]] MonsterNameLines monsterNameLines(const BattleState& state);

// The checks after every command, which a battle's start also runs once. checkTheFallen() deals
// with the battlers the command felled — HP to 0, links released, Reraise, a Banon who fell;
// settleAfterAction() then empties the gauges of the fallen, works out what the command left
// pending for each battler (PendingUpdates), and opens or holds back their next turn.
void checkTheFallen(BattleState& state, ActionExecutor& executor);
void settleAfterAction(BattleState& state, ActionExecutor& executor);

// Tell the presentation the party's statuses as they stand: copy each party member's statuses into
// BattleState::statusesForThePresentation. checkTheFallen() ends with it, and a Jump's leap runs it once the
// jumper is hidden.
void copyStatusesForThePresentation(BattleState& state);

}  // namespace ostinato::battle
