// The field's cells a battle's start reads: the formation asked for, the battle switches, the inventory, and a
// colosseum match.
//
// The addresses are $7E:xxxx cells in namespace cells: a file that names them says `using namespace cells;`
// inside ostinato::cartridge.
#pragma once

#include <cstdint>

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"

namespace ostinato::cartridge::cells {

// The field's cells a battle's start reads (battle/battle_main.asm InitBattle :6053-6195 and the
// routines it calls): the formation asked for, the background and the field's flags (:6078,
// LoadBattleProp :7940-7992); the play clock's frames (:6088); the frame count the clock's first
// update waits on (UpdateBattleTime :2675-2681); the byte above the random numbers' position, which
// the Chain Saw's roll reads (Rand :12378-12384 from ToolsEffect_03 :7127); the battle settings — wait mode and
// speed, the gauge, the spell order (:6108-6123, :14101); the battle switches (:6083-6087); the story's
// flags for Shadow and Gau (:7775, :11958); the party played (:7761); the inventory (InitInventory
// :13911-13956); the play time at the last save (:14189-14191); and a colosseum match or the final
// battle's line of fighters (InitParty :7724-7756, InitMonsters :7697).
inline constexpr std::uint32_t kFieldFormation = kWorkRam + 0x11E0;
inline constexpr std::uint32_t kFieldSwitches = kWorkRam + 0x1DC9;
inline constexpr std::uint32_t kFieldItems = kWorkRam + 0x1869;
inline constexpr std::uint32_t kFieldQuantities = kWorkRam + 0x1969;
inline constexpr std::uint32_t kColosseumWager = kWagerCell;
inline constexpr std::uint32_t kColosseumOpponent = kWorkRam + 0x0206;
inline constexpr std::uint32_t kColosseumPrize = kPrizeCell;
inline constexpr std::uint32_t kColosseumFighter = kWorkRam + 0x0208;
// The field's background word, which the graphics program's opening copies into the background shown
// (kBackgroundShown, InitBattleGfx :2247-2248).
inline constexpr std::uint32_t kFieldBackground = kWorkRam + 0x11E2;

}  // namespace ostinato::cartridge::cells
