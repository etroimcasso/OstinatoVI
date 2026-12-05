// A maximum raised by a boost, and the two bits a character record keeps a boost in.
#pragma once

#include <cstdint>

#include "ostinato/max_boost.h"

namespace ostinato::battle {

// A maximum raised by a boost: 12.5%, 25% or 50% more, rounding down.
int boostedMaximum(int maximum, MaxBoost boost);

// The boost a character record keeps in the top two bits of its maximum HP and maximum MP, as the battle
// reads them: the two bits as a number, 0 none, 1 25%, 2 50%, 3 12.5%.
MaxBoost boostInARecordsMaximum(std::uint8_t topBits);

// The two bits a record keeps for `boost`, the other way round.
std::uint8_t topBitsOfARecordsMaximum(MaxBoost boost);

}  // namespace ostinato::battle
