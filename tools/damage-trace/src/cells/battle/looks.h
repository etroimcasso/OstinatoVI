// The graphics program's cells the party's looks are kept in: the sheet loaded for each party slot, its
// Clear look, the vanish fade's counts, and the two turns that step through the slots.
//
// The addresses are $7E:xxxx cells in namespace cells: a file that names them says
// `using namespace cells;` inside ostinato::trace. Line numbers are btlgfx/btlgfx_main.asm's.
#pragma once

#include <cstdint>

#include "cells/damage/per_target.h"

namespace ostinato::trace::cells {

// $98, the interrupt's frame counter (:1774): the slot after its low two bits is the one whose vanish fade
// counts on the frame (UpdateCharPal :6441-6445).
inline constexpr std::uint32_t kLooksFrameCounter = kWorkRam + 0x0098;
// $61CD + 32 × slot: what is left of the slot's vanish fade (:6454-6459, :6760, :6773).
inline constexpr std::uint32_t kVanishFadeLeft = kWorkRam + 0x61CD;
inline constexpr std::uint32_t kCharacterGraphicsData = 32;
// $7B6A: a vanish fade is under way (:6753-6755, :6765-6767; cleared :6459).
inline constexpr std::uint32_t kVanishFading = kWorkRam + 0x7B6A;
// $7B6C + slot: the graphics whose sheet is loaded for the slot (:8239, :6719, :6731, :6741).
inline constexpr std::uint32_t kSheetLoaded = kWorkRam + 0x7B6C;
// $7B70 + slot: the slot's sheet is redrawn in the Clear look (:6759, :6772).
inline constexpr std::uint32_t kClearLook = kWorkRam + 0x7B70;
// $7B78: the slot the next look refresh is for, in its low two bits (:6701-6702, :6784).
inline constexpr std::uint32_t kNextLookSlot = kWorkRam + 0x7B78;

}  // namespace ostinato::trace::cells
