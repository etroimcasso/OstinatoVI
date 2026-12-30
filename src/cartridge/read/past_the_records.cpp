#include "cartridge/read/past_the_records.h"

#include <cstdint>
#include <span>
#include <vector>

#include "game/character_record.h"
#include "ostinato/item_id.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/read/reads.h"

namespace ostinato::cartridge {

using namespace cells;

battle::PastTheRecords pastTheRecordsOn(retropp::Vm& vm) {
    battle::PastTheRecords past;
    const std::vector<std::uint8_t> record = bytesAt(vm, kRecordForNoRecord, kRecordSize);
    past.recordForNoRecord = game::recordFromBytes(std::span<const std::uint8_t>(record));
    past.weaponBelowTheFirst = static_cast<ItemId>(byteAt(vm, kWeaponBelowTheFirst));
    past.maxHpHighByteBelowTheFirst = byteAt(vm, kMaxHpHighByteBelowTheFirst);
    past.maxMpHighByteBelowTheFirst = byteAt(vm, kMaxMpHighByteBelowTheFirst);
    for (std::uint32_t byte = 0; byte < past.upperPlanesOfTheEquipmentRows.size(); ++byte) {
        past.upperPlanesOfTheEquipmentRows[byte] = byteAt(vm, kUpperPlanesOfTheEquipmentRows + byte);
    }
    return past;
}

}  // namespace ostinato::cartridge
