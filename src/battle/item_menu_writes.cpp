#include "battle/item_menu_writes.h"

#include <algorithm>
#include <optional>
#include <utility>

#include "battle/battle_state.h"

// Line numbers are btlgfx/btlgfx_main.asm's.

namespace ostinato::battle {

namespace {

// The most of one item a place holds once the menu puts one back (cmp #$63; bcs, :21151-21154, :21696-21699).
constexpr std::uint8_t kMostOnAStack = 99;

// The first place from the list's start holding `item`; no item counts as not held (FindInventoryItem
// :21243-21256).
std::optional<std::size_t> firstPlaceHolding(const BattleState& state, ItemId item) {
    if (item == ItemId::EMPTY) {
        return std::nullopt;
    }
    const auto& items = state.inventory.items;
    const auto found = std::find_if(items.begin(), items.end(), [&](const BattleItem& held) { return held.item == item; });
    return found == items.end() ? std::nullopt : std::optional<std::size_t>(static_cast<std::size_t>(found - items.begin()));
}

// The first empty place from the list's start (CheckInventoryFull :21262-21273).
std::optional<std::size_t> firstEmptyPlace(const BattleState& state) {
    const auto& items = state.inventory.items;
    const auto found =
        std::find_if(items.begin(), items.end(), [](const BattleItem& held) { return held.item == ItemId::EMPTY; });
    return found == items.end() ? std::nullopt : std::optional<std::size_t>(static_cast<std::size_t>(found - items.begin()));
}

// One more on a place, unless it holds 99 or more.
void putOneBack(BattleItem& place) {
    if (place.quantity < kMostOnAStack) {
        ++place.quantity;
    }
}

// One fewer on a place, or, holding fewer than two, the menu's empty record.
void takeOneFrom(BattleItem& place) {
    if (place.quantity >= 2) {
        --place.quantity;
    } else {
        place = kEmptiedByTheItemMenu;
    }
}

BattleItem& handOf(BattleState& state, BattlerSlot slot, HandSide side) {
    const auto position = static_cast<std::size_t>(slot.position());
    return side == HandSide::Weapon ? state.inventory.weaponHands[position] : state.inventory.shieldHands[position];
}

}  // namespace

void useAnItemFromTheList(BattleState& state, ItemId item) {
    // The search compares the record's item byte with every place's, an empty place's too (:17361-17381).
    auto& items = state.inventory.items;
    const auto found = std::find_if(items.begin(), items.end(), [&](const BattleItem& held) { return held.item == item; });
    if (found != items.end()) {
        takeOneFrom(*found);
    }
}

bool theItemMenuLetsItIn(const BattleState& state, BattlerSlot slot, const BattleItem& item, const BattleItem& other) {
    // An empty place skips the hand checks (:21629-21638); a weapon or a shield the member can hold passes them;
    // then check_equip (:20916-20950).
    if (item.item == ItemId::EMPTY) {
        return true;
    }
    if ((!item.isWeapon && !item.isShield) || !item.equippableBy.has(static_cast<std::uint8_t>(slot.position()))) {
        return false;
    }
    if (other.item == ItemId::EMPTY) {
        return true;
    }
    if (state.at(slot).mayHoldTwoWeapons) {
        return !(item.isShield && other.isShield);
    }
    return (item.isWeapon || other.isWeapon) && (item.isShield || other.isShield);
}

void tradeAHandForAListPlace(BattleState& state, BattlerSlot slot, HandSide side, std::size_t place,
                             ChosenFirst chosenFirst) {
    auto& items = state.inventory.items;
    BattleItem& hand = handOf(state, slot, side);
    const auto position = static_cast<std::size_t>(slot.position());
    if (hand.item == items[place].item) {
        // Chosen list item first, the menu returns before it writes (:21625-21628, :21710-21713). Chosen hand first,
        // the hand is emptied and the place gains one (:21103-21114, :21176-21187).
        if (chosenFirst == ChosenFirst::TheHand) {
            hand = kEmptiedByTheItemMenu;
            putOneBack(items[place]);
            state.equipmentChangeFlags[position] = kEquipmentChangedByTheItemMenu;
        }
        return;
    }
    // check_equip's flag (:20944-20950), the hand saved, the place's record in with quantity 1, and the place one
    // fewer (:21661-21682, :21746-21767, :21115-21136, :21188-21209).
    state.equipmentChangeFlags[position] = kEquipmentChangedByTheItemMenu;
    const BattleItem old = hand;
    hand = items[place];
    hand.quantity = 1;
    takeOneFrom(items[place]);
    if (const std::optional<std::size_t> stack = firstPlaceHolding(state, old.item)) {
        putOneBack(items[*stack]);
    } else if (const std::optional<std::size_t> empty = firstEmptyPlace(state)) {
        items[*empty] = old;
    } else if (chosenFirst == ChosenFirst::TheListItem) {
        // LEGACY VERBATIM (docs/Bugs.md): the item-first routines do not test CheckInventoryFull's carry, and the
        // index it leaves past the list lands the copy on the first party slot's weapon hand (:21687-21694,
        // :21772-21779). The hand-first routines test it and drop the record (:21142, :21215).
        state.inventory.weaponHands[0] = old;
    }
}

void swapTheHands(BattleState& state, BattlerSlot slot) {
    // SelectEquipItem :21506-21545.
    const auto position = static_cast<std::size_t>(slot.position());
    std::swap(state.inventory.weaponHands[position], state.inventory.shieldHands[position]);
    state.equipmentChangeFlags[position] = kEquipmentChangedByTheItemMenu;
}

void swapTwoListPlaces(BattleState& state, std::size_t first, std::size_t second) {
    // :21015-21061.
    std::swap(state.inventory.items[first], state.inventory.items[second]);
}

}  // namespace ostinato::battle
