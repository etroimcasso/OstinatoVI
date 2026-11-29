// A battle command's body run alone on a loop step of a drawn battle: the cases, the port's side of each,
// and the rows of the sweep's reach table.
//
//     std::mt19937 rng{seed};
//     const CommandCase c = drawCommandCase(rng, text, sprites, cartridge, kCommandsWithAnAttackOfTheirOwn);
//     const std::string parted = oracle.checkCommand(c);   // the cartridge's body against portCommand()
#pragma once

#include <array>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/rom_reader.h"
#include "battle/actions.h"
#include "battle/attack.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "ostinato/battle_command_id.h"

#include "scenarios/battle/battle_draw.h"

namespace ostinato::trace {

// The commands whose bodies make an attack of their own choosing: a spell, a skill, an item, a dance, a
// rage, a jump, a sketch or a monster's attack under Control; and the command $1E, which casts a lore with
// the roulette's cursor after it.
inline constexpr std::array<BattleCommandId, 19> kCommandsWithAnAttackOfTheirOwn{{
    BattleCommandId::MAGIC,   BattleCommandId::X_MAGIC, BattleCommandId::LORE,    BattleCommandId::MAGITEK,
    BattleCommandId::SUMMON,  BattleCommandId::SLOT,    BattleCommandId::HEALTH,  BattleCommandId::SHOCK,
    BattleCommandId::ITEM,    BattleCommandId::THROW,   BattleCommandId::TOOLS,   BattleCommandId::DANCE,
    BattleCommandId::BLITZ,   BattleCommandId::BUSHIDO, BattleCommandId::JUMP,    BattleCommandId::RAGE,
    BattleCommandId::SKETCH,  BattleCommandId::CONTROL, battle::kRouletteCommand,
}};

// A command about to run, as the battle program holds it once the action is at the top of the queue and
// InitPlayerAction has read it: the step it runs on, who makes it, and the command with its attack, its
// targets and its cost.
struct CommandCase {
    LoopStep step;
    battle::BattlerSlot actor = battle::BattlerSlot::character(0);
    battle::CommandAction command;
};

// One case drawn over drawLoopStep()'s state, its command one of `commands`, each as likely:
// - the actor a party member seated and standing with the command in its menu, or, for Magic and Lore, one
//   case in four a monster present whose script lists an attack made as the command (commandForAttack()),
//   with that attack: the monsters' scripts list no attack made as any other of these commands;
// - one party member in sixteen an Imp, its command one an Imp may use;
// - the attack what the command makes, within the game's ranges: a spell or lore from the member's list or
//   any, with its MP met but one case in eight; the esper equipped, or Palidor one case in eight; a slot reel's spell or esper; an item from
//   the inventory, kept in hand one case in two; a dance or a rage named, or none and the last one's; a
//   Blitz known, or none; a Bushido technique, Retort up or not; a spear or a Dragon Horn on a jumper; a
//   monster to sketch; a monster held by Control, or none;
// - targets as the command's targeting allows, or none for the body to aim.
[[nodiscard]] CommandCase drawCommandCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                          const assets::HiRomImage& cartridge, std::span<const BattleCommandId> commands);

// The port's command over the case (battle::CommandExecutor::execute()), the action's scratch cleared first
// as running an action clears it: the state after it, and the script it wrote.
struct PortCommand {
    battle::BattleState state;
    std::vector<battle::BattleScriptCommand> script;
};
[[nodiscard]] PortCommand portCommand(const CommandCase& c);

[[nodiscard]] std::string describe(const CommandCase& c);

// The rows of the sweep's reach table: one per command of kCommandsWithAnAttackOfTheirOwn, then the branches
// their bodies take; and the rows a case reaches.
[[nodiscard]] std::span<const std::string_view> commandReachRows();
[[nodiscard]] std::vector<std::string_view> commandReached(const CommandCase& c);

}  // namespace ostinato::trace
