// An item record's fifth byte as LoadItemProp builds it, over the whole item table: one bit per party slot whose
// member cannot hold the item in a hand, under four zero bits, for a weapon, a shield or a consumable item; $FF for
// no item and for an item whose type makes no hand check. A hand whose weapon broke keeps the weapon's. A record for
// no item keeps every byte it was made with through battleItemFromRecord() and recordOf(): the start's and the Item
// menu's. Every expectation names the line it is read from, in battle/battle_main.asm or, marked G:,
// btlgfx/btlgfx_main.asm.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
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
    const battle::BattleState noParty;
    int checked = 0;
    int unchecked = 0;
    for (const ItemPropertiesEntry& entry : itemPropertiesEn()) {
        if (entry.id == ItemId::EMPTY) {
            continue;
        }
        battle::BattleItem item = battle::battleItem(noParty, entry.id, 1);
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
    const battle::BattleState noParty;
    battle::BattleItem broken = battle::battleItem(noParty, ItemId::OGRE_NIX, 1);
    broken.equippableBy = kFirstAndThird;
    broken.brokenFrom = broken.item;
    broken.item = ItemId::EMPTY;
    broken.isWeapon = false;
    broken.quantity = 0;
    EXPECT_EQ(battle::recordOf(broken)[kHandCheckByte], static_cast<std::uint8_t>(~kFirstAndThird.bits & kPartySlotBits));
}

// The record the battle's start makes for no item (LoadItemProp :13987-13994): no item, not usable, the targeting
// of the record made before it, the quantity, and the fill $FF where no hand check was made. Read into the battle's
// item and written back, every byte stands.
TEST(ItemRecordBits, TheStartsRecordForNoItemKeepsEveryByte) {
    const battle::ItemRecord start{0xFF, 0x80, 0x29, 1, kNoHandCheck};
    const battle::BattleItem item = battle::battleItemFromRecord(start);
    EXPECT_FALSE(item.handCheckMade);
    EXPECT_EQ(battle::recordOf(item), start);
}

// The record the Item menu writes where it empties a hand or an inventory slot (G:17374-17380, G:21671-21682):
// FF 80 00 00 00 — its fifth byte a hand check that leaves no party slot out. Read into the battle's item and
// written back, every byte stands.
TEST(ItemRecordBits, TheItemMenusEmptiedRecordKeepsEveryByte) {
    const battle::ItemRecord emptied{0xFF, 0x80, 0x00, 0x00, 0x00};
    const battle::BattleItem item = battle::battleItemFromRecord(emptied);
    EXPECT_TRUE(item.handCheckMade);
    EXPECT_EQ(item.equippableBy.bits, kPartySlotBits);
    EXPECT_EQ(battle::recordOf(item), emptied);
}

}  // namespace
}  // namespace ostinato::test
