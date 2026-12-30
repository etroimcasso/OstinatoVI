// Adding and removing a battler's actions.
//
// Every action the battle creates goes through one of four functions, which differ in where it
// waits:
//
//     addAction(state, slot, action);           // the end of the battler's own list
//     addCounterAction(state, slot, action);    // its counterattack list
//     addActionOrCounter(state, slot, action);  // the counterattack list while one is running
//     addImmediateAction(state, action);        // the line that runs before anything else
//
// A command's MP cost is worked out when it is added. A battle command chosen for a battler's
// turn also gets its advance wait: addAutomaticAction() does both.
//
// Every action added or taken off goes through these functions, which also keep
// BattleState::topActionSlot: the first action added while no waiting action holds the top place
// takes it, and writes the targets storedTargets() gives for it there. Adding an action writes
// BattleState::commandBeingMade and attackBeingMade with what storedWord() gives for it, and
// BattleState::targetsBeingMade with what storedTargets() gives, as addAdvanceWait() writes all three
// from the command it is handed. An action that knows no targets of its own takes the ones being made as
// it is added, so it stores them: a battle message, a pose reset, Scan, a story event, damage over
// time and the party's escape both bytes, a spell no one cast and status timers running out the
// monsters' byte. addActionAtFront() writes none of the three.
//
// The rules are specified in docs/contracts/battle_core.md.
#pragma once

#include <cstdint>
#include <optional>

#include "battle/action_executor.h"
#include "battle/action_queue.h"
#include "battle/battle_state.h"

