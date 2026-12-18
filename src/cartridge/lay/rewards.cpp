// The party laid into its cells as the cartridge keeps it.

#include "cartridge/lay/state_layer.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "battle/rewards.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"

#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/lay/party.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

void StateLayer::writeParty(const PartyCells& cells) {
    for (const PartyCell& cell : partyImage(cells)) {
        writeByte(cell.at, cell.value);
    }
}

}  // namespace ostinato::cartridge
