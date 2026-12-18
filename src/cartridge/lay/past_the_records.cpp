// The bytes past the party's records in work RAM's second bank, laid from a battle's state.

#include "cartridge/lay/state_layer.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/past_the_records.h"
#include "ostinato/item_id.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/ending/records.h"

namespace ostinato::cartridge {

using namespace cells;
using game::recordBytes;

void StateLayer::writePastTheRecords(const battle::PastTheRecords& past) {
    const std::array<std::uint8_t, kRecordSize> record = recordBytes(past.recordForNoRecord);
    cells_.layPastTheBattlesCells(kRecordForNoRecord, record);
    const auto lay = [&](std::uint32_t at, std::uint8_t value) {
        const std::array<std::uint8_t, 1> byte{value};
        cells_.layPastTheBattlesCells(at, byte);
    };
    lay(kWeaponBelowTheFirst, static_cast<std::uint8_t>(past.weaponBelowTheFirst));
    lay(kMaxHpHighByteBelowTheFirst, past.maxHpHighByteBelowTheFirst);
    lay(kMaxMpHighByteBelowTheFirst, past.maxMpHighByteBelowTheFirst);
    for (std::uint32_t byte = 0; byte < past.upperPlanesOfTheEquipmentRows.size(); ++byte) {
        lay(kUpperPlanesOfTheEquipmentRows + byte, past.upperPlanesOfTheEquipmentRows[byte]);
    }
}

}  // namespace ostinato::cartridge
