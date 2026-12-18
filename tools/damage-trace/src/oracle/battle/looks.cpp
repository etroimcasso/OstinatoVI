// The party's sheets and looks on the cartridge's side of a whole battle: the graphics program's own
// routines, run where the graphics program runs them.

#include "oracle/damage_oracle.h"

#include <array>
#include <cstdint>

#include "retropp/memory_region.h"

#include "battle/battler_set.h"
#include "battle/party_looks.h"
#include "ostinato/character_gfx_id.h"

#include "cartridge/cells/battle/looks.h"
#include "cartridge/routines.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;

void DamageOracle::openTheLooks() {
    writeByte(kLooksFrameCounter, 0);
    writeByte(kVanishFading, 0);
    writeByte(kNextLookSlot, 0);
    const std::array<std::uint8_t, battle::kPartySlots> cleared{};
    writeBytes(retropp::MemoryRegion{.at = kSheetLoaded, .size = battle::kPartySlots}, cleared);
    writeBytes(retropp::MemoryRegion{.at = kClearLook, .size = battle::kPartySlots}, cleared);
    cutTheVanishFades();
    copyStatusesForGraphics_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    loadThePartysSheets();
    // InitCharGfx steps the frame counter back one, then forward one after each slot's round (:8492-8499).
    writeByte(kLooksFrameCounter, static_cast<std::uint8_t>(readByte(kLooksFrameCounter) - 1));
    for (int slot = 0; slot < battle::kPartySlots; ++slot) {
        updateCharPal_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
        refreshALook_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
        writeByte(kLooksFrameCounter, static_cast<std::uint8_t>(readByte(kLooksFrameCounter) + 1));
    }
    refreshALook();
}

void DamageOracle::loadThePartysSheets() {
    initCharGfxMain_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
}

void DamageOracle::cutTheVanishFades() {
    for (std::uint32_t slot = 0; slot < battle::kPartySlots; ++slot) {
        writeByte(kVanishFadeLeft + kCharacterGraphicsData * slot, 0);
    }
}

void DamageOracle::countTheVanishFade() {
    updateCharPal_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    writeByte(kLooksFrameCounter, static_cast<std::uint8_t>(readByte(kLooksFrameCounter) + 1));
}

void DamageOracle::refreshALook() {
    copyStatusesForGraphics_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    refreshALook_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
}

battle::PartyLooks DamageOracle::looksAsTheyStand() {
    // The graphics byte of a member with no graphics, for which no sheet is loaded (LoadCharGfx :8512-8514).
    constexpr std::uint8_t kNoGraphics = 0xFF;
    constexpr std::uint8_t kSlotBits = battle::kPartySlots - 1;
    battle::PartyLooks looks;
    for (std::uint32_t slot = 0; slot < battle::kPartySlots; ++slot) {
        battle::PartyMemberLook& look = looks.members[slot];
        const std::uint8_t loaded = readByte(kSheetLoaded + slot);
        if (loaded != kNoGraphics) {
            look.sheetLoaded = static_cast<CharacterGfxId>(loaded);
        }
        look.clearLook = readByte(kClearLook + slot) != 0;
        look.vanishFadeLeft = readByte(kVanishFadeLeft + kCharacterGraphicsData * slot);
    }
    looks.vanishFading = readByte(kVanishFading) != 0;
    looks.nextLookSlot = static_cast<std::uint8_t>(readByte(kNextLookSlot) & kSlotBits);
    looks.fadeTurn = static_cast<std::uint8_t>((readByte(kLooksFrameCounter) + 1) & kSlotBits);
    return looks;
}

}  // namespace ostinato::trace
