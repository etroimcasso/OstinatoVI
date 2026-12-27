// The items the party can use in a battle: its whole inventory, the weapon and shield each party
// member holds, and which tools it owns.
//
// The battle's Item, Throw and Tools menus show these, and a party member can swap the item in
// either hand for one from the list. Each item carries what the menus need: whether it can be
// used in battle or thrown, whether it is a tool, a weapon or a shield, how it targets, how many
// the party has, and which party members can hold it.
//
//     loadBattleInventory(state);   // when the battle starts, after the party is loaded
//     state.inventory.items[3].quantity;
//     state.inventory.weaponHands[0].item;   // what party member 0 holds in their weapon hand
//     state.inventory.tools.has(ItemId::DRILL);
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "game/character_record.h"
#include "ostinato/battle_slot_mask.h"
#include "ostinato/item_id.h"
#include "ostinato/targeting.h"

namespace ostinato::battle {

struct BattleState;

// One item as the battle's menus see it, and the five bytes of its record (recordOf() in
// battle/items_obtained.h).
//
// A record holding no item still carries bytes, and they are kept here as values. The battle's start
// makes one for each empty hand and empty inventory slot (loadBattleInventory()): not usable, the
// targeting of the item whose record was made before it, the quantity, and no hand check. The Item
// menu moves such a record whole, and writes its own empty record when it empties a hand or a slot:
// targeting 0, quantity 0, and a hand check that lets every party slot hold it.
//
// A hand whose weapon broke in the battle holds no item, and the menus see it as empty, but its record
// is the broken weapon's with the item, the flags and the quantity written over: `brokenFrom` names
// that weapon. It is set only by an Ogre Nix breaking.
struct BattleItem {
    ItemId item = ItemId::EMPTY;
    bool usableInBattle = false;  // the Item command can use it
    bool throwable = false;       // the Throw command can throw it
    bool isTool = false;
    bool isWeapon = false;
    bool isShield = false;
    Targeting targeting;
    std::uint8_t quantity = 0;
    BattleSlotMask equippableBy;  // the party slots whose member can hold it in a hand
    // Whether the record's fifth byte holds the hand check, one bit per party slot that cannot hold it.
    // False for a record made for no item and for an item of a type no hand check is made for (a tool,
    // armor, a helmet, a relic), whose fifth byte is 0xFF.
    bool handCheckMade = false;
    std::optional<ItemId> brokenFrom;  // the weapon this hand held before it broke
};

// The tools the party owns, Noiseblaster to Autocrossbow.
struct ToolSet {
    std::uint8_t owned = 0;

    static constexpr bool isTool(ItemId item) {
        return item >= ItemId::NOISEBLASTER && item <= ItemId::AUTOCROSSBOW;
    }
    constexpr bool has(ItemId tool) const {
        return isTool(tool) && (owned & bit(tool)) != 0;
    }
    constexpr void add(ItemId tool) {
        if (isTool(tool)) {
            owned |= bit(tool);
        }
    }

private:
    static constexpr std::uint8_t bit(ItemId tool) {
        return static_cast<std::uint8_t>(1u << (static_cast<int>(tool) - static_cast<int>(ItemId::NOISEBLASTER)));
    }
};

struct BattleInventory {
    std::array<BattleItem, game::kInventorySlots> items{};  // the party's inventory, slot for slot
    std::array<BattleItem, 4> weaponHands{};  // by party slot
    std::array<BattleItem, 4> shieldHands{};
    ToolSet tools;
    // The targeting of the last item the battle made a record for, none until it has made one. The
    // record made for no item (itemRecordFor() in battle/items_obtained.h with ItemId::EMPTY) carries
    // it. loadBattleInventory() makes the records in this order — each shield hand from the last party
    // slot down, then each weapon hand, then the inventory from its last slot down — so as the battle
    // starts it is the targeting of the item in the first slot that holds one; obtainItem() makes one
    // for each item obtained.
    std::optional<Targeting> lastRecordTargeting;
};

// The battle's view of one item, for the party as it stands in `state`.
BattleItem battleItem(const BattleState& state, ItemId item, std::uint8_t quantity);

// Build the battle inventory from the party's inventory and what each party member holds, and set
// BattleInventory::lastRecordTargeting from the records it makes. The records are made in the order
// BattleInventory::lastRecordTargeting names, and each one made for no item takes the targeting of the
// record made before it, kTargetingFilled before any, with no hand check: an empty hand with quantity
// 1, an empty inventory slot with the slot's quantity. A party slot with no one in it holds nothing in
// either hand.
//
//     loadBattleInventory(state);
//     state.inventory.items[255].targeting;   // with the last slot empty and a weapon in the first party
//                                             // member's hand: the weapon's targeting, made just before it
void loadBattleInventory(BattleState& state);

// Note what the party knows of its other abilities for the battle's menus: how many swdtechs and
// blitzes, which dances, and which rages, in order.
void loadKnownSkills(BattleState& state);

// Each party member marked as holding an item (BattleState::holdingItem) with one still in hand
// (Battler::itemInHand), last party member first, puts it with the items obtained — one of it
// (obtainItem() in battle/items_obtained.h), with an AddItemObtained request — and its hand is
// emptied. Everyone leaves BattleState::holdingItem. The items reach the inventory when the list is
// merged. The battle runs this once an action is over, and the wrap-up runs it with every party
// member marked.
void putAwayItemsObtained(BattleState& state);

}  // namespace ostinato::battle
