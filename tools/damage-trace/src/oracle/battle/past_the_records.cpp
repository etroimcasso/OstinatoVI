// The bytes past the party's records in work RAM's second bank, laid from a battle's state and read back.

#include "oracle/damage_oracle.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/past_the_records.h"
#include "ostinato/item_id.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/ending/records.h"
#include "scenarios/ending/records_shared.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace detail;

battle::PastTheRecords DamageOracle::readPastTheRecords() {
    // Read into a scenario, the cells are the scenario's, as laid ones are.
    for (std::uint32_t at = kRecordForNoRecord; at < kRecordForNoRecord + kRecordSize; ++at) {
        laidBeyond_.insert(at);
    }
    for (const std::uint32_t at : {kWeaponBelowTheFirst, kMaxHpHighByteBelowTheFirst, kMaxMpHighByteBelowTheFirst}) {
        laidBeyond_.insert(at);
    }
    for (std::uint32_t byte = 0; byte < battle::kUpperPlaneBytesOfTheEquipmentRows; ++byte) {
        laidBeyond_.insert(kUpperPlanesOfTheEquipmentRows + byte);
    }
    return pastTheRecordsAsTheyStand();
}

battle::PastTheRecords DamageOracle::pastTheRecordsAsTheyStand() {
    battle::PastTheRecords past;
    const std::vector<std::uint8_t> record =
        machine_.read(retropp::MemoryRegion{.at = kRecordForNoRecord, .size = kRecordSize});
    past.recordForNoRecord = recordFromBytes(std::span<const std::uint8_t>(record));
    past.weaponBelowTheFirst = static_cast<ItemId>(readByte(kWeaponBelowTheFirst));
    past.maxHpHighByteBelowTheFirst = readByte(kMaxHpHighByteBelowTheFirst);
    past.maxMpHighByteBelowTheFirst = readByte(kMaxMpHighByteBelowTheFirst);
    for (std::uint32_t byte = 0; byte < past.upperPlanesOfTheEquipmentRows.size(); ++byte) {
        past.upperPlanesOfTheEquipmentRows[byte] = readByte(kUpperPlanesOfTheEquipmentRows + byte);
    }
    return past;
}

}  // namespace ostinato::trace
