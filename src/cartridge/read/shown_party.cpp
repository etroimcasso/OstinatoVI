#include "cartridge/read/shown_party.h"

#include <cstddef>
#include <cstdint>

#include "cartridge/cells/battle/shown_party.h"
#include "cartridge/read/reads.h"

namespace ostinato::cartridge {

using namespace cells;

ShownPartyCells shownPartyOn(retropp::Vm& vm) {
    ShownPartyCells shown;
    shown.slotsShownInTheParty = byteAt(vm, kSlotsShownInTheParty);
    for (std::size_t line = 0; line < shown.hudLineOrder.size(); ++line) {
        shown.hudLineOrder[line] = byteAt(vm, kHudLineOrder + static_cast<std::uint32_t>(line));
    }
    for (std::size_t slot = 0; slot < shown.castPositions.size(); ++slot) {
        const std::uint32_t at = kCastPositions + static_cast<std::uint32_t>(slot) * kCastPositionBytes;
        shown.castPositions[slot] = CastPosition{.x = wordAt(vm, at), .y = wordAt(vm, at + 2)};
    }
    shown.backgroundShown = byteAt(vm, kBackgroundShown);
    return shown;
}

}  // namespace ostinato::cartridge
