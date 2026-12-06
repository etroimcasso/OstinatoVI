// The party's sheets and looks on the cartridge's side of a whole battle: the graphics program's own
// routines, run where the graphics program runs them.

#include "oracle/damage_oracle.h"

#include <array>
#include <cstdint>

#include "retropp/memory_region.h"

#include "battle/battler_set.h"

#include "cells/battle/looks.h"
#include "oracle/routines.h"

namespace ostinato::trace {

using namespace cells;
using namespace routines;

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

}  // namespace ostinato::trace
