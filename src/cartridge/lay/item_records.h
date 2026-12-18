// An item record's bytes as the cartridge holds them, run together for a list: the inventory's records, and the
// places of the items obtained.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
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
// An empty inventory record as LoadItemProp leaves it (:13987-13994): no item, unusable, the targeting
// of the record loaded before it, the quantity, and no hand that can hold it.
inline constexpr std::uint8_t kUnusableItem = 0x80;
inline constexpr std::uint8_t kNoHandHoldsIt = 0xFF;
inline constexpr std::size_t kRecordTargeting = 2;
// The records InitInventory makes as a battle starts, in its order (:13914-13941): each shield hand and then
// each weapon hand, the last party slot first — an empty slot's hands too, made through its record offset from
// the record past the party's records — then the inventory from its last slot down. `visit` is handed each
// record's first cell and the record as the cartridge holds it: a record made for no item carries the
// targeting the record before it left (LoadItemProp :13987-13994), the start's fill before any. An inventory
// slot holding an item is not handed at all.
template <typename Visit>
void walkInventoryRecords(const battle::BattleState& state, Visit&& visit) {
    std::uint8_t targeting = kFilled;
    for (const auto* hands : {&state.inventory.shieldHands, &state.inventory.weaponHands}) {
        const std::uint32_t first = hands == &state.inventory.shieldHands ? cells::kShieldHands : cells::kWeaponHands;
        for (int position = battle::kPartySlots - 1; position >= 0; --position) {
            const std::uint32_t at = first + static_cast<std::uint32_t>(position) * cells::kHandItemSize;
            // A hand whose weapon broke keeps the weapon's own targeting (AttackerEffect_0e :10210-10218),
            // which the load left there and the next record takes.
            const battle::BattleItem& hand = (*hands)[static_cast<std::size_t>(position)];
            battle::ItemRecord record = battle::recordOf(hand);
            if (hand.item != ItemId::EMPTY || hand.brokenFrom) {
                targeting = record[kRecordTargeting];
            } else {
                record[kRecordTargeting] = targeting;
            }
            visit(at, std::span<const std::uint8_t>{record});
        }
    }
    for (std::size_t slot = game::kInventorySlots; slot-- > 0;) {
        const battle::BattleItem& item = state.inventory.items[slot];
        if (item.item != ItemId::EMPTY) {
            targeting = battle::recordOf(item)[kRecordTargeting];
            continue;
        }
        const std::array<std::uint8_t, cells::kRecordBytes> empty{static_cast<std::uint8_t>(ItemId::EMPTY), kUnusableItem,
                                                          targeting, item.quantity, kNoHandHoldsIt};
        visit(cells::kInventoryRecords + static_cast<std::uint32_t>(slot) * cells::kRecordBytes, std::span<const std::uint8_t>{empty});
    }
}

}  // namespace ostinato::cartridge::detail
