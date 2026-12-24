// The battle as the picture reads it (battle::ShownBattle), read off a machine running the cartridge's battle
// program: every field from the cells the battle program and the graphics program keep it in, where the port lays
// its own state for a battle kept in step (cartridge/lay/state_layer.h).
//
//     const battle::ShownBattle shown = cartridge::shownBattleFrom(run.machine(), start.version, run.ending());
//
// Two fields are not cells: the cartridge's version, which the caller knows from the image it hosts, and the
// outcome whose ending is playing, which the end check decides (BattleRun::ending()). A party member's record is
// the one among the sixteen its record offset names; an offset past the sixteen, or between two of them, names
// none.
#pragma once

#include <optional>

#include "battle/battle_state.h"
#include "battle/shown_battle.h"
#include "cartridge/machine.h"
#include "ostinato/game_version.h"

namespace ostinato::cartridge {

[[nodiscard]] battle::ShownBattle shownBattleFrom(Machine& machine, GameVersion version,
                                                  const std::optional<battle::BattleOutcome>& endingPlayed);

}  // namespace ostinato::cartridge
