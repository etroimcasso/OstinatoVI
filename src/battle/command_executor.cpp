#include "battle/command_executor.h"

#include <cstddef>
#include <optional>
#include <variant>

#include "battle/ai.h"
#include "battle/automatic_actions.h"
#include "battle/battle_end.h"
#include "battle/command_menu.h"
#include "battle/commands.h"
#include "battle/links.h"
#include "battle/morph.h"
#include "battle/past_a_table.h"
#include "battle/status.h"
#include "battle/system_commands.h"
#include "battle/targeting.h"
#include "data/battle_commands.h"
#include "ostinato/attack_flags.h"

namespace ostinato::battle {


std::vector<BattleScriptCommand> CommandExecutor::execute(BattleState& state, std::optional<BattlerSlot> actor,
                                                          const Action& action) {
    // The attack starts at the last attack's level and attacker stat: an action whose attack sets none
    // keeps them, and so does an action that makes no attack.
    AttackInFlight attack;
    attack.attackerLevel = state.lastAttackLevel;
    attack.attackerStat = state.lastAttackStat;
    BattleScriptBuilder script;
    if (const auto* command = std::get_if<CommandAction>(&action)) {
        if (!actor) {
            return {};
        }
        // A command past the battle's command bodies jumps into the middle of other code (battle/past_a_table.h):
        // the jump is recorded and nothing runs.
        if (jumpsPastTheCommandTable(command->command)) {
            state.handedToTheCartridge = JumpPastATable{.where = PastATable::Command,
                                                        .index = static_cast<std::uint8_t>(command->command)};
            return {};
        }
        attack = startAttack(*command);
        attack.attackerLevel = state.lastAttackLevel;
        attack.attackerStat = state.lastAttackStat;
        // One of the battle's own commands, picked at random, runs the body its own action runs.
        if (const std::optional<Action> own = ownActionOf(*command)) {
            runOwnAction(state, actor, *own, attack, script);
        } else {
            runCommand(state, hooks_, script, attack, *actor);
        }
    } else {
        runOwnAction(state, actor, action, attack, script);
    }
    if (attack.recordLoaded) {
        state.lastAttackPhysical = attack.record.traits.has(AttackTrait::PHYSICAL);
    }
    state.scratch.finalTargets = attack.scratch.currentTargets;
    state.lastAttackLevel = attack.attackerLevel;
    state.lastAttackStat = attack.attackerStat;
    state.awayFromTheFieldUnreachable = attack.scratch.awayFromTheFieldUnreachable;
    return script.take();
}

void CommandExecutor::runOwnAction(BattleState& state, std::optional<BattlerSlot> actor, const Action& action,
                                   AttackInFlight& attack, BattleScriptBuilder& script) {
    if (const auto* dot = std::get_if<DamageOverTime>(&action)) {
        attack.queuedCommand = kDamageOverTimeCommand;
        if (actor) {
            damageOverTime(state, hooks_, script, attack, *actor, dot->kind);
        }
    } else if (const auto* spell = std::get_if<SpellWithoutCaster>(&action)) {
        attack.queuedCommand = kSpellWithoutCasterCommand;
        spellWithoutCaster(state, hooks_, script, attack, spell->spell, spell->target);
    } else if (const auto* expired = std::get_if<StatusTimersExpired>(&action)) {
        attack.queuedCommand = kStatusTimersCommand;
        statusTimersExpire(state, hooks_, script, attack, *expired);
    } else if (std::holds_alternative<PartyEscape>(action)) {
        partyEscapes(state, *this, script);
    } else if (const auto* pose = std::get_if<ResetBattlePose>(&action)) {
        script.add(PoseReset{.battler = pose->character});
    } else if (const auto* seize = std::get_if<SeizeDrain>(&action)) {
        attack.queuedCommand = kSeizeDrainCommand;
        if (actor) {
            seizeDrain(state, hooks_, script, attack, *actor, seize->seized);
        }
    } else if (const auto* event = std::get_if<BattleEventAction>(&action)) {
        script.add(BattleEventPlays{.event = event->event});
    } else if (const auto* message = std::get_if<BattleMessageAction>(&action)) {
        script.add(BattleMessage{.message = message->message});
    } else if (const auto* change = std::get_if<FormationChange>(&action)) {
        formationChange(state, *this, script, *change, text_, sprites_);
    } else if (const auto* dialog = std::get_if<MonsterDialogAction>(&action)) {
        script.add(MonsterDialogShown{.dialog = dialog->dialog});
    } else if (const auto* visibility = std::get_if<MonsterVisibilityAction>(&action)) {
        setMonsterVisibility(state, script, *visibility);
    } else if (const auto* scanned = std::get_if<ScanAction>(&action)) {
        scan(state, scanned->target);
    } else if (const auto* animation = std::get_if<MonsterAnimationAction>(&action)) {
        script.add(MonsterAnimationPlays{.animation = animation->animation,
                                         .monsters = animation->monsters,
                                         .soundEffect = animation->soundEffect,
                                         .pan = animation->pan});
    } else if (const auto* variable = std::get_if<BattleVariableAction>(&action)) {
        attack.queuedCommand = kBattleVariableCommand;
        if (actor) {
            changeBattleVariable(state, *actor, *variable);
        }
    } else if (const auto* change = std::get_if<BattleSwitchAction>(&action)) {
        attack.queuedCommand = kBattleSwitchCommand;
        if (actor) {
            changeBattleSwitch(state, *actor, *change);
        }
    } else if (const auto* effect = std::get_if<AiEffectAction>(&action)) {
        attack.queuedCommand = kAiEffectCommand;
        if (actor) {
            runAiEffect(state, hooks_, script, attack, *actor, *effect);
        }
    }
}

void CommandExecutor::aim(BattleState& state, BattlerSlot actor, CommandAction& command) {
    if (!isMenuCommand(command.command)) {
        return;
    }
    AttackInFlight attack = startAttack(command);
    // The aim reaches the battlers away from the field as the last command left them reachable: every
    // command makes them unreachable as it starts, and an attack aimed at its own attacker makes them
    // reachable.
    attack.scratch.awayFromTheFieldUnreachable = state.awayFromTheFieldUnreachable;
    initTargeting(attack, command.command, command.attack);
    // Aiming a command loads its record, so the last attack's physical flag is the queued command's
    // from here, whether or not it already has targets.
    if (attack.recordLoaded) {
        state.lastAttackPhysical = attack.record.traits.has(AttackTrait::PHYSICAL);
    }
    attack.rules.keepTargetsThatAreGone = false;
    if (!command.targets.empty()) {
        return;
    }
    chooseTargets(state, attack, actor);
    command.targets = attack.targets;
}

void CommandExecutor::chooseAutomaticAction(BattleState& state, BattlerSlot actor) {
    battle::chooseAutomaticAction(state, *this, actor);
}

void CommandExecutor::runAi(BattleState& state, BattlerSlot actor) {
    if (actor.isMonster() && choosesItsOwnAttack(state, actor)) {
        chooseMonsterAction(state, *this, actor);
        return;
    }
    runAiTurn(state, *this, actor);
}

void CommandExecutor::runCounterAi(BattleState& state, BattlerSlot actor, BattlerSet answering) {
    runAiCounter(state, *this, actor, answering);
}

void CommandExecutor::initAi(BattleState& state, BattlerSlot slot) {
    readyAi(state, slot);
}

void CommandExecutor::refreshCommandList(BattleState& state, BattlerSlot slot) {
    refreshCommandMenu(state, slot);
}

void CommandExecutor::applyStatusChanges(BattleState& state) {
    battle::applyStatusChanges(state);
}

void CommandExecutor::checkNearFatal(BattleState& state, BattlerSlot slot) {
    nearFatalRelicSpells(state, slot);
}

void CommandExecutor::checkControl(BattleState& state, BattlerSlot slot) {
    endControlIfUnable(state, slot);
}

void CommandExecutor::releaseLinks(BattleState& state, BattlerSlot slot) {
    battle::releaseLinks(state, slot);
}

void CommandExecutor::clearControl(BattleState& state, BattlerSlot slot) {
    releaseEndedControl(state, slot);
}

void CommandExecutor::refreshMorph(BattleState& state, BattlerSlot slot) {
    morphMenuChanged(state, slot);
}

void CommandExecutor::tickMorph(BattleState& state, BattlerSlot slot) {
    runDownMorph(state, slot);
}

AttackId CommandExecutor::chooseDanceStep(BattleState& state, BattlerSlot dancer, AttackId) {
    return battle::chooseDanceStep(state, dancer);
}

AttackId CommandExecutor::chooseRageAttack(BattleState& state, BattlerSlot rager, AttackId) {
    return battle::chooseRageAttack(state, rager);
}

AttackId CommandExecutor::chooseRandomEsper(BattleState& state, BattlerSlot, AttackId) {
    return battle::chooseRandomEsper(state);
}

bool CommandExecutor::continueBattleEnd(BattleState& state, const BattleOutcome& outcome) {
    return battle::continueBattleEnd(state, *this, outcome);
}

}  // namespace ostinato::battle
