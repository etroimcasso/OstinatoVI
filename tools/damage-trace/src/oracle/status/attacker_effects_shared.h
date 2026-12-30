// A params block read back from the cartridge's bytes, as the target effect, the cover, the whole attack and the
// special effects' replay read it, in namespace detail.
#pragma once

#include <cstdint>
#include <span>

#include "battle/battle_script.h"

#include "cartridge/read/params.h"

namespace ostinato::trace::detail {

// The flags, the attacker and the three battler sets a block's first eight bytes hold, and the whole block as an
// animation reads it (cartridge/read/params.h).
using cartridge::frameParamsFromBytes;
using cartridge::paramsFromBytes;

}  // namespace ostinato::trace::detail
