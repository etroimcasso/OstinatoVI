// A maximum raised by a boost.
#pragma once

#include "ostinato/max_boost.h"

namespace ostinato::battle {

// A maximum raised by a boost: 12.5%, 25% or 50% more, rounding down.
int boostedMaximum(int maximum, MaxBoost boost);

}  // namespace ostinato::battle
