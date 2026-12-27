// The battle Item menu's writes to the inventory's records, one test per form and order. Every expectation names
// the line of btlgfx/btlgfx_main.asm it is read from.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>

#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/item_menu_writes.h"
#include "battle/items_obtained.h"
#include "ostinato/item_id.h"

namespace ostinato::test {
namespace {

using battle::BattleItem;
using battle::BattlerSlot;
using battle::ChosenFirst;
using battle::HandSide;

// The menu's empty record (:17374-17380, :21671-21682).
const battle::ItemRecord kEmptied{0xFF, 0x80, 0x00, 0x00, 0x00};

struct Menu {
    battle::BattleState state;

    BattleItem item(ItemId id, std::uint8_t quantity) const { return battle::battleItem(state, id, quantity); }
    BattleItem& place(std::size_t at) { return state.inventory.items[at]; }
    BattleItem& weaponHand(int position) { return state.inventory.weaponHands[static_cast<std::size_t>(position)]; }
    BattleItem& shieldHand(int position) { return state.inventory.shieldHands[static_cast<std::size_t>(position)]; }
    std::uint8_t flag(int position) const { return state.equipmentChangeFlags[static_cast<std::size_t>(position)]; }
    // Every place of the list holding `id`, two of it.
    void fillTheList(ItemId id) {
        for (BattleItem& held : state.inventory.items) {
            held = item(id, 2);
        }
    }
};

// A use takes one from the first place holding the item (:17363-17373).
TEST(ItemMenuWrites, AUseTakesOneFromTheFirstPlaceHoldingTheItem) {
    Menu m;
    m.place(3) = m.item(ItemId::POTION, 2);
    m.place(5) = m.item(ItemId::POTION, 4);
    battle::useAnItemFromTheList(m.state, ItemId::POTION);
    EXPECT_EQ(m.place(3).quantity, 1);
    EXPECT_EQ(m.place(5).quantity, 4);
    EXPECT_EQ(m.flag(0), 0);
}

// The last one used writes the place FF 80 00 00 00 (:17374-17380).
TEST(ItemMenuWrites, AUseOfTheLastOneEmptiesThePlace) {
    Menu m;
    m.place(3) = m.item(ItemId::POTION, 1);
    battle::useAnItemFromTheList(m.state, ItemId::POTION);
    EXPECT_EQ(battle::recordOf(m.place(3)), kEmptied);
}

// A record for no item is searched for like any other: the first empty place matches and gives one up, or is
// written FF 80 00 00 00 (:17367-17381).
TEST(ItemMenuWrites, AUseOfNoItemTakesOneFromTheFirstEmptyPlace) {
    Menu m;
    m.place(0) = m.item(ItemId::POTION, 3);
    m.place(1) = battle::battleItemFromRecord(battle::ItemRecord{0xFF, 0x80, 0x29, 3, 0xFF});
    m.place(2) = battle::battleItemFromRecord(battle::ItemRecord{0xFF, 0x80, 0x29, 1, 0xFF});
    battle::useAnItemFromTheList(m.state, ItemId::EMPTY);
    EXPECT_EQ(battle::recordOf(m.place(1)), (battle::ItemRecord{0xFF, 0x80, 0x29, 2, 0xFF}));
    battle::useAnItemFromTheList(m.state, ItemId::EMPTY);
    battle::useAnItemFromTheList(m.state, ItemId::EMPTY);
    EXPECT_EQ(battle::recordOf(m.place(1)), kEmptied);
    EXPECT_EQ(m.place(0).quantity, 3);
}

// List item first: the hand takes the place's record with quantity 1, the place gives one up, and the old hand's
// item goes back on its stack, the first place holding it (:21661-21682, :21695-21699), and the member is flagged
// (check_equip :20944-20950).
TEST(ItemMenuWrites, ATradeListItemFirstPutsTheOldHandOnItsStack) {
    Menu m;
    m.weaponHand(1) = m.item(ItemId::DIRK, 1);
    m.place(1) = m.item(ItemId::DIRK, 3);
    m.place(4) = m.item(ItemId::MITHRILKNIFE, 2);
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(1), HandSide::Weapon, 4, ChosenFirst::TheListItem);
    EXPECT_EQ(m.weaponHand(1).item, ItemId::MITHRILKNIFE);
    EXPECT_EQ(m.weaponHand(1).quantity, 1);
    EXPECT_EQ(m.place(4).quantity, 1);
    EXPECT_EQ(m.place(1).quantity, 4);
    EXPECT_EQ(m.flag(1), battle::kEquipmentChangedByTheItemMenu);
}

// A stack of 99 or more takes the old hand's item back without growing (cmp #$63; bcs, :21696-21699).
TEST(ItemMenuWrites, AStackOfNinetyNineDoesNotGrow) {
    Menu m;
    m.weaponHand(0) = m.item(ItemId::DIRK, 1);
    m.place(0) = m.item(ItemId::DIRK, 99);
    m.place(2) = m.item(ItemId::MITHRILKNIFE, 2);
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(0), HandSide::Weapon, 2, ChosenFirst::TheHand);
    EXPECT_EQ(m.place(0).quantity, 99);
}

