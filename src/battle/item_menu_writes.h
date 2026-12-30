// What the battle's Item menu writes into the battle inventory's records: using an item, trading a hand with a
// place of the list, the same item put back, two hands swapped and two places of the list swapped.
//
// The battle reads these records when it works out a party member's equipment again and when it hands the
// inventory back at its end, so whatever lays a menu's choices into a battle writes them through these, one
// write per choice the player confirms.
//
//     if (battle::theItemMenuLetsItIn(state, slot, state.inventory.items[place], shieldHand)) {
//         battle::tradeAHandForAListPlace(state, slot, battle::HandSide::Weapon, place,
//                                         battle::ChosenFirst::TheListItem);
//     }
//     battle::useAnItemFromTheList(state, ItemId::POTION);   // an Item command's record is written
//
// A place emptied by any of them holds the menu's own empty record (kEmptiedByTheItemMenu), not the one the
// battle's start makes. A record put back whole into the list keeps every byte it had, an empty hand's too.
//
// A trade with the list full, where the old hand's item is not on the list, goes two ways by which the player
// chose first. Chosen hand first, the old record is dropped. Chosen list item first, it is written over the
// first party slot's weapon hand (LEGACY VERBATIM, docs/Bugs.md): when that is the hand being traded, the hand
// ends as it was and the list item is gone.
#pragma once

#include <cstddef>
#include <cstdint>

#include "battle/battle_inventory.h"
#include "battle/battler_set.h"
#include "ostinato/battle_slot_mask.h"
#include "ostinato/item_id.h"

namespace ostinato::battle {

struct BattleState;

// What the player selected first for a trade: the item in the list, or the hand.
enum class ChosenFirst : std::uint8_t { TheListItem, TheHand };

// Which of a party member's two hands.
enum class HandSide : std::uint8_t { Weapon, Shield };

// The equipment-change flag the menu sets for a member whose hands it has written
// (BattleState::equipmentChangeFlags).
inline constexpr std::uint8_t kEquipmentChangedByTheItemMenu = 1;

// Every party slot, the four bits a hand check speaks for.
inline constexpr BattleSlotMask kEveryPartySlot{0x0F};

// The record the menu writes where it empties a hand or a place: no item, not usable, targeting 0, quantity 0,
// and a hand check that leaves no party slot out (FF 80 00 00 00).
inline constexpr BattleItem kEmptiedByTheItemMenu{
    .item = ItemId::EMPTY,
    .targeting = Targeting{},
    .quantity = 0,
    .equippableBy = kEveryPartySlot,
    .handCheckMade = true,
};

// An Item or Throw command's item leaves the list as its record is written: the first place from the list's start
// holding `item` loses one, or, holding fewer than two, is emptied. Nothing when no place holds it. A record for no
// item (ItemId::EMPTY) is matched like any other, so it takes one from the first empty place.
void useAnItemFromTheList(BattleState& state, ItemId item);

// Whether the menu lets `item` into a hand of the member in `slot` beside `other` in the other hand: an empty
// place always; otherwise a weapon or a shield the member can hold, and then, with nothing in the other hand,
// any; with a Genji Glove any but two shields; and without one a weapon and a shield between the two. Checked
// before a trade; a trade it refuses writes nothing.
[[nodiscard]] bool theItemMenuLetsItIn(const BattleState& state, BattlerSlot slot, const BattleItem& item,
                                       const BattleItem& other);

// The `side` hand of the member in `slot` traded with `place` of the list, the menu having let the place's item
// in (theItemMenuLetsItIn()). The hand takes the place's item, flags, targeting and hand check with quantity 1;
// the place loses one, or, holding fewer than two, is emptied; then the old hand's record goes back on the first
// place holding its item, one more unless 99 or more, or whole into the first empty place — an empty hand's
// record counts as an item the list does not hold. The member is flagged (kEquipmentChangedByTheItemMenu).
//
// The same item chosen for the hand that holds it: chosen hand first, the hand is emptied and the place gains
// one, unless 99 or more; chosen list item first, nothing is written.
void tradeAHandForAListPlace(BattleState& state, BattlerSlot slot, HandSide side, std::size_t place,
                             ChosenFirst chosenFirst);

// The member's weapon hand and shield hand swap records whole, and the member is flagged.
void swapTheHands(BattleState& state, BattlerSlot slot);

// Two places of the list swap records whole; the same place twice is nothing. No one is flagged.
void swapTwoListPlaces(BattleState& state, std::size_t first, std::size_t second);

}  // namespace ostinato::battle
