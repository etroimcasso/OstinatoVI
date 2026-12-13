// The graphics program's cells that show the party as a scene sets it up: the slot shown as an enemy, the slots
// shown in the party, the HUD's lines, the cast's places and the slots with graphics. scene_init writes the first
// three and the places (_c2bd43, btlgfx_main.asm:41239-41362, with _c2be6e :41368-41459) and InitCharMenuOrder the
// lines and the slots with graphics (:2075-2127), at the opening and at every later final-battle stage.
//
// The addresses are $7E:xxxx cells in namespace cells: a file that names them says `using namespace cells;`
// inside ostinato::trace. Line numbers are btlgfx/btlgfx_main.asm's.
#pragma once

#include <cstdint>

#include "cells/damage/per_target.h"

namespace ostinato::trace::cells {

// $2F47: the bit of the party slot shown as an enemy, the last enemy entry the walk matched, or 0 (:41243,
// :41388-41391, :41433-41436).
inline constexpr std::uint32_t kSlotShownAsAnEnemy = kWorkRam + 0x2F47;
// $201D: bit k set for party slot k with a graphics index (:2090-2112).
inline constexpr std::uint32_t kSlotsWithGraphics = kWorkRam + 0x201D;
// $7E:6192: the four high bits set and bit k for party slot k shown in the party — the slots no matched entry
// names out of the party and that do not hold Kefka's last form, inverted (:41244, :41392-41396, :41437-41441,
// :41311-41330).
inline constexpr std::uint32_t kSlotsShownInTheParty = kWorkRam + 0x6192;
inline constexpr std::uint8_t kSlotsShownInThePartyHighBits = 0xF0;
// $7E:64D6-$64D9: the HUD's four lines, each the party slot shown on it in slot order, or $FF; all $FF when the
// setup hides the names (:2077-2126).
inline constexpr std::uint32_t kHudLineOrder = kWorkRam + 0x64D6;
inline constexpr std::uint32_t kHudLines = 4;
inline constexpr std::uint8_t kNoHudLine = 0xFF;
// $7E:6246 + 4 × slot and $7E:6248 + 4 × slot: the place the setup's cast stands party slot k on, its entry's x and
// y doubled, or $FFFF each where no matched entry gives a place (:41245-41252, :41397-41409, :41442-41451).
inline constexpr std::uint32_t kCastPositions = kWorkRam + 0x6246;
inline constexpr std::uint32_t kCastPositionBytes = 4;
inline constexpr std::uint16_t kNoCastPosition = 0xFFFF;

}  // namespace ostinato::trace::cells
