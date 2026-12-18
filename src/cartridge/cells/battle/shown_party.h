// The graphics program's cells that show the party as a scene sets it up: the slot shown as an enemy, the slots
// shown in the party, the HUD's lines, the cast's places, the slots with graphics and the background shown.
// scene_init writes the first three, the places and the background its setup names (_c2bd43,
// btlgfx_main.asm:41239-41362, with _c2be6e :41368-41459) and InitCharMenuOrder the lines and the slots with graphics
// (:2075-2127), at the opening and at every later final-battle stage.
//
// The addresses are $7E:xxxx cells in namespace cells: a file that names them says `using namespace cells;`
// inside ostinato::cartridge. Line numbers are btlgfx/btlgfx_main.asm's.
#pragma once

#include <cstdint>

#include "cartridge/cells/damage/per_target.h"

namespace ostinato::cartridge::cells {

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
// $7E:ECB8: the background shown, a word whose low byte is the background. The opening copies the battle's word,
// $11E2 (InitBattleGfx :2247-2248); scene_init writes its setup's over it with the high byte zeroed when the setup
// names one (:41261-41265); the final battle's next stage steps the low byte by one (_c19275 :22044); the Dance
// command's animation writes the dance's background unless DanceNoChangeBGTbl keeps the one shown (CmdAnim_13
// :27728-27738, land_nor_chg :27699); and battle animation command $C7/$0A writes the event script's byte
// (EventAnimCmd_0a :41874-41881). The sheets' load reads it for the Magitek train (InitCharGfxMain :8205-8208).
inline constexpr std::uint32_t kBackgroundShown = kWorkRam + 0xECB8;

}  // namespace ostinato::cartridge::cells