// Hand first: the place holding the last of its item is emptied, and the old hand's item, held nowhere, goes whole
// into the first empty place from the list's start — the place just emptied counts (:21125-21149).
TEST(ItemMenuWrites, ATradeHandFirstPutsTheOldHandInTheFirstEmptyPlace) {
    Menu m;
    m.shieldHand(2) = m.item(ItemId::BUCKLER, 1);
    m.place(0) = m.item(ItemId::POTION, 5);
    m.place(3) = m.item(ItemId::HEAVY_SHLD, 1);
    const battle::ItemRecord buckler = battle::recordOf(m.shieldHand(2));
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(2), HandSide::Shield, 3, ChosenFirst::TheHand);
    EXPECT_EQ(m.shieldHand(2).item, ItemId::HEAVY_SHLD);
    EXPECT_EQ(battle::recordOf(m.place(1)), buckler);
    EXPECT_EQ(battle::recordOf(m.place(3)), kEmptied);
    EXPECT_EQ(m.flag(2), battle::kEquipmentChangedByTheItemMenu);
}

// An empty hand's record counts as an item the list does not hold (FindInventoryItem :21246-21247) and goes whole
// into the first empty place, its targeting, its quantity 1 and its fifth byte with it (:21688-21694).
TEST(ItemMenuWrites, AnEmptyHandsRecordGoesWholeIntoTheList) {
    Menu m;
    const battle::ItemRecord start{0xFF, 0x80, 0x29, 1, 0xFF};
    m.weaponHand(0) = battle::battleItemFromRecord(start);
    m.place(0) = m.item(ItemId::DIRK, 2);
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(0), HandSide::Weapon, 0, ChosenFirst::TheListItem);
    EXPECT_EQ(m.weaponHand(0).item, ItemId::DIRK);
    EXPECT_EQ(battle::recordOf(m.place(1)), start);
}

// Hand first with the list full: CheckInventoryFull's carry is tested and the old record dropped (:21142, :21215).
TEST(ItemMenuWrites, ATradeHandFirstWithTheListFullDropsTheOldRecord) {
    Menu m;
    m.fillTheList(ItemId::POTION);
    m.place(7) = m.item(ItemId::MITHRILKNIFE, 2);
    m.weaponHand(0) = m.item(ItemId::ASSASSIN, 1);
    m.weaponHand(1) = m.item(ItemId::DIRK, 1);
    const battle::ItemRecord firstWeapon = battle::recordOf(m.weaponHand(0));
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(1), HandSide::Weapon, 7, ChosenFirst::TheHand);
    EXPECT_EQ(m.weaponHand(1).item, ItemId::MITHRILKNIFE);
    EXPECT_EQ(m.place(7).quantity, 1);
    EXPECT_EQ(battle::recordOf(m.weaponHand(0)), firstWeapon);
    for (const BattleItem& held : m.state.inventory.items) {
        EXPECT_NE(held.item, ItemId::DIRK);
    }
}

// List item first with the list full: the carry is not tested, and the copy lands on the first party slot's weapon
// hand (:21687-21694, CheckInventoryFull leaving X at $0500).
TEST(ItemMenuWrites, ATradeListItemFirstWithTheListFullWritesOverTheFirstWeaponHand) {
    Menu m;
    m.fillTheList(ItemId::POTION);
    m.place(7) = m.item(ItemId::MITHRILKNIFE, 2);
    m.weaponHand(0) = m.item(ItemId::ASSASSIN, 1);
    m.shieldHand(1) = m.item(ItemId::BUCKLER, 1);
    const battle::ItemRecord buckler = battle::recordOf(m.shieldHand(1));
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(1), HandSide::Shield, 7, ChosenFirst::TheListItem);
    EXPECT_EQ(m.shieldHand(1).item, ItemId::MITHRILKNIFE);
    EXPECT_EQ(battle::recordOf(m.weaponHand(0)), buckler);
}

// The same, traded by the first party slot's own weapon hand: the record it took is written over by its own old
// one, so the hand is as it was and the list item is lost (:21661-21670, :21687-21694).
TEST(ItemMenuWrites, TheFirstSlotsWeaponHandTradedWithTheListFullLosesTheListItem) {
    Menu m;
    m.fillTheList(ItemId::POTION);
    m.place(7) = m.item(ItemId::MITHRILKNIFE, 2);
    m.weaponHand(0) = m.item(ItemId::ASSASSIN, 1);
    const battle::ItemRecord assassin = battle::recordOf(m.weaponHand(0));
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(0), HandSide::Weapon, 7, ChosenFirst::TheListItem);
    EXPECT_EQ(battle::recordOf(m.weaponHand(0)), assassin);
    EXPECT_EQ(m.place(7).quantity, 1);
}

