// The party's looks as the graphics program's cells hold them on a machine running the cartridge
// (battle/party_looks.h): each slot's sheet loaded, Clear look and vanish count, the fade under way, the slot the
// next look refresh is for and the slot whose vanish fade counts next. The first slot's tiles are left as PartyLooks
// starts them.
//
//     const battle::PartyLooks looks = cartridge::looksOn(machine.vm());
#pragma once

#include "retropp/vm.h"

#include "battle/party_looks.h"

namespace ostinato::cartridge {

[[nodiscard]] battle::PartyLooks looksOn(retropp::Vm& vm);

}  // namespace ostinato::cartridge
