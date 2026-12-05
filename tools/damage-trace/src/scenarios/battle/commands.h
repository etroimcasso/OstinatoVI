// A battle command's body run alone on a loop step of a drawn battle: the cases, the port's side of each,
// and the rows of the sweep's reach table.
//
//     std::mt19937 rng{seed};
//     const CommandCase c = drawCommandCase(rng, text, sprites, noDanceBackground, cartridge, kCommandsWithAnAttackOfTheirOwn);
//     const std::string parted = oracle.checkCommand(c);   // the cartridge's body against portCommand()
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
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
#include "ostinato/battle_background_id.h"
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

// Every command with a body of its own: the 31 ids $00-$1E, in id order. Mimic's body ($12) does nothing.
inline constexpr std::array<BattleCommandId, 31> kCommandsWithABody = [] {
    std::array<BattleCommandId, 31> commands{};
    for (std::size_t id = 0; id < commands.size(); ++id) {
        commands[id] = static_cast<BattleCommandId>(id);
    }
    return commands;
}();

// A command about to run, as the battle program holds it once the action is at the top of the queue and
// InitPlayerAction has read it: the step it runs on, who makes it, and the command with its attack, its
// targets and its cost.
struct CommandCase {
    LoopStep step;
    battle::BattlerSlot actor = battle::BattlerSlot::character(0);
    battle::CommandAction command;
};

// One case drawn over drawLoopStep()'s state, its command one of `commands`, each as likely:
// - the actor a party member seated and standing with the command in its menu, or, one case in three, a
//   monster present: for Magic, Lore and Fight one whose script lists an attack made as the command
//   (commandForAttack()), with that attack; for Steal, Capture, GP Rain and Jump, the commands the monsters'
//   scripts name outright, any monster standing, with attack 0 as the script's command step leaves it. The
//   monsters' scripts make no other of these commands;
// - one party member in sixteen an Imp, its command one an Imp may use;
// - the attack what the command makes, within the game's ranges: a spell or lore from the member's list or
//   any, with its MP met but one case in eight; the esper equipped, or Palidor one case in eight; a slot
//   reel's spell or esper; an item from the inventory, kept in hand one case in two; a dance or a rage
//   named, or none and the last one's; one Dance in eight none and no last dance, with a step of any
//   dance; a Blitz known, or none; a Bushido technique, Retort up or not; a spear or a Dragon
//   Horn on a jumper; a monster to sketch; a monster held by Control, or none;
// - for Magic and X-Magic, the member Terra one case in eight, and Terra's scene asked for one case in two;
// - Umaro, for a Fight one case in four and for a Capture one case in two, taking an attack drawn among his
//   four: the relic it needs worn and the other one case in two, and the random numbers' position set so
//   that he takes it. A member made Terra or Umaro has the relics it wears written into its record and its
//   equipment worked out again from the record (battle::deriveEquipment(), battle::applyDerivedStats());
// - for any other Fight three cases in four the desperation attack's conditions met, the attack already
//   used one case in three, and otherwise the position set so that its draw succeeds or fails, each one
//   case in two;
// - for Revert, the member morphed one case in two;
// - targets as the command's targeting allows, or none for the body to aim.
[[nodiscard]] CommandCase drawCommandCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                          BattleBackgroundId noDanceBackground,
                                          const assets::HiRomImage& cartridge, std::span<const BattleCommandId> commands);

// A command drawn over `step` as drawCommandCase() draws a party member's, its command one of `commands`,
// made by `actor`, a party member seated and standing: the command put in its menu, the attack and what the
// body reads laid on it, the targets and the cost. Nothing when the step offers nothing to make the command
// with — no item for Item, Throw or Tools, no other rager to take a rage from, or a monster for Control to
// hold that is already held.
[[nodiscard]] std::optional<CommandCase> drawMemberCommand(std::mt19937& rng, LoopStep step, battle::BattlerSlot actor,
                                                           std::span<const BattleCommandId> commands);

// A case drawn for a row of the reach table, and whether it reached the row.
struct AimedCommandCase {
    CommandCase c;
    std::string_view row;
    bool reached = false;
};

// One case drawn as drawCommandCase() draws one, aimed at `row` (one of commandReachRows()): its command one
// of `commands` the row can hold, the actor a monster for a monster's row and a party member for a row only a
// party member's case reaches, and every choice the row names made its way — Palidor, a dance of the
// member's own or none, none with no last dance, a Blitz not known, Retort and its trigger, a spear or a Dragon Horn, a rage named or
// none, a monster held by Control, an Imp, Terra and her scene, MP short, targets left for the body, Umaro
// and the attack he takes, the desperation attack's conditions and its draw, a morph under way. Then drawn
// again whole — every draw from `rng`, in order — until commandReached() names the row, at most kAimTries
// times; when none does, the last drawn is the case, with `reached` false.
[[nodiscard]] AimedCommandCase drawAimedCommandCase(std::mt19937& rng, const TextCorpus& text,
                                                    const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                                    const assets::HiRomImage& cartridge,
                                                    std::span<const BattleCommandId> commands, std::string_view row);

// The port's command over the case (battle::CommandExecutor::execute()), the action's scratch cleared first
// as running an action clears it: the state after it, and the script it wrote.
struct PortCommand {
    battle::BattleState state;
    std::vector<battle::BattleScriptCommand> script;
};
[[nodiscard]] PortCommand portCommand(const CommandCase& c);

[[nodiscard]] std::string describe(const CommandCase& c);

// The attack Umaro takes under a Fight or a Capture (UmaroAttackTbl, battle/battle_main.asm:3493-3497), as
// the port's script shows it: his Storm is Magic's animation of Storm, his tackle and his throw animations of
// their own, and anything else his plain hit.
enum class UmaroAttackTaken : std::uint8_t { Fight, Tackle, Storm, Throw };
[[nodiscard]] UmaroAttackTaken umaroAttackTaken(const std::vector<battle::BattleScriptCommand>& script);

// The rows of the sweep's reach table: one per command of kCommandsWithABody, then the branches their bodies
// take; and the rows a case reaches.
[[nodiscard]] std::span<const std::string_view> commandReachRows();
[[nodiscard]] std::vector<std::string_view> commandReached(const CommandCase& c);

}  // namespace ostinato::trace
