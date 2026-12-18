// The graphics program's cells the party's looks are kept in: the sheet loaded for each party slot, its
// Clear look, the vanish fade's counts, and the two turns that step through the slots.
//
// The addresses are $7E:xxxx cells in namespace cells: a file that names them says
// `using namespace cells;` inside ostinato::cartridge. Line numbers are btlgfx/btlgfx_main.asm's.
#pragma once

#include <cstdint>

#include "cartridge/cells/damage/per_target.h"

namespace ostinato::cartridge::cells {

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

// The party block, $2EAE + 32 × slot, which the start fills $FF (battle/battle_main.asm InitBattle :6061-6067). The
// battle program writes four of its parts: the graphics index (a record match, InitParty :7883-7887, and a Moogle
// Suit's wearer, UpdateEquipBattle :6738-6745), the six name bytes and the actor (a record match, :7889-7899), and
// the row, $20 for the back row or 0, as the battle type is applied (:7594-7606). The graphics program rewrites a
// nonzero row 1 as it loads the sheets (InitCharGfxMain :8279-8334) and toggles it as the Row command's animation
// plays (CmdAnim_14 :27195-27197) and at animation command $80/$54 (:30668-30670); it writes the place flag
// (scene_init :41294-41310). The rest is the graphics program's own.
inline constexpr std::uint32_t kPartyBlock = kWorkRam + 0x2EAE;
inline constexpr std::uint32_t kPartyBlockBytes = 32;
inline constexpr std::uint32_t kPartyBlockName = 1;
inline constexpr std::uint32_t kPartyBlockNameBytes = 6;
inline constexpr std::uint32_t kPartyBlockRow = 23;
inline constexpr std::uint32_t kPartyBlockActor = 24;
// The place flag: 1 where the setup's cast gives the slot a place, else 0.
inline constexpr std::uint32_t kPartyBlockPlaced = 25;
// The row as the graphics program keeps it once the sheets are loaded: bit 0 set for the back row.
inline constexpr std::uint8_t kPartyBlockBackRow = 0x01;
// What the battle program writes into a part no record match reached: the start's fill.
inline constexpr std::uint8_t kPartyBlockFill = 0xFF;
// $2F2E, after the block: 0 for the command window's Window setting, the start's fill $FF for Short (InitBattle
// :6108-6110).
inline constexpr std::uint32_t kCommandWindowSetting = kWorkRam + 0x2F2E;

}  // namespace ostinato::cartridge::cells
