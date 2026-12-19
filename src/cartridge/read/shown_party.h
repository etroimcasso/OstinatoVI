// The graphics program's cells past $7E:3FFF that show the party as the scene sets it up (cells/battle/
// shown_party.h), read off a machine running the cartridge as scene_init, InitCharMenuOrder and the background
// shown's other writers leave them.
//
//     const cartridge::ShownPartyCells shown = cartridge::shownPartyOn(machine.vm());
#pragma once

#include <array>
#include <cstdint>

#include "retropp/vm.h"

namespace ostinato::cartridge {

// A place the setup's cast stands a party slot on, as the graphics program keeps it: the entry's x and y doubled,
// or $FFFF each where it gives none.
struct CastPosition {
    std::uint16_t x = 0xFFFF;
    std::uint16_t y = 0xFFFF;
    friend bool operator==(const CastPosition&, const CastPosition&) = default;
};

// The slots shown in the party, the HUD's four lines, the cast's four places and the background shown, its low byte.
struct ShownPartyCells {
    std::uint8_t slotsShownInTheParty = 0;
    std::array<std::uint8_t, 4> hudLineOrder{};
    std::array<CastPosition, 4> castPositions{};
    std::uint8_t backgroundShown = 0;
    friend bool operator==(const ShownPartyCells&, const ShownPartyCells&) = default;
};

[[nodiscard]] ShownPartyCells shownPartyOn(retropp::Vm& vm);

}  // namespace ostinato::cartridge
