// The graphics program's cell that holds a menu opening back: while it is set, the graphics command that opens a
// party member's battle menu returns before it queues the member (BtlGfx_02 btlgfx/btlgfx_main.asm:463-465), and the
// menu queue update's calls make no push.
//
// The address is a $7E:xxxx cell in namespace cells: a file that names it says `using namespace cells;` inside
// ostinato::trace.
#pragma once

#include <cstdint>

#include "cartridge/cells/damage/per_target.h"

namespace ostinato::cartridge::cells {

// w7e628b: nonzero holds every menu opening back (:464-465; also read by _c102ca :560). The graphics program's start
// clears it with the rest of $6178-$8D12 (_c2d3d5 :43456-43460); two animations count it up (:30186, :38750).
inline constexpr std::uint32_t kMenuQueueGuard = kWorkRam + 0x628B;

}  // namespace ostinato::cartridge::cells
