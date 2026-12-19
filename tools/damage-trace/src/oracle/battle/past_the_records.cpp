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
#include "cartridge/read/past_the_records.h"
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

battle::PastTheRecords DamageOracle::pastTheRecordsAsTheyStand() { return cartridge::pastTheRecordsOn(machine_); }

}  // namespace ostinato::trace
