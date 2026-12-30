// The party as the cartridge's cells and the name of each cell, the win's flags as their byte, and
// the draws of an item, the party and the experience a level needs: shared with the battle's start
// and end and the cartridge's side of the rewards, in namespace detail.
#pragma once

#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "ostinato/item_id.h"

#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/lay/party.h"
#include "scenarios/common/draws.h"
#include "scenarios/ending/records_shared.h"
#include "scenarios/ending/rewards.h"

namespace ostinato::trace::detail {

using namespace cartridge::cells;

using cartridge::detail::PartyCell;
using cartridge::detail::partyImage;

// The name of the party's cell `at`, for a report.
std::string partyCellName(std::uint32_t at);

std::uint8_t winFlagsByte(const WinFlags& flags);

ItemId drawItem(std::mt19937& rng);

PartyCells drawPartyCells(std::mt19937& rng);

}  // namespace ostinato::trace::detail