// The same item chosen for the hand that holds it, hand first: the hand is emptied and the place gains one
// (:21103-21114, @8be1 :21151-21154), the member flagged.
TEST(ItemMenuWrites, TheSameItemHandFirstPutsItBackOnItsPlace) {
    Menu m;
    m.weaponHand(2) = m.item(ItemId::DIRK, 1);
    m.place(5) = m.item(ItemId::DIRK, 3);
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(2), HandSide::Weapon, 5, ChosenFirst::TheHand);
    EXPECT_EQ(battle::recordOf(m.weaponHand(2)), kEmptied);
    EXPECT_EQ(m.place(5).quantity, 4);
    EXPECT_EQ(m.flag(2), battle::kEquipmentChangedByTheItemMenu);
}

// List item first, the same item: the menu returns before it writes anything (:21625-21628).
TEST(ItemMenuWrites, TheSameItemListItemFirstWritesNothing) {
    Menu m;
    m.weaponHand(2) = m.item(ItemId::DIRK, 1);
    m.place(5) = m.item(ItemId::DIRK, 3);
    const battle::ItemRecord dirk = battle::recordOf(m.weaponHand(2));
    battle::tradeAHandForAListPlace(m.state, BattlerSlot::character(2), HandSide::Weapon, 5, ChosenFirst::TheListItem);
    EXPECT_EQ(battle::recordOf(m.weaponHand(2)), dirk);
    EXPECT_EQ(m.place(5).quantity, 3);
    EXPECT_EQ(m.flag(2), 0);
}

// The two hands exchange their records whole, and the member is flagged (SelectEquipItem :21506-21545).
TEST(ItemMenuWrites, SwappingTheHandsExchangesTheirRecordsAndFlagsTheMember) {
    Menu m;
    m.weaponHand(3) = m.item(ItemId::DIRK, 1);
    m.shieldHand(3) = battle::battleItemFromRecord(battle::ItemRecord{0xFF, 0x80, 0x29, 1, 0xFF});
    const battle::ItemRecord weapon = battle::recordOf(m.weaponHand(3));
    const battle::ItemRecord shield = battle::recordOf(m.shieldHand(3));
    battle::swapTheHands(m.state, BattlerSlot::character(3));
    EXPECT_EQ(battle::recordOf(m.weaponHand(3)), shield);
    EXPECT_EQ(battle::recordOf(m.shieldHand(3)), weapon);
    EXPECT_EQ(m.flag(3), battle::kEquipmentChangedByTheItemMenu);
}

// Two places exchange their records whole; no one is flagged; the same place twice is nothing (:21015-21061).
TEST(ItemMenuWrites, SwappingTwoPlacesExchangesTheirRecords) {
    Menu m;
    m.place(0) = m.item(ItemId::POTION, 4);
    m.place(9) = battle::battleItemFromRecord(battle::ItemRecord{0xFF, 0x80, 0x29, 7, 0xFF});
    const battle::ItemRecord potion = battle::recordOf(m.place(0));
    const battle::ItemRecord empty = battle::recordOf(m.place(9));
    battle::swapTwoListPlaces(m.state, 0, 9);
    EXPECT_EQ(battle::recordOf(m.place(0)), empty);
    EXPECT_EQ(battle::recordOf(m.place(9)), potion);
    battle::swapTwoListPlaces(m.state, 9, 9);
    EXPECT_EQ(battle::recordOf(m.place(9)), potion);
    for (int position = 0; position < battle::kPartySlots; ++position) {
        EXPECT_EQ(m.flag(position), 0);
    }
}

// The menu's check: an empty place always; a weapon or a shield the member can hold; with the other hand empty,
// any; with a Genji Glove any but two shields; without one a weapon and a shield (:21629-21638, :20916-20950).
TEST(ItemMenuWrites, TheMenuLetsInWhatTheMemberCanHoldBesideTheOtherHand) {
    Menu m;
    const BattlerSlot slot = BattlerSlot::character(0);
    BattleItem dirk = m.item(ItemId::DIRK, 1);
    BattleItem buckler = m.item(ItemId::BUCKLER, 1);
    dirk.equippableBy = battle::kEveryPartySlot;
    buckler.equippableBy = battle::kEveryPartySlot;
    const BattleItem nothing = battle::kEmptiedByTheItemMenu;
    m.state.at(slot).mayHoldTwoWeapons = false;
    EXPECT_TRUE(battle::theItemMenuLetsItIn(m.state, slot, nothing, dirk));
    EXPECT_TRUE(battle::theItemMenuLetsItIn(m.state, slot, dirk, nothing));
    EXPECT_TRUE(battle::theItemMenuLetsItIn(m.state, slot, dirk, buckler));
    EXPECT_FALSE(battle::theItemMenuLetsItIn(m.state, slot, dirk, dirk));
    EXPECT_FALSE(battle::theItemMenuLetsItIn(m.state, slot, m.item(ItemId::POTION, 1), nothing));
    BattleItem unheld = dirk;
    unheld.equippableBy = BattleSlotMask{0x0E};
    EXPECT_FALSE(battle::theItemMenuLetsItIn(m.state, slot, unheld, nothing));
    m.state.at(slot).mayHoldTwoWeapons = true;
    EXPECT_TRUE(battle::theItemMenuLetsItIn(m.state, slot, dirk, dirk));
    EXPECT_FALSE(battle::theItemMenuLetsItIn(m.state, slot, buckler, buckler));
}

}  // namespace
}  // namespace ostinato::test
