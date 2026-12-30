// An item record's bytes as the cartridge holds them, run together for a list: the inventory's records, and the
// places of the items obtained.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/items_obtained.h"
#include "game/character_record.h"
#include "ostinato/item_id.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/status/effects.h"

namespace ostinato::cartridge::detail {

template <std::size_t N>
std::vector<std::uint8_t> recordsOf(const std::array<battle::BattleItem, N>& items) {
    std::vector<std::uint8_t> bytes;
    bytes.reserve(N * cells::kRecordBytes);
    for (const battle::BattleItem& item : items) {
        const battle::ItemRecord record = battle::recordOf(item);
        bytes.insert(bytes.end(), record.begin(), record.end());
    }
    return bytes;
}

template <std::size_t N>
std::array<battle::BattleItem, N> itemsOf(std::span<const std::uint8_t> bytes) {
    std::array<battle::BattleItem, N> items{};
    for (std::size_t i = 0; i < N; ++i) {
        items[i] = battle::battleItemFromRecord(bytes.subspan(i * cells::kRecordBytes).first<battle::kItemRecordBytes>());
    }
    return items;
}

// The places of the items obtained, as the cartridge holds them: every byte of each record.
template <std::size_t N>
std::vector<std::uint8_t> recordsOf(const std::array<battle::ItemRecord, N>& places) {
    std::vector<std::uint8_t> bytes;
    bytes.reserve(N * cells::kRecordBytes);
    for (const battle::ItemRecord& place : places) {
        bytes.insert(bytes.end(), place.begin(), place.end());
    }
    return bytes;
}

template <std::size_t N>
std::array<battle::ItemRecord, N> placesOf(std::span<const std::uint8_t> bytes) {
    std::array<battle::ItemRecord, N> places{};
    for (std::size_t i = 0; i < N; ++i) {
        std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(i * cells::kRecordBytes), cells::kRecordBytes, places[i].begin());
    }
    return places;
}

// What the start's fill leaves in a cell of $2000-$341F (InitBattle :6063-6067).
inline constexpr std::uint8_t kFilled = 0xFF;
// Each party slot's shield hand and weapon hand: `visit` is handed the record's first cell and the record as the
// item's own bytes hold it (battle::recordOf()), an empty hand's as the battle's start made it or the Item menu
// left it. The inventory's records are laid whole by StateLayer::writeInventory().
template <typename Visit>
void walkHandRecords(const battle::BattleState& state, Visit&& visit) {
    for (const auto& [first, hands] : {std::pair{cells::kShieldHands, &state.inventory.shieldHands},
                                       std::pair{cells::kWeaponHands, &state.inventory.weaponHands}}) {
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const std::uint32_t at = first + static_cast<std::uint32_t>(position) * cells::kHandItemSize;
            const battle::ItemRecord record = battle::recordOf((*hands)[static_cast<std::size_t>(position)]);
            visit(at, std::span<const std::uint8_t>{record});
        }
    }
}

}  // namespace ostinato::cartridge::detail
