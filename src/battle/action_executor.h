// The parts of a battle the battle core hands off: what each command does, how actions are aimed,
// how a battler's AI chooses, and the status upkeep between actions.
//
// The battle core decides when things happen — whose turn it is, what is in line, when a battle
// ends. Everything that decides what happens goes through an ActionExecutor. Every member has a
// default that does nothing, so a test or a host supplies only the parts it needs:
//
//     struct HitForTen : ActionExecutor {
//         std::vector<BattleScriptCommand> execute(BattleState& state,
//                                                  std::optional<BattlerSlot> actor,
//                                                  const Action& action) override {
//             if (const auto* command = std::get_if<CommandAction>(&action)) { ... }
//             return {};
//         }
//     };
//
//     HitForTen executor;
//     stepBattle(state, executor);
//
// NullExecutor does nothing at all: every command passes with no effect and no AI ever acts.
#pragma once

#include <optional>
#include <vector>

#include "battle/action_queue.h"
#include "battle/battle_requests.h"
#include "battle/battle_state.h"

namespace ostinato::battle {

class ActionExecutor {
public:
    virtual ~ActionExecutor() = default;

    // Carry out one action and return the battle script that shows it. `actor` is the battler
    // taking it; an action that interrupted the line has none. Before this runs, the battle has
    // reset BattleState::scratch; the action reports through it what the counterattack checks
    // need (whether the hit was physical, who it ended up hitting).
    virtual std::vector<BattleScriptCommand> execute(BattleState&, std::optional<BattlerSlot> /*actor*/,
                                                     const Action&) {
        return {};
    }

    // Aim a command as it is queued and whenever it is re-timed: set up its attack, which loads its
    // record (the last record's physical flag, BattleState::lastAttackPhysical), and choose its targets
    // when it has none yet or they have to be chosen again.
    virtual void aim(BattleState&, BattlerSlot /*actor*/, CommandAction&) {}

    // Choose what a party member does when it acts on its own — berserk, confused, dancing,
    // raging, in Magitek armor, in the colosseum — by adding the action with
    // addAutomaticAction().
    virtual void chooseAutomaticAction(BattleState&, BattlerSlot /*actor*/) {}

    // Run a battler's AI for its turn: add the actions it chooses.
    virtual void runAi(BattleState&, BattlerSlot /*actor*/) {}

    // Run a battler's counterattack AI: add the counterattacks it chooses. `answering` is the
    // battler it answers (AiTurn::answering), where its script's aim starts; it may be empty.
    virtual void runCounterAi(BattleState&, BattlerSlot /*actor*/, BattlerSet /*answering*/) {}

    // Status upkeep after each action, for the effects that tie two battlers together.
    //   checkControl  a controller that can no longer control lets go
    //   releaseLinks  a battler that died or left releases Zinger, Love Token and Charm
    //   clearControl  control links marked for release are released
    virtual void checkControl(BattleState&, BattlerSlot) {}
    virtual void releaseLinks(BattleState&, BattlerSlot) {}
    virtual void clearControl(BattleState&, BattlerSlot) {}

    // The updates an action can leave pending for a battler (PendingUpdates) that belong to other
    // parts of the battle: its battle commands, its menu after Morph, and the spells a near-fatal
    // relic casts.
    virtual void refreshCommandList(BattleState&, BattlerSlot) {}
    virtual void refreshMorph(BattleState&, BattlerSlot) {}
    virtual void checkNearFatal(BattleState&, BattlerSlot) {}

    // Run down the Morph meter of the morphed battler on every time update.
    virtual void tickMorph(BattleState&, BattlerSlot) {}

    // Put on every battler the statuses waiting to be set (Battler::statusesToSet — at the
    // battle's start and at a formation change, the statuses its record starts it with) and take
    // off those waiting to be cleared.
    virtual void applyStatusChanges(BattleState&) {}

    // Get a battler's AI ready from its script (Battler::aiScript): where its turns and its
    // counterattacks begin, and whether it has any counterattacks (Battler::hasCounterScript).
    // It runs when a monster is loaded and when a scripted battle seats a party member with a
    // script.
    virtual void initAi(BattleState&, BattlerSlot) {}

    // Choose the attack a menu choice comes down to: the step of the dance a dancer dances
    // (Battler::dance), the attack of the monster a character rages as (Battler::fightsAs), and the
    // esper a slot reel's "summon" outcome calls. Each returns `chosen` by default.
    virtual AttackId chooseDanceStep(BattleState&, BattlerSlot /*dancer*/, AttackId chosen) { return chosen; }
    virtual AttackId chooseRageAttack(BattleState&, BattlerSlot /*rager*/, AttackId chosen) { return chosen; }
    virtual AttackId chooseRandomEsper(BattleState&, BattlerSlot /*caster*/, AttackId chosen) { return chosen; }

    // Play the battle's end on, once it has an outcome — the victory and its rewards, the defeat, or a
    // final-battle stage's close — to the next battle script it asks for. BattleSim calls it on every
    // tick the presentation is idle, from the tick the outcome is found, and hands the party back once it
    // returns true: when the end has nothing left to play. Returns true by default.
    virtual bool continueBattleEnd(BattleState&, const BattleOutcome&) { return true; }
};

// An executor that does nothing.
using NullExecutor = ActionExecutor;

}  // namespace ostinato::battle
