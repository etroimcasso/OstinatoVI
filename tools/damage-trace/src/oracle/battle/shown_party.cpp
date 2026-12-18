// The graphics program's cells that show the party, read off the machine as scene_init, InitCharMenuOrder and the
// background shown's other writers leave them.

#include "oracle/damage_oracle.h"

#include <cstddef>
#include <cstdint>

#include "cartridge/cells/battle/shown_party.h"

namespace ostinato::trace {

using namespace cartridge::cells;

ShownPartyCells DamageOracle::shownPartyAsItStands() {
    ShownPartyCells shown;
    shown.slotsShownInTheParty = readByte(kSlotsShownInTheParty);
    for (std::size_t line = 0; line < shown.hudLineOrder.size(); ++line) {
        shown.hudLineOrder[line] = readByte(kHudLineOrder + static_cast<std::uint32_t>(line));
    }
    for (std::size_t slot = 0; slot < shown.castPositions.size(); ++slot) {
        const std::uint32_t at = kCastPositions + static_cast<std::uint32_t>(slot) * kCastPositionBytes;
        shown.castPositions[slot] = CastPosition{.x = readWord(at), .y = readWord(at + 2)};
    }
    shown.backgroundShown = readByte(kBackgroundShown);
    return shown;
}

}  // namespace ostinato::trace
