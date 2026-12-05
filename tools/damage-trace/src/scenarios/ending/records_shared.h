// A character record and its spell list as the cartridge's bytes: shared with the rewards, the battle's
// end and the cartridge's side of the records, in namespace detail.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "game/character_record.h"
#include "ostinato/character_prop_id.h"

#include "cells/ending/records.h"

namespace ostinato::trace::detail {

using namespace cells;

std::uint32_t recordAt(std::size_t index);

std::uint32_t spellListAt(CharacterPropId actor);

// A character record's 37 bytes, as the cartridge keeps them, and the record 37 bytes hold, the two boosts
// out of the top of its maximum HP and MP words.
std::array<std::uint8_t, kRecordSize> recordBytes(const game::CharacterRecord& record);
game::CharacterRecord recordFromBytes(std::span<const std::uint8_t> bytes);

}  // namespace ostinato::trace::detail
