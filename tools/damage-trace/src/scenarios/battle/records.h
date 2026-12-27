// The records a party member's battle menu hands the battle program, drawn by what the member's own lists
// hold: a command its menu can choose, and the spell, item, esper, dance or rage that command takes from
// them.
//
//     std::mt19937 rng{seed};
//     const LoopStep step = drawLoopStep(rng, text, sprites, noDanceBackground, cartridge);
//     if (const std::optional<battle::PlayerAction> record =
//             drawPlayerRecord(rng, step.state, battle::BattlerSlot::character(0))) {
//         state.chosenActions.push_back(*record);
//     }
//
// A record these lists allow is one the battle program takes in, whether or not the menu's own screens
// could have made it: what the menu offers on each screen is the menu's to decide.
#pragma once

#include <optional>
#include <random>

#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/player_intake.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"

namespace ostinato::trace {

// One record for the party member in `member`, as its lists allow it:
//   - the command, one of its menu's rows that can be chosen (MenuCommand::usable);
//   - for Magic, a spell from its list it can cast; for X-Magic two of them, each with its own targets; for
//     Lore a lore it can cast, by its place among the lores;
//   - for Summon its esper, or AttackId::NONE for the one it has equipped (one in two);
//   - for Item and Throw an item from the battle inventory, and for Tools a tool from it (any tool when it
//     holds none);
//   - for Dance and Rage a dance or a monster by its id, or AttackId::NONE for one at random (one in two);
//   - for Slot a reel's outcome, 0-7, the two Joker Dooms among them;
//   - for Blitz, Bushido and Magitek a technique 0-7, known or not;
//   - for Summon, Lore, Magitek, Blitz and Bushido, one in eight, any byte, so the count from the command's
//     base runs past the last attack;
//   - for every other command any byte;
//   - the targets none (one in four), one battler present, or every battler present on one side.
// Nothing when no row of its menu can be chosen, or the row drawn needs a spell and none can be cast.
[[nodiscard]] std::optional<battle::PlayerAction> drawPlayerRecord(std::mt19937& rng, const battle::BattleState& state,
                                                                   battle::BattlerSlot member);

// One record for the party member in `member` carrying `command`, with `attack` where it is given and otherwise the
// attack drawPlayerRecord() draws for the command, and its targets drawn as drawPlayerRecord() draws them; X-Magic's
// second spell is drawn as well. Nothing when no row of the member's menu holds the command and can be chosen, or the
// command needs a spell and none can be cast.
[[nodiscard]] std::optional<battle::PlayerAction> drawPlayerRecordOf(std::mt19937& rng, const battle::BattleState& state,
                                                                     battle::BattlerSlot member, BattleCommandId command,
                                                                     std::optional<AttackId> attack = std::nullopt);

// Targets for a record or an action: none (one in four), one battler present, or every battler present on one
// side.
[[nodiscard]] battle::BattlerSet drawRecordTargets(std::mt19937& rng, const battle::BattleState& state);

}  // namespace ostinato::trace
