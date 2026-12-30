// A player's record read back from its eight bytes in the records ring ($7E:2BAE, cells/battle/state.h: kPlayerRecords, kPlayerRecordSize), the inverse of the bytes the
// state layer lays for a finished action (StateLayer::layFinishedActions()).
//
//     const std::optional<battle::PlayerAction> action = cartridge::playerRecordOf(bytes);   // none for $FF
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "battle/player_intake.h"
#include "cartridge/cells/battle/state.h"

namespace ostinato::cartridge {

// The record's bytes as the battle menu writes them (btlgfx_main.asm:17247-17253): the party slot, the command, the
// attack, the targets' two bytes (the characters' then the monsters'), X-Magic's second spell and its two target
// bytes. None where the slot byte is $FF, a place holding no record. Throws std::invalid_argument for a slot byte
// that names no party slot.
[[nodiscard]] std::optional<battle::PlayerAction> playerRecordOf(std::span<const std::uint8_t, cells::kPlayerRecordSize> bytes);

}  // namespace ostinato::cartridge
