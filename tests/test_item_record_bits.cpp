// An item record's fifth byte as LoadItemProp builds it, over the whole item table: one bit per party slot whose
// member cannot hold the item in a hand, under four zero bits, for a weapon, a shield or a consumable item; $FF for
// no item and for an item whose type makes no hand check. A hand whose weapon broke keeps the weapon's. Every
// expectation names the line of battle/battle_main.asm it is read from.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "battle/battle_inventory.h"
#include "battle/items_obtained.h"
#include "data/item_properties.h"
#include "ostinato/battle_slot_mask.h"
#include "ostinato/item_id.h"
#include "ostinato/item_type.h"

namespace ostinato::test {
namespace {

// The record's fifth byte.
constexpr std::size_t kHandCheckByte = 4;
// What LoadItemProp leaves there before it checks a hand, and keeps for no item and a type it checks none for
// (:13989-13990, :13993-13994, :14016-14020).
constexpr std::uint8_t kNoHandCheck = 0xFF;
// The party slots' bits; the four above them are 0 when the hands are checked (:14021-14033).
constexpr std::uint8_t kPartySlotBits = 0x0F;
// The party slots that can hold the item in a hand, for the tests: the first and the third.
constexpr BattleSlotMask kFirstAndThird{0x05};

// The types whose bit 7 of ItemTypeMaskTbl carries out of the shift and skips the check (:14016-14020, :14042-14043):
// a tool, armor, a helmet and a relic.
bool makesNoHandCheck(ItemType type) {
    return type == ItemType::TOOL || type == ItemType::ARMOR || type == ItemType::HELMET || type == ItemType::RELIC;
}

TEST(ItemRecordBits, EveryItemsFifthByteIsTheHandCheckItsTypeMakes) {
    int checked = 0;
    int unchecked = 0;
    for (const ItemPropertiesEntry& entry : itemPropertiesEn()) {
        if (entry.id == ItemId::EMPTY) {
            continue;
        }
        battle::BattleItem item;
        item.item = entry.id;
        item.quantity = 1;
        item.equippableBy = kFirstAndThird;
        const std::uint8_t fifth = battle::recordOf(item)[kHandCheckByte];
        if (makesNoHandCheck(entry.record.typeAndUsage.type())) {
            ++unchecked;
            EXPECT_EQ(fifth, kNoHandCheck) << static_cast<int>(entry.id);
        } else {
            ++checked;
            EXPECT_EQ(fifth, static_cast<std::uint8_t>(~kFirstAndThird.bits & kPartySlotBits)) << static_cast<int>(entry.id);
        }
    }
    EXPECT_GT(checked, 0);
    EXPECT_GT(unchecked, 0);
    EXPECT_EQ(checked + unchecked, 255);
}

// No item: LoadItemProp returns with the byte at $FF (:13989-13994).
TEST(ItemRecordBits, NoItemsFifthByteIsTheFill) {
    battle::BattleItem none;
    none.item = ItemId::EMPTY;
    EXPECT_EQ(battle::recordOf(none)[kHandCheckByte], kNoHandCheck);
}

// An Ogre Nix that broke: its item and flags become $FF and its quantity 0, and its fifth byte stays the weapon's
// (AttackerEffect_0e :10210-10218).
TEST(ItemRecordBits, ABrokenWeaponsHandKeepsTheWeaponsFifthByte) {
    battle::BattleItem broken;
    broken.item = ItemId::EMPTY;
    broken.brokenFrom = ItemId::OGRE_NIX;
    broken.equippableBy = kFirstAndThird;
    EXPECT_EQ(battle::recordOf(broken)[kHandCheckByte], static_cast<std::uint8_t>(~kFirstAndThird.bits & kPartySlotBits));
}

}  // namespace
}  // namespace ostinato::test
