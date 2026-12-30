// The battle's ActionExecutor: it carries out every action the battle core runs, aims commands,
// chooses for the battlers no one chooses for, and keeps the command menu up to date.
//
//     AttackHooks hooks;                    // damage, statuses and effects plug in here
//     CommandExecutor executor(hooks, cartridge.text, cartridge.monsterSprites);
//     BattleSim battle(start, party, switches, cartridge.text, cartridge.monsterSprites, executor);
//
// execute() runs a battle command — startAttack(), then its body (runCommand() in
// battle/commands.h) — or one of the actions the battle takes on its own
// (battle/system_commands.h), and returns the battle script it wrote. A command action of one of
// the battle's own commands, which a party member's random pick makes, runs after startAttack()
// through the body of the action it stands for (ownActionOf()). A command past the battle's command
// bodies (jumpsPastTheCommandTable() in battle/past_a_table.h) runs nothing: the jump is recorded in
// BattleState::handedToTheCartridge and no script is returned. aim() sets up a command's
// attack, which loads its record and so sets the last record's physical flag, and chooses its
// targets when it was chosen without any. chooseAutomaticAction() and the
// three menu choosers are battle/automatic_actions.h. runAi() reads a battler's AI script on its
// turn, except that a berserk, confused, charmed or colosseum monster picks its own attack instead;
// runCounterAi() reads the script's counterattack part and initAi() readies the script
// (battle/ai.h). refreshCommandList() decides which of a party member's commands can be chosen
// (battle/command_menu.h). continueBattleEnd() plays the battle's outcome on, a part at a time: the
// win and its rewards, the loss, or a special ending (battle/battle_end.h).
//
// The level an action's attack is made at stays as BattleState::lastAttackLevel until an action makes
// another attack with a level of its own, or an equipment refresh writes it (applyEquipmentChanges());
// a condemned count that starts reads it. The attacker stat stays as BattleState::lastAttackStat the
// same way, and an attack whose setup chooses none, Possess's, is made with it.
//
// The text and the monster sprites are what a formation change needs to load and place the new
// monsters; they must outlive the executor.
//
// The behavior, and the line in the original each rule comes from, is specified in
// docs/contracts/battle_commands.md.
#pragma once

#include <optional>
#include <vector>

#include "battle/action_executor.h"
#include "battle/attack.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"

namespace ostinato::battle {

class CommandExecutor : public ActionExecutor {
public:
    CommandExecutor(AttackHooks& hooks, const TextCorpus& text, const MonsterSprites& sprites)
        : hooks_(hooks), text_(text), sprites_(sprites) {}

    std::vector<BattleScriptCommand> execute(BattleState& state, std::optional<BattlerSlot> actor,
                                             const Action& action) override;

    void aim(BattleState& state, BattlerSlot actor, CommandAction& command) override;

    void chooseAutomaticAction(BattleState& state, BattlerSlot actor) override;

    // A battler's AI script (battle/ai.h): its turn part on its turn (runAiTurn()), its counterattack
    // part when it answers an attack (runAiCounter()), and the script readied when the battler
    // takes its slot (readyAi()).
    void runAi(BattleState& state, BattlerSlot actor) override;
    void runCounterAi(BattleState& state, BattlerSlot actor, BattlerSet answering) override;
    void initAi(BattleState& state, BattlerSlot slot) override;

    void refreshCommandList(BattleState& state, BattlerSlot slot) override;

    // The statuses waiting on every battler take effect (applyStatusChanges() in battle/status.h).
    void applyStatusChanges(BattleState& state) override;

    // A near-fatal battler's relics cast their spells (nearFatalRelicSpells() in battle/status.h).
    void checkNearFatal(BattleState& state, BattlerSlot slot) override;

    // The links between battlers after each action (battle/links.h): a Control link is marked as
    // ending (endControlIfUnable()), a battler that fell or left lets go of its links
    // (releaseLinks()), and the Control links marked as ending are let go (releaseEndedControl()).
    void checkControl(BattleState& state, BattlerSlot slot) override;
    void releaseLinks(BattleState& state, BattlerSlot slot) override;
    void clearControl(BattleState& state, BattlerSlot slot) override;

    // Morph's meter (battle/morph.h): its menu after Morph or Revert (morphMenuChanged()), and the
    // meter running down on each time update (runDownMorph()).
    void refreshMorph(BattleState& state, BattlerSlot slot) override;
    void tickMorph(BattleState& state, BattlerSlot slot) override;

    AttackId chooseDanceStep(BattleState& state, BattlerSlot dancer, AttackId chosen) override;
    AttackId chooseRageAttack(BattleState& state, BattlerSlot rager, AttackId chosen) override;
    AttackId chooseRandomEsper(BattleState& state, BattlerSlot caster, AttackId chosen) override;

    // The battle's end, played on to its next script (continueBattleEnd() in battle/battle_end.h).
    bool continueBattleEnd(BattleState& state, const BattleOutcome& outcome) override;

private:
    // One of the actions the battle takes on its own, run with `attack` already started: a queued one,
    // or the one a command action of one of the battle's own commands stands for (ownActionOf()).
    void runOwnAction(BattleState& state, std::optional<BattlerSlot> actor, const Action& action,
                      AttackInFlight& attack, BattleScriptBuilder& script);

    AttackHooks& hooks_;
    const TextCorpus& text_;
    const MonsterSprites& sprites_;
};

}  // namespace ostinato::battle
