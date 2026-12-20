// The party's looks as the graphics program's cells hold them, read off the oracle's machine
// (cartridge/read/looks.h).

#include "oracle/damage_oracle.h"

#include "battle/party_looks.h"

#include "cartridge/read/looks.h"

namespace ostinato::trace {

battle::PartyLooks DamageOracle::looksAsTheyStand() { return cartridge::looksOn(machine_); }

}  // namespace ostinato::trace
