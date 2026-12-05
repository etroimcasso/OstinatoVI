// A battler's advance wait ending as a case: a loop step's state with the battler just taken from the
// front of the advance-wait line, and the port's run of it (battle::startAdvanceWait()).
//
//     const trace::StanceCase c{.step = step, .actor = BattlerSlot::character(0)};
//     const trace::PortStance port = trace::portStance(c);   // the state after, and the ready stance's script
//
// The cartridge's run of the same case is DamageOracle::stance(); DamageOracle::checkStance() sets the two
// side by side.
#pragma once

#include <string>
#include <vector>

#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"

#include "scenarios/battle/battle_draw.h"

namespace ostinato::trace {

struct StanceCase {
    LoopStep step;
    battle::BattlerSlot actor = battle::BattlerSlot::character(0);
};

// The port's run: the state after startAdvanceWait() and the script it asked to play, none when it asked
// for none.
struct PortStance {
    battle::BattleState state;
    std::vector<battle::BattleScriptCommand> script;
};
[[nodiscard]] PortStance portStance(const StanceCase& c);

[[nodiscard]] std::string describe(const StanceCase& c);

}  // namespace ostinato::trace
