// The field's party played and each record's party byte, laid from the party.

#include "cartridge/lay/state_layer.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <type_traits>
#include <variant>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/attack.h"
#include "battle/battle_inventory.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "data/ai_scripts.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/status_set.h"

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

void StateLayer::writePartyMembership(const game::Party& party) {
    writeByte(kPartyPlayed, party.currentParty);
    for (std::size_t record = 0; record < game::kCharacterRecords; ++record) {
        writeByte(kPartyBytes + static_cast<std::uint32_t>(record), party.membership[record].byte());
    }
}

}  // namespace ostinato::cartridge