namespace ostinato::battle {

// The two bytes an action's place in the shipped game's table holds as its targets, as the routine
// that made the action stored them.
struct StoredTargets {
    std::uint8_t characters = 0;
    std::uint8_t monsters = 0;
};

// What each kind of action stores: a command its targets (a Revert a morph running out makes is
// given the targets being made as it runs out); an AI's turn the battler it answers; a spell no one
// cast its spell as the party's byte; status timers running out which ran out as the party's byte;
// Seize's drain the battler held; showing or hiding monsters the mode and the monsters; a monster
// animation the pan and the sound, or the monsters and 0; a formation change and a switch the third
// and fourth bytes of the script step that queued them; a dialog its number's high byte and the
// first byte of the step after it; a variable change and an effect the step's third byte and the
// first byte of the step after it (battle/action_queue.h, nextStepByte). Damage over time, the
// party's escape, a pose reset, a story event, a battle message and Scan store the targets being made
// as they were made (`targetsStored`), and a spell no one cast and status timers running out store
// that word's monsters' byte as theirs (`monstersByteStored`).
StoredTargets storedTargets(const Action& action);

// An action about to run loads the targets it stores as the targets being made (InitPlayerAction
// :390-393); a command aimed again loads its new targets the same way. The battle loop does this as
// it takes an action to run, before the action's body, so a body reads the word as its action
// stored it.
void loadTargetsBeingMade(BattleState& state, const Action& action);
void loadTargetsBeingMade(BattleState& state, BattlerSet targets);

// The command and attack an action's place in the shipped game's table holds, as the routine that
// made the action stored them.
struct StoredWord {
    BattleCommandId command = BattleCommandId::FIGHT;
    std::uint8_t attack = 0;
};

// What each kind of action stores: a command its command and attack; an AI's turn its `attack`,
// whatever the battle last made; a pose reset twice the character's index; a battle message the
// message; a spell no one cast, Scan and status timers running out twice the index of the battler
// they are about; showing or hiding monsters how they are shown; damage over time the status bit
// that set it off; Seize's drain 0; the party's escape twice the index of the member who set it off,
// or kEscapeJobOffset when the battle's job made it; a story event the event; and the rest of a
// script's own actions the first byte after the step's command.
//
//     storedWord(PartyEscape{.member = BattlerSlot::character(3)});  // {kPartyEscapeCommand, 6}
//     storedWord(PartyEscape{});                                     // {kPartyEscapeCommand, 0x0A}
StoredWord storedWord(const Action& action);

// Add `action` to the end of the battler's list.
void addAction(BattleState& state, BattlerSlot slot, Action action);

// Add `action` to the front of the battler's list, ahead of what it had chosen: Palidor's jump. It
// is added as it is, with no MP worked out and Mimic's mark left alone.
void addActionAtFront(BattleState& state, BattlerSlot slot, Action action);

// Add `action` to the battler's counterattack list. A battler with no counterattack waiting also
// joins the counterattack line.
void addCounterAction(BattleState& state, BattlerSlot slot, Action action);

// Add `action` as a counterattack while a counterattack is running, and to the battler's own
// list otherwise.
void addActionOrCounter(BattleState& state, BattlerSlot slot, Action action);

// Add `action` to the line of actions that run before anything else, in the order they were added.
void addImmediateAction(BattleState& state, Action action);

// Take the first action off the line of actions that run before anything else.
Action takeImmediateAction(BattleState& state);

// Lengthen the battler's advance wait by the command's wait and have the command aimed. The wait
// adds to whatever is already set — one for each pending command — and stops at 254; a wait not
// yet set counts as 255. A command past the menu's thirty takes neither. The command and its attack
// become the attack being made first, whatever the command, and its targets, as aimed, the targets
// being made last.
void addAdvanceWait(BattleState& state, ActionExecutor& executor, BattlerSlot slot, CommandAction& command);

// Give a battle command chosen for the battler its advance wait and aim, and add it to the
// battler's list.
void addAutomaticAction(BattleState& state, ActionExecutor& executor, BattlerSlot slot, CommandAction command);

// The battler's turn comes with actions already chosen: each command in its list takes its advance
// wait and is aimed again, its new targets stored in its place. The last action's targets are left as
// the targets being made.
void retimeChosenActions(BattleState& state, ActionExecutor& executor, BattlerSlot slot);

// The battler's first chosen action was rewritten where it waits (Mimic copying what it repeats):
// its targets are stored in its place again.
void storeFirstActionsTargets(BattleState& state, BattlerSlot slot);

// The MP `command` costs `slot`: a Magic, X-Magic, Lore or Summon spell costs a party member what
// its spell list says and a monster the spell's base cost; everything else costs nothing, and so
// does any action Mimic adds. An esper's summon costs a party member its own esper's cost, and 255
// when it has no esper.
std::uint8_t commandMpCost(const BattleState& state, BattlerSlot slot, const CommandAction& command);

// Take the first action off the battler's list, or off its counterattack list.
void removeAction(BattleState& state, BattlerSlot slot);
void removeCounterAction(BattleState& state, BattlerSlot slot);

// Drop every action the battler has chosen (its counterattacks stay) and take it out of the
// advance-wait line. A full gauge is set to fill again at its next update, and a party member goes
// back to standing normally.
void removeAllActions(BattleState& state, BattlerSlot slot);

// Put the battler in the advance-wait line. Its next pending action waits out its advance wait.
void joinAdvanceWaitLine(BattleState& state, BattlerSlot slot);

// A battler whose gauge has filled: a party member's battle menu opens, if it is on the ground
// and menus are allowed; a monster joins the advance-wait line. Returns whether it asked the
// presentation to open the menu (OpenBattleMenu).
bool openMenuOrJoinLine(BattleState& state, BattlerSlot slot);

// A party member's battle menu closed by the battle (CloseBattleMenu). The menu window's closing draws the monsters'
// names again as the data was last built (btlgfx_main.asm:9434-9439), so the names drawn become the data.
void closeBattleMenu(BattleState& state, BattlerSlot slot);

// While the party is running and a character has just got away, start the party's escape — once.
// Not in the colosseum. `member` is the party member whose gauge filled or who got away on a try;
// the battle's escape job passes no one (PartyEscape::member).
void startPartyEscape(BattleState& state, std::optional<BattlerSlot> member);

// The party's escape, without the checks: it shows "can't run away" when the party cannot run.
void queuePartyEscape(BattleState& state, std::optional<BattlerSlot> member);

// Doom strikes the battler.
void condemnedCountRunsOut(BattleState& state, BattlerSlot slot);

}  // namespace ostinato::battle
