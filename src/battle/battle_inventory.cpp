#include "battle/battle_inventory.h"

#include "battle/battle_state.h"
#include "battle/items_obtained.h"
#include "data/battle_tables.h"
#include "data/item_properties.h"

namespace ostinato::battle {

namespace {

// The bits an item's type adds to its battle flags (ItemTypeBattleFlags::mergedBits()), named for
// the kind of item that sets each.
constexpr std::uint8_t kToolBit = 0x40;
constexpr std::uint8_t kWeaponBit = 0x10;
constexpr std::uint8_t kShieldBit = 0x08;

// The last rage the battle's Rage menu can list: the menu takes rages 0-254.
constexpr std::size_t kListedRages = 255;

}  // namespace

BattleItem battleItem(const BattleState& state, ItemId item, std::uint8_t quantity) {
    BattleItem entry{.item = item, .quantity = quantity};
    if (item == ItemId::EMPTY) {
        return entry;
    }
    const ItemProperties& properties = getItemProperties(item);
    const ItemType type = properties.typeAndUsage.type();
    const ItemTypeBattleFlags typeFlags = itemTypeBattleFlags(type);
    const std::uint8_t merged = typeFlags.mergedBits();

    entry.targeting = properties.targeting;
    entry.usableInBattle = properties.typeAndUsage.usage().has(ItemUsage::BATTLE);
    entry.throwable = properties.typeAndUsage.usage().has(ItemUsage::THROW);
    entry.isTool = (merged & kToolBit) != 0;
    entry.isWeapon = (merged & kWeaponBit) != 0;
    entry.isShield = (merged & kShieldBit) != 0;
    entry.handCheckMade = !typeFlags.skipsEquippableCheck();

    if (entry.handCheckMade) {
        for (int position = 0; position < kPartySlots; ++position) {
            const EquipPermissions& wearer = state.at(BattlerSlot::character(position)).equipsAs;
            if ((properties.equippableBy.bits() & wearer.bits()) != 0) {
                entry.equippableBy.bits = static_cast<std::uint8_t>(entry.equippableBy.bits | (1u << position));
            }
        }
    }
    return entry;
}

void loadBattleInventory(BattleState& state) {
    BattleInventory& inventory = state.inventory;
    inventory.tools = ToolSet{};
    inventory.lastRecordTargeting.reset();
    // A record in the order InitInventory makes them (battle_main.asm:13914-13941). One for no item keeps the
    // targeting the record before it left, the start's fill before any, and makes no hand check (LoadItemProp
    // :13987-13994).
    const auto make = [&](ItemId item, std::uint8_t quantity) {
        BattleItem made = battleItem(state, item, quantity);
        if (item == ItemId::EMPTY) {
            made.targeting = inventory.lastRecordTargeting.value_or(kTargetingFilled);
        } else {
            inventory.lastRecordTargeting = made.targeting;
        }
        return made;
    };
    // Every slot's hands come through the record its loads go through: an empty slot's, and a member's no
    // record holds, from the record past the party's records (:13917-13934). Each shield hand from the last
    // party slot down, then each weapon hand, then the inventory from its last slot down.
    for (int position = kPartySlots - 1; position >= 0; --position) {
        inventory.shieldHands[static_cast<std::size_t>(position)] =
            make(state.recordOf(BattlerSlot::character(position)).shield, 1);
    }
    for (int position = kPartySlots - 1; position >= 0; --position) {
        inventory.weaponHands[static_cast<std::size_t>(position)] =
            make(state.recordOf(BattlerSlot::character(position)).weapon, 1);
    }
    for (std::size_t slot = inventory.items.size(); slot-- > 0;) {
        const game::InventorySlot& held = state.party.inventory[slot];
        inventory.items[slot] = make(held.item, held.quantity);
        inventory.tools.add(held.item);
    }
}

void loadKnownSkills(BattleState& state) {
    const game::Party& party = state.party;
    state.swdtechsKnown = party.swdtechsKnown.count();
    state.blitzesKnown = party.blitzesKnown.count();
    for (std::size_t dance = 0; dance < state.dancesKnown.size(); ++dance) {
        state.dancesKnown[dance] =
            party.dancesKnown.test(dance) ? std::optional<DanceId>(static_cast<DanceId>(dance)) : std::nullopt;
    }
    state.ragesKnown.clear();
    for (std::size_t rage = 0; rage < kListedRages; ++rage) {
        if (party.ragesKnown.test(rage)) {
            state.ragesKnown.push_back(static_cast<MonsterId>(rage));
        }
    }
}

void putAwayItemsObtained(BattleState& state) {
    for (int position = kPartySlots - 1; position >= 0; --position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        if (!state.holdingItem.has(slot)) {
            continue;
        }
        state.holdingItem.remove(slot);
        Battler& battler = state.at(slot);
        if (!battler.itemInHand) {
            continue;
        }
        state.requests.push_back(AddItemObtained{.item = *battler.itemInHand});
        obtainItem(state, *battler.itemInHand, 1);
        battler.itemInHand.reset();
    }
}

}  // namespace ostinato::battle
