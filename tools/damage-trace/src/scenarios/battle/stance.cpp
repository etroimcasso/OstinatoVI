#include "scenarios/battle/stance.h"

#include <utility>
#include <variant>

#include "battle/action_executor.h"
#include "battle/battle_core.h"
#include "battle/battle_hooks.h"
#include "battle/battle_requests.h"
#include "battle/command_executor.h"
#include "data/monster_sprites.h"

#include "scenarios/common/report_text.h"

namespace ostinato::trace {

using namespace detail;

PortStance portStance(const StanceCase& c) {
    battle::BattleHooks hooks;
    const MonsterSprites sprites{};
    battle::CommandExecutor executor{hooks, noText(), sprites};
    PortStance port{.state = c.step.state, .script = {}};
    port.state.requests.clear();
    battle::startAdvanceWait(port.state, executor, c.actor);
    for (battle::BattleRequest& request : port.state.requests) {
        if (auto* script = std::get_if<battle::RunBattleScript>(&request)) {
            port.script = std::move(script->commands);
        }
    }
    return port;
}

std::string describe(const StanceCase& c) {
    const battle::BattleState& state = c.step.state;
    std::string text = slotText(c.actor) + " ends its advance wait; top slot targets " +
                       setText(state.topActionSlot.targets);
    text += state.topActionSlot.holder ? " held" : " free";
    return text;
}

}  // namespace ostinato::trace
