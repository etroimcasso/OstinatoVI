// Each battler's script places, laid from a battle: where its turn and counterattack parts start and where each
// goes on from.

#include "cartridge/lay/state_layer.h"

#include <cstdint>
#include <string>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/ai.h"
#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "data/ai_scripts.h"
#include "data/char_ai.h"

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

void StateLayer::writeAiScriptCells(const battle::BattleState& state) {
    for (int index = 0; index < battle::kBattlerSlots; ++index) {
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
        const auto at = static_cast<std::uint32_t>(index * 2);
        const AiScriptPlaces places =
            scriptPlacesOf(state, slot, [&](const AiStep& step) { return cells_.placeOfScriptStep(step); });
        writeWord(kTurnPlace + at, places.turn);
        writeWord(kCounterPlace + at, places.counter);
        writeByte(kTurnSkipped + at, places.turnSkipped);
        writeByte(kCounterSkipped + at, places.counterSkipped);
        writeWord(kTurnWaitPlace + at, places.turnWaitPlace);
        writeWord(kCounterWaitPlace + at, places.counterWaitPlace);
    }
}

}  // namespace ostinato::cartridge
