// The bytes past the party's records in work RAM's second bank, read off a machine running the cartridge: the
// record a slot no record holds is refreshed from and written back to, the bytes of the record below the first a
// refresh reads, and the upper planes of the equipment rows (battle/past_the_records.h).
//
//     const battle::PastTheRecords past = cartridge::pastTheRecordsOn(machine.vm());
#pragma once

#include "retropp/vm.h"

#include "battle/past_the_records.h"

namespace ostinato::cartridge {

[[nodiscard]] battle::PastTheRecords pastTheRecordsOn(retropp::Vm& vm);

}  // namespace ostinato::cartridge
