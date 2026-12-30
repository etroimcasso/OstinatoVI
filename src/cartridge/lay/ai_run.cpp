// Each battler's script places, laid from a battle: where its turn and counterattack parts start and where each
// goes on from.

#include "cartridge/lay/state_layer.h"

#include <cstdint>
#include <span>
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

AiScriptPlaces scriptPlacesOf(const battle::BattleState& state, battle::BattlerSlot slot, const ScriptPlaces& places) {
    const battle::Battler& battler = state.at(slot);
    const auto at = [&](const AiStep* step) -> std::uint16_t { return step == nullptr ? 0 : places.of(*step); };
    const auto part = [&](std::span<const AiStep> steps) -> std::uint16_t {
        return steps.empty() ? kNoPlace : places.of(steps.front());
    };
    return AiScriptPlaces{.turn = part(battler.turnScript),
                          .counter = part(battler.counterScript),
                          .turnSkipped = battler.turnResume.blocksSkipped,
                          .turnWaitPlace = at(battler.turnResume.at),
                          .counterSkipped = battler.counterResume.blocksSkipped,
                          .counterWaitPlace = at(battler.counterResume.at)};
}

void StateLayer::writeAiScriptCells(const battle::BattleState& state) {
    for (int index = 0; index < battle::kBattlerSlots; ++index) {
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
        const auto at = static_cast<std::uint32_t>(index * 2);
        const AiScriptPlaces places = scriptPlacesOf(state, slot, places_);
        writeWord(kTurnPlace + at, places.turn);
        writeWord(kCounterPlace + at, places.counter);
        writeByte(kTurnSkipped + at, places.turnSkipped);
        writeByte(kCounterSkipped + at, places.counterSkipped);
        writeWord(kTurnWaitPlace + at, places.turnWaitPlace);
        writeWord(kCounterWaitPlace + at, places.counterWaitPlace);
    }
}

}  // namespace ostinato::cartridge
