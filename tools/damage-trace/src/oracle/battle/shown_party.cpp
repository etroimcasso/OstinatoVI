// The graphics program's cells that show the party, read off the machine as scene_init, InitCharMenuOrder and the
// background shown's other writers leave them.

#include "oracle/damage_oracle.h"

#include "cartridge/read/shown_party.h"

namespace ostinato::trace {

ShownPartyCells DamageOracle::shownPartyAsItStands() { return cartridge::shownPartyOn(machine_); }

}  // namespace ostinato::trace
