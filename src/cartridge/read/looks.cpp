#include "cartridge/read/looks.h"

#include <cstdint>

#include "battle/battler_set.h"
#include "ostinato/character_gfx_id.h"

#include "cartridge/cells/battle/looks.h"
#include "cartridge/read/reads.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;

battle::PartyLooks looksOn(retropp::Vm& vm) {
    // The graphics byte of a member with no graphics, for which no sheet is loaded (LoadCharGfx :8512-8514).
    constexpr std::uint8_t kNoGraphics = 0xFF;
    constexpr std::uint8_t kSlotBits = battle::kPartySlots - 1;
    battle::PartyLooks looks;
    for (std::uint32_t slot = 0; slot < battle::kPartySlots; ++slot) {
        battle::PartyMemberLook& look = looks.members[slot];
        const std::uint8_t loaded = byteAt(vm, kSheetLoaded + slot);
        if (loaded != kNoGraphics) {
            look.sheetLoaded = static_cast<CharacterGfxId>(loaded);
        }
        look.clearLook = byteAt(vm, kClearLook + slot) != 0;
        look.vanishFadeLeft = byteAt(vm, kVanishFadeLeft + kCharacterGraphicsData * slot);
    }
    looks.vanishFading = byteAt(vm, kVanishFading) != 0;
    looks.nextLookSlot = static_cast<std::uint8_t>(byteAt(vm, kNextLookSlot) & kSlotBits);
    looks.fadeTurn = static_cast<std::uint8_t>((byteAt(vm, kLooksFrameCounter) + 1) & kSlotBits);
    return looks;
}

}  // namespace ostinato::cartridge
