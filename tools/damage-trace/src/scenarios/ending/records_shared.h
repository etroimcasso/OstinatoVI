// Where a character record and its spell list lie in the cartridge's memory, and a record's bytes form:
// shared with the rewards, the battle's end and the cartridge's side of the records, in namespace detail.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "game/character_record.h"
#include "ostinato/character_prop_id.h"

#include "cartridge/cells/ending/records.h"
#include "cartridge/lay/party.h"

namespace ostinato::trace::detail {

using namespace cartridge::cells;

using cartridge::detail::recordAt;
using cartridge::detail::spellListAt;

// A character record's 37 bytes, as the cartridge keeps them, and the record 37 bytes hold: the port's own
// (game/character_record.h).
using game::recordBytes;
using game::recordFromBytes;

}  // namespace ostinato::trace::detail
