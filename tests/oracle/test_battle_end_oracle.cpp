// A battle's end on the oracle (docs/contracts/battle_rewards.md § C, § D): the wrap-up and the title
// program's laying out are where the US cartridges hold them and an image without them is refused;
// the list's hand-made cases run on the graphics program's own commands, the port matching them; then
// 500 drawn scenarios through each of the two commands and the wrap-up, with every cell the wrap-up
// read written first; then the win, the loss and the write-back the same way, on hand-made battles and
// over 500 drawn battles each. The last three places a console just switched on holds are in
// tests/test_battle_end_oracle.cpp.
//
// Every test here asks the cartridge on the engine's machine, so a brief run of the tests
// (OSTINATO_CARTRIDGE_CHECKS=brief, tests/with_cartridge.h) skips them all.

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "battle/battle_end.h"
#include "battle/battle_inventory.h"
#include "battle/items_obtained.h"
#include "battle/party_setup.h"
#include "battle/past_the_records.h"
#include "battle/record_index.h"
#include "data/battle_magic_points.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/esper_id.h"
#include "battle_end_oracle_cases.h"
#include "oracle/damage_oracle.h"
#include "cartridge/routines.h"
#include "scenarios/battle/start.h"
#include "cartridge/graphics_commands.h"
#include "game/character_record.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/status_id.h"
#include "items_obtained_test_support.h"
#include "party_test_support.h"
#include "ostinato/item_id.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using battle::BattleItem;
using trace::DamageOracle;
using trace::EndingScenario;
using trace::ItemsObtainedScenario;

constexpr std::uint32_t kWrapUp = 0xC24903;
constexpr std::uint32_t kDecompCutsceneProg = 0xC26828;
constexpr std::uint32_t kWinBattle = 0xC25D57;
constexpr std::uint32_t kLoseBattle = 0xC25FCA;
constexpr std::uint32_t kUpdateSram = 0xC24936;

constexpr int kDraws = 500;

constexpr std::size_t offsetOf(std::uint32_t at) {
    return at - 0xC00000;
}

BattleItem itemOf(ItemId id, std::uint8_t quantity) {
    static const battle::BattleState noParty;
    return battle::battleItem(noParty, id, quantity);
}

// A place of the list holding that item's record.
battle::ItemRecord placeOf(ItemId id, std::uint8_t quantity) { return battle::recordOf(itemOf(id, quantity)); }

// --- where the routines are ----------------------------------------------------------------------

TEST_F(BattleEndOracleTest, TheRoutinesAreWhereTheUsCartridgesHoldThem) {
    OSTINATO_SKIP_WHEN_BRIEF();
    trace::runOnLoop([&] {
        DamageOracle oracle{image()};
        const auto bytes = [&](std::uint32_t at) {
            return oracle.machine().read(retropp::MemoryRegion{.at = at, .size = 4});
        };
        EXPECT_EQ(bytes(kWrapUp), (std::vector<std::uint8_t>{0x20, 0x36, 0x0B, 0xA2}));  // jsr SaveMorphCounter
        EXPECT_EQ(bytes(kDecompCutsceneProg), (std::vector<std::uint8_t>{0x08, 0xC2, 0x30, 0x48}));  // php; rep
        EXPECT_EQ(bytes(kWinBattle), (std::vector<std::uint8_t>{0x08, 0x20, 0x67, 0x02}));   // php; jsr EndAction
        EXPECT_EQ(bytes(kLoseBattle), (std::vector<std::uint8_t>{0x48, 0xA9, 0x01, 0x0C}));  // pha; lda #$01; tsb
        EXPECT_EQ(bytes(kUpdateSram), (std::vector<std::uint8_t>{0xA2, 0x06, 0xBD, 0xD8}));  // ldx #$06; lda $3ed8,x
    });
}

TEST_F(BattleEndOracleTest, AnImageWithoutThemIsRefused) {
    OSTINATO_SKIP_WHEN_BRIEF();
    for (const std::uint32_t routine : {kWrapUp, kDecompCutsceneProg, kWinBattle, kLoseBattle, kUpdateSram}) {
        trace::runOnLoop([&] {
            const std::span<const std::uint8_t> original = image();
            std::vector<std::uint8_t> other(original.begin(), original.end());
            other[offsetOf(routine)] ^= 0xFF;
            EXPECT_THROW(DamageOracle{other}, std::runtime_error) << std::hex << routine;
        });
    }
}

// --- the list, by hand ---------------------------------------------------------------------------

ItemsObtainedScenario merging(std::array<BattleItem, game::kInventorySlots> inventory, battle::ItemsObtained list) {
    return ItemsObtainedScenario{.list = list, .inventory = inventory};
}

void expectAgreement(DamageOracle& oracle, const ItemsObtainedScenario& s, const char* what) {
    EXPECT_EQ(trace::differences(trace::portMergeItemsObtained(s), oracle.mergeItemsObtained(s)), "") << what;
}

TEST_F(BattleEndOracleTest, TheListByHand) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        {
            // An item added in the place its count names, the count past 16.
            ItemsObtainedScenario s;
            s.list.added = 17;
            s.item = ItemId::POTION;
            s.quantity = 3;
            EXPECT_EQ(trace::differences(trace::portAddItemObtained(s), oracle.addItemObtained(s)), "");
        }
        {
            // Onto a held item: 98 + 5 held to 99, and 200 + 100 keeping its low byte, 44.
            std::array<BattleItem, game::kInventorySlots> inventory{};
            inventory[0] = itemOf(ItemId::POTION, 98);
            inventory[1] = itemOf(ItemId::ETHER, 200);
            battle::ItemsObtained list;
            list.entries[0] = placeOf(ItemId::POTION, 5);
            list.entries[1] = placeOf(ItemId::ETHER, 100);
            expectAgreement(oracle, merging(inventory, list), "the 99 cap and the low byte");
        }
        {
            // A new item into the first empty slot, quantity and all.
            std::array<BattleItem, game::kInventorySlots> inventory{};
            inventory[1] = itemOf(ItemId::POTION, 1);
            battle::ItemsObtained list;
            list.entries[0] = placeOf(ItemId::THIEFKNIFE, 108);
            expectAgreement(oracle, merging(inventory, list), "a new item whole");
        }
        {
            // A full inventory stopping the merge, a held item waiting behind the stuck one.
            std::array<BattleItem, game::kInventorySlots> inventory{};
            inventory.fill(itemOf(ItemId::TONIC, 1));
            battle::ItemsObtained list;
            list.entries[0] = placeOf(ItemId::POTION, 1);
            list.entries[1] = placeOf(ItemId::TONIC, 1);
            expectAgreement(oracle, merging(inventory, list), "a full inventory");
        }
        {
            // The thirteenth merged: the walk on through the last three places to place 0.
            std::array<BattleItem, game::kInventorySlots> inventory{};
            inventory[0] = itemOf(ItemId::THIEFKNIFE, 50);
            battle::ItemsObtained list = battle::itemsObtainedAtBattleStart(
                {placeOf(ItemId::THIEFKNIFE, 108), placeOf(ItemId::SILK_ROBE, 112), placeOf(ItemId::EXCALIBUR, 136)});
            list.entries[12] = placeOf(ItemId::POTION, 1);
            list.added = 13;
            list.merged = 12;
            expectAgreement(oracle, merging(inventory, list), "the walk past place 12");
        }
        {
            // The walk past place 12 into a place no item's record could fill: the place merges as the item
            // it names and keeps every other byte as it was.
            battle::ItemsObtained list = battle::itemsObtainedAtBattleStart(
                {kNoRecordSaysThis, battle::kEmptyItemRecord, battle::kEmptyItemRecord});
            list.entries[12] = placeOf(ItemId::TONIC, 1);
            list.added = 13;
            list.merged = 12;
            expectAgreement(oracle, merging({}, list), "a place no record fills");
        }
    });
}

TEST_F(BattleEndOracleTest, TheWrapUpByHand) {
    OSTINATO_SKIP_WHEN_BRIEF();
    // Two hands holding, one marked and one not, someone morphed, an item still waiting in the list.
    EndingScenario s;
    battle::BattleState& state = s.state;
    state.inventory.items[0] = itemOf(ItemId::POTION, 98);
    state.at(battle::BattlerSlot::character(0)).itemInHand = ItemId::POTION;
    state.at(battle::BattlerSlot::character(2)).itemInHand = ItemId::ETHER;
    state.holdingItem.add(battle::BattlerSlot::character(0));
    state.itemsObtained.entries[0] = placeOf(ItemId::ELIXIR, 2);
    state.itemsObtained.added = 1;
    state.morphedBattler = battle::BattlerSlot::character(1);
    state.morphCounter = 0x80FF;
    s.cells.party.morphSupply = 200;
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        EXPECT_EQ(trace::differences(trace::portWrapUp(s), oracle.wrapUp(s)), "");
        for (const trace::UnwrittenRead& read : oracle.unwrittenReads()) {
            EXPECT_TRUE(trace::leftAsTheMachineHasIt(read.at)) << std::hex << read.at;
        }
    });
}

// --- drawn ---------------------------------------------------------------------------------------

TEST_F(BattleEndOracleTest, ItemsAddedSweep) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::mt19937 rng{trace::kSweepSeed};
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        for (int draw = 0; draw < kDraws; ++draw) {
            const ItemsObtainedScenario s = trace::drawItemsObtainedScenario(rng);
            const std::string differs = trace::differences(trace::portAddItemObtained(s), oracle.addItemObtained(s));
            ASSERT_EQ(differs, "") << "draw " << draw;
        }
    });
}

TEST_F(BattleEndOracleTest, ItemsMergedSweep) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::mt19937 rng{trace::kSweepSeed};
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        for (int draw = 0; draw < kDraws; ++draw) {
            const ItemsObtainedScenario s = trace::drawItemsObtainedScenario(rng);
            const std::string differs =
                trace::differences(trace::portMergeItemsObtained(s), oracle.mergeItemsObtained(s));
            ASSERT_EQ(differs, "") << "draw " << draw;
        }
    });
}

// The draws a sweep makes with a refresh pending: any, an empty slot's, and with a byte left below the first record.
struct RefreshesDrawn {
    int pending = 0;
    int emptySlot = 0;
    int handed = 0;

    void count(const EndingScenario& s) {
        const std::vector<int> refreshed = trace::slotsPendingARefresh(s);
        pending += refreshed.empty() ? 0 : 1;
        emptySlot += std::any_of(refreshed.begin(), refreshed.end(), [&](int position) {
                         return !s.state.at(battle::BattlerSlot::character(position)).actor;
                     }) ? 1 : 0;
        handed += s.actorLeftByTheFrame ? 1 : 0;
    }
    void expectEachReached() const {
        EXPECT_GT(pending, 0) << "no draw has a refresh pending";
        EXPECT_GT(emptySlot, 0) << "no draw has an empty slot's refresh pending";
        EXPECT_GT(handed, 0) << "no draw leaves a byte below the first record";
    }
};

TEST_F(BattleEndOracleTest, WrapUpSweep) {
    OSTINATO_SKIP_WHEN_BRIEF();
    std::mt19937 rng{trace::kSweepSeed};
    RefreshesDrawn drawn;
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        for (int draw = 0; draw < kDraws; ++draw) {
            const EndingScenario s = trace::drawEndingScenario(rng, oracle.cartridge());
            drawn.count(s);
            const std::string differs = trace::differences(trace::portWrapUp(s), oracle.wrapUp(s));
            ASSERT_EQ(differs, "") << "draw " << draw << ": " << trace::describe(s);
            for (const trace::UnwrittenRead& read : oracle.unwrittenReads()) {
                ASSERT_TRUE(trace::leftAsTheMachineHasIt(read.at)) << "draw " << draw << " read " << std::hex << read.at;
            }
        }
    });
    drawn.expectEachReached();
}

// --- the win, the loss and the write-back ---------------------------------------------------------

// Every cell the last call read was written first, but for the listed ones.
void expectEveryReadWritten(const DamageOracle& oracle, const std::string& what) {
    for (const trace::UnwrittenRead& read : oracle.unwrittenReads()) {
        EXPECT_TRUE(trace::leftAsTheMachineHasIt(read.at)) << what << " read " << std::hex << read.at;
    }
}

// Terra a level short with a Cat Hood, Locke fallen, Gau standing; two monsters fallen, one fled; on
// the Veldt; Strago's lores; the RNG somewhere.
EndingScenario byHand() {
    EndingScenario s;
    battle::BattleState& state = s.state;
    state = battleWithParty({CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::GAU});
    const CharacterPropId actors[] = {CharacterPropId::TERRA, CharacterPropId::LOCKE, CharacterPropId::GAU};
    for (int position = 0; position < 3; ++position) {
        battle::Battler& member = state.at(battle::BattlerSlot::character(position));
        member.present = true;
        member.actor = actors[position];
        member.record = static_cast<std::size_t>(position);
        member.recordIndex = battle::RecordIndex::ofRecord(*member.record);
        member.hp = 100;
        if (position != 1) {
            state.alive.add(battle::BattlerSlot::character(position));
        } else {
            member.status.set(StatusId::DEAD);
        }
    }
    state.at(battle::BattlerSlot::character(0)).relicEffects5.bits = 0x10;  // a Cat Hood
    state.allyCount = 2;
    state.party.characters[0].experience = 500;
    state.party.morphSupply = 40;
    state.switches.set(game::kMagicPointsEarnedSwitch);
    const auto fallen = [&](int position, int id, std::uint16_t experience, std::uint16_t gold, bool fell) {
        battle::Battler& monster = state.at(battle::BattlerSlot::monster(position));
        monster.present = true;
        monster.monster = static_cast<MonsterId>(id);
        monster.experience = experience;
        monster.gold = gold;
        if (fell) monster.status.set(StatusId::DEAD);
    };
    fallen(0, 7, 120, 40, true);
    fallen(2, 7, 120, 40, true);
    fallen(4, 30, 900, 900, false);
    state.loresLearned.set(3);
    state.rng = battle::BattleRng(77);
    state.startingFormation = static_cast<FormationId>(5);
    state.formation = static_cast<FormationId>(5);
    s.cells.party = state.party;
    return s;
}

TEST_F(BattleEndOracleTest, TheWinByHand) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const EndingScenario s = byHand();
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        EXPECT_EQ(trace::differences(trace::portWin(s), oracle.win(s)), "");
        expectEveryReadWritten(oracle, "the win");
        EndingScenario veldt = s;
        veldt.state.fieldFlags = battle::FieldBattleFlags::of(false, /*onTheVeldt=*/true, false);
        EXPECT_EQ(trace::differences(trace::portWin(veldt), oracle.win(veldt)), "") << "on the Veldt";
        EndingScenario colosseum = s;
        colosseum.state.colosseum = true;
        colosseum.state.colosseumPrize = ItemId::ELIXIR;
        EXPECT_EQ(trace::differences(trace::portWin(colosseum), oracle.win(colosseum)), "") << "the colosseum";
    });
}

TEST_F(BattleEndOracleTest, AColosseumWinWithNoPrizeRecordsTheLastRecordsTargetingAsTheFourteenthItem) {
    OSTINATO_SKIP_WHEN_BRIEF();
    // WinBattle :15300-15306 obtains the prize whatever it is; LoadItemProp returns for $FF before it
    // writes the targeting (:13992-13994), so the record carries the last one's, and its fifth byte is
    // the $FF written first (:13989-13990). As the fourteenth item it lands in a place the battle hands
    // back, and the merge stops on it.
    EndingScenario s = byHand();
    s.state.colosseum = true;
    s.state.colosseumPrize = std::nullopt;
    s.state.itemsObtained = battle::itemsObtainedAtBattleStart(battle::kEmptyItemsObtainedTail);
    s.state.itemsObtained.added = 13;
    s.state.itemsObtained.merged = 13;
    const std::uint8_t potion = itemOf(ItemId::POTION, 1).targeting.bits;
    s.state.inventory.lastRecordTargeting = Targeting{potion};
    const trace::EndingResult port = trace::portWin(s);
    EXPECT_EQ(port.itemsObtained.entries[13], (battle::ItemRecord{0xFF, 0x80, potion, 1, 0xFF}));
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        EXPECT_EQ(trace::differences(port, oracle.win(s)), "");
        expectEveryReadWritten(oracle, "the win with no prize");
    });
}

TEST_F(BattleEndOracleTest, TheLossByHand) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const EndingScenario s = byHand();
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        for (const std::optional<std::uint8_t> message :
             {std::optional<std::uint8_t>{}, std::optional<std::uint8_t>{battle::kMessageAnnihilated},
              std::optional<std::uint8_t>{battle::kMessageBanonFell}}) {
            EXPECT_EQ(trace::differences(trace::portLoss(s, message), oracle.loss(s, message)), "")
                << (message ? int{*message} : -1);
            expectEveryReadWritten(oracle, "the loss");
        }
    });
}

TEST_F(BattleEndOracleTest, TheWriteBackByHand) {
    OSTINATO_SKIP_WHEN_BRIEF();
    // Locke taken out of the party: the cartridge clears his whole party byte.
    EndingScenario s = byHand();
    s.state.takenFromTheParty.add(battle::BattlerSlot::character(1));
    s.cells.party.membership[1].backRow = true;
    s.state.party = s.cells.party;
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        EXPECT_EQ(trace::differences(trace::portWriteBack(s), oracle.writeBack(s)), "");
        expectEveryReadWritten(oracle, "the write-back");
    });
}

// --- a seat no record holds, at the battle's end ----------------------------------------------------

// The graphics bytes a scripted setup gives Kefka and Gestahl, which a seat no record holds keeps as its record
// index (InitParty :7829-7833): $15 and $16.
constexpr std::uint8_t kKefkasGraphicsByte = 0x15;
constexpr std::uint8_t kGestahlsGraphicsByte = 0x16;
// The record whose membership a seat with that index under 16 clears, and the inventory slot a seat whose index is
// none clears: RemoveChar's `stz $1850,x` (:11879-11885) at $1850 + $FF = $194F, slot 230's item id.
constexpr std::size_t kMembershipRecord = 5;
constexpr std::size_t kSlotNoIndexClears = 230;
constexpr std::uint8_t kSavedSeconds = 37;
constexpr std::uint32_t kStepsWalked = 0x123456;
constexpr std::uint32_t kStepsLowByte = 0xFF;

// byHand() with Locke's seat held by no record, its record index `index`, and taken from the party: UpdateSRAM
// removes it (:12095-12106) through RemoveChar, which clears the byte the index names past $1850 — a record's
// membership under 16, the saved play time's seconds at $15, the step count's low byte at $16, inventory slot 230's
// item id at none — before the battle's list is copied over the inventory (:12125-12134).
EndingScenario removedWithNoRecord(battle::RecordIndex index) {
    EndingScenario s = byHand();
    battle::Battler& seat = s.state.at(battle::BattlerSlot::character(1));
    seat.record = std::nullopt;
    seat.recordIndex = index;
    s.state.takenFromTheParty.add(battle::BattlerSlot::character(1));
    game::Party& party = s.cells.party;
    party.membership[kMembershipRecord] =
        game::PartyMembership{.party = 2, .slot = 1, .backRow = true, .enabled = true, .visible = true};
    party.playTimeAtLastSave.seconds = kSavedSeconds;
    party.steps = kStepsWalked;
    party.inventory[kSlotNoIndexClears] = game::InventorySlot{.item = ItemId::ELIXIR, .quantity = 2};
    s.state.party = party;
    return s;
}

// The write-back over each place, three ways: the port's, the cartridge's, and the byte cleared.
TEST_F(BattleEndOracleTest, ASeatWithNoRecordRemovedClearsTheByteItsIndexNames) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const EndingScenario membership = removedWithNoRecord(battle::RecordIndex::ofRecord(kMembershipRecord));
    const EndingScenario seconds = removedWithNoRecord(battle::RecordIndex::fromByte(kKefkasGraphicsByte));
    const EndingScenario steps = removedWithNoRecord(battle::RecordIndex::fromByte(kGestahlsGraphicsByte));
    const trace::WriteBackResult portMembership = trace::portWriteBack(membership);
    const trace::WriteBackResult portSeconds = trace::portWriteBack(seconds);
    const trace::WriteBackResult portSteps = trace::portWriteBack(steps);
    EXPECT_EQ(portMembership.cells.party.membership[kMembershipRecord].byte(), 0);
    EXPECT_EQ(portSeconds.cells.party.playTimeAtLastSave.seconds, 0);
    EXPECT_EQ(portSteps.cells.party.steps, kStepsWalked & ~kStepsLowByte);
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        const trace::WriteBackResult guestMembership = oracle.writeBack(membership);
        EXPECT_EQ(trace::differences(portMembership, guestMembership), "");
        EXPECT_EQ(guestMembership.cells.party.membership[kMembershipRecord].byte(), 0);
        const trace::WriteBackResult guestSeconds = oracle.writeBack(seconds);
        EXPECT_EQ(trace::differences(portSeconds, guestSeconds), "");
        EXPECT_EQ(guestSeconds.cells.party.playTimeAtLastSave.seconds, 0);
        const trace::WriteBackResult guestSteps = oracle.writeBack(steps);
        EXPECT_EQ(trace::differences(portSteps, guestSteps), "");
        EXPECT_EQ(guestSteps.cells.party.steps, kStepsWalked & ~kStepsLowByte);
    });
}

// A seat whose index is none clears inventory slot 230's item id, and the battle's list copied over the inventory
// after it writes the slot again: the slot ends as the battle's list holds it, three ways.
TEST_F(BattleEndOracleTest, ASeatWithNoIndexRemovedLeavesSlot230AsTheBattlesListHoldsIt) {
    OSTINATO_SKIP_WHEN_BRIEF();
    EndingScenario s = removedWithNoRecord(battle::RecordIndex::none());
    s.state.inventory.items[kSlotNoIndexClears] = itemOf(ItemId::POTION, 3);
    const trace::WriteBackResult port = trace::portWriteBack(s);
    EXPECT_EQ(port.inventory[kSlotNoIndexClears].item, ItemId::POTION);
    EXPECT_EQ(port.inventory[kSlotNoIndexClears].quantity, 3);
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        const trace::WriteBackResult guest = oracle.writeBack(s);
        EXPECT_EQ(trace::differences(port, guest), "");
        EXPECT_EQ(guest.inventory[kSlotNoIndexClears].item, ItemId::POTION);
    });
}

// A seat no record holds is rewarded through the record past the records, as one with a record (the win's loops,
// WinBattle :15389-15432): its equipment and its esper teach the spells of its actor's progress when the actor is
// under Gogo (`cmp #CHAR::GOGO`, :15395-15397), and an actor past Gogo learns nothing. Gau's seat made the record past
// the records' with Ramuh equipped there, in the first battle that gives magic points.
EndingScenario rewardedWithNoRecord(CharacterPropId actor) {
    EndingScenario s = byHand();
    battle::Battler& seat = s.state.at(battle::BattlerSlot::character(2));
    seat.actor = actor;
    seat.record = std::nullopt;
    seat.recordIndex = battle::RecordIndex::none();
    s.state.pastTheRecords.recordForNoRecord = s.cells.party.characters[2];
    s.state.pastTheRecords.recordForNoRecord.actor = actor;
    s.state.pastTheRecords.recordForNoRecord.esper = EquippedEsper::of(EsperId::RAMUH);
    std::uint16_t battle = 0;
    while (battle < kBattleMagicPoints.size() && magicPointsForBattle(battle) == 0) {
        ++battle;
    }
    s.state.startingFormation = static_cast<FormationId>(battle);
    s.state.formation = s.state.startingFormation;
    return s;
}

// The twelve learners' progress, a byte a spell.
std::vector<std::uint8_t> progressOf(const game::Party& party) {
    std::vector<std::uint8_t> bytes;
    for (const game::SpellProgress& learner : party.spells) {
        bytes.insert(bytes.end(), learner.progress.begin(), learner.progress.end());
    }
    return bytes;
}

// Each spell the esper teaches, learned on Cyan's progress: the port's and the cartridge's the same, and Cyan's
// progress moved from where it stood. Kefka's seat with Ramuh learns what it learns with no esper: nothing for the
// seat. The seat's level up with Ramuh's stamina bonus raises the first record's speed (battle/leveling.h), the same
// on both sides.
TEST_F(BattleEndOracleTest, ASeatWithNoRecordLearnsForItsActorUnderGogoAlone) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const EndingScenario cyan = rewardedWithNoRecord(CharacterPropId::CYAN);
    const EndingScenario kefka = rewardedWithNoRecord(CharacterPropId::KEFKA_1);
    EndingScenario kefkaWithNoEsper = kefka;
    kefkaWithNoEsper.state.pastTheRecords.recordForNoRecord.esper = EquippedEsper::none();
    const trace::EndingResult portCyan = trace::portWin(cyan);
    const trace::EndingResult portKefka = trace::portWin(kefka);
    const auto cyansProgress = [](const trace::EndingResult& result) {
        return result.cells.party.spells[static_cast<std::size_t>(CharacterPropId::CYAN)].progress;
    };
    EXPECT_NE(cyansProgress(portCyan), cyan.cells.party.spells[static_cast<std::size_t>(CharacterPropId::CYAN)].progress);
    EXPECT_EQ(progressOf(portKefka.cells.party), progressOf(trace::portWin(kefkaWithNoEsper).cells.party));
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        const trace::EndingResult guestCyan = oracle.win(cyan);
        EXPECT_EQ(trace::differences(portCyan, guestCyan), "");
        EXPECT_EQ(cyansProgress(guestCyan), cyansProgress(portCyan));
        const trace::EndingResult guestKefka = oracle.win(kefka);
        EXPECT_EQ(trace::differences(portKefka, guestKefka), "");
        EXPECT_EQ(progressOf(guestKefka.cells.party), progressOf(oracle.win(kefkaWithNoEsper).cells.party));
    });
}

// --- an empty slot refreshed at the wrap-up, on the frame of the call that reached it ------------------------
//
// A slot whose equipment-change flag is pending at the battle's end is refreshed by the wrap-up (_c24903 :12086,
// UpdateCharProp :5595-5631), and an empty slot, whose record index is none, from the record below the first
// (UpdateEquip :2295-2362): bytes of the frame the call that reached the wrap-up gives it. byHand()'s party leaves
// its fourth slot empty. Each case three ways: the cartridge on that frame, the port, and the record's sums worked
// out from the listing's bytes.

constexpr int kEmptySlot = 3;
constexpr std::uint8_t kChangedInTheMenu = 1;

// The record below the first as the wrap-up's refresh reads it at z-level 0, the listing's bytes: the actor at
// $15DB; $15F5 00, the high byte of the loop's `jsr CheckBattleEnd` return (:113), as its vigor; $15F6, the status
// ExecBattle pushes (field/battle.asm:75), $27 at z-level 0, as its speed and its armor; $15F7-$15F8 61 C1, the
// battle program's call's return, as its stamina and magic power; the first status byte the caller leaves at
// $15EF; $15FB-$15FC 00 00 as its shield and helmet; $15FE-$15FF 15 01, FieldMain's `jsr ExecBattle` return, as
// its relics; and its weapon in bank $7F, past the records.
game::CharacterRecord recordBelowTheFirstAtTheWrapUp(const EndingScenario& s, std::uint8_t actor, std::uint8_t status1) {
    constexpr std::uint8_t kStatusAtZLevel0 = 0x27;
    game::CharacterRecord record = battle::zeroedRecord();
    record.actor = static_cast<CharacterPropId>(actor);
    record.vigor = 0x00;
    record.speed = kStatusAtZLevel0;
    record.stamina = 0x61;
    record.magicPower = 0xC1;
    record.status.bytes[0] = status1;
    record.weapon = s.state.pastTheRecords.weaponBelowTheFirst;
    record.shield = static_cast<ItemId>(0x00);
    record.helmet = static_cast<ItemId>(0x00);
    record.armor = static_cast<ItemId>(kStatusAtZLevel0);
    record.relic1 = static_cast<ItemId>(0x15);
    record.relic2 = static_cast<ItemId>(0x01);
    return record;
}

// The routes to the wrap-up: the first status byte each caller leaves at $15EF, the low byte of WinBattle's and
// LoseBattle's `jsr _c24903` return (:15296, :15592) and at a special ending the bank of UpdateCharProp's
// `jsl UpdateEquip` return (:5623); and the actor the frame interrupt leaves at $15DB at the wrap-up's waits
// (BattleNMI btlgfx_main.asm:1632-1633), the accumulator's high byte after a win or a loss and X's low byte at a
// special ending.
struct WrapUpRoute {
    battle::WrapUpCaller caller;
    std::uint8_t status1;
    std::uint8_t interruptsActor;
};
constexpr WrapUpRoute kTheWin{.caller = battle::WrapUpCaller::TheWin, .status1 = 0x73, .interruptsActor = 0x00};
constexpr WrapUpRoute kTheLoss{.caller = battle::WrapUpCaller::TheLoss, .status1 = 0xD2, .interruptsActor = 0x00};
constexpr WrapUpRoute kASpecialEnding{
    .caller = battle::WrapUpCaller::ASpecialEnding, .status1 = 0xC2, .interruptsActor = 0x02};

// The bytes the status window's steps leave at $15DB after the wrap-up's last frame wait (UpdateCharText
// btlgfx_main.asm:9518-9536), each measured on the real machine: after a win, the high byte of the return of
// DrawCharInfo_02's `jsr DrawGaugeText` ($C1:6890, :15891) where a member is at the gauge step's menu position,
// and the low byte of the return of the blanking's `jsr DrawMenuLetter` ($C1:6827, :15802) where no one is; at a
// special ending, the low byte of the return of DrawGaugeText's `jsr DrawMenuKana` ($C1:6864, :15859) on a
// member's frame, and the high byte of the returns of DrawNum4's calls ($C1:693E, $C1:6941, :15976-15977) on the
// frame of an empty position whose HP step drew a member's HP.
constexpr std::uint8_t kGaugeCallsReturnHighByte = 0x68;
constexpr std::uint8_t kBlankingCallsReturnLowByte = 0x27;
constexpr std::uint8_t kGaugeLettersReturnLowByte = 0x64;
constexpr std::uint8_t kDigitCallsReturnHighByte = 0x69;

// byHand()'s battle with its empty slot's flag pending and `handed` left below the first record, ended by `route`'s
// caller on both sides: the two the same, and the slot's refreshed stats on each the record's sums — the vigor
// doubled up to 255, the speed, stamina, magic power, defense, magic defense, each hand's battle power and the run
// factor — for the actor handed or the interrupt's.
void expectTheEmptySlotRefreshedThroughItsFrame(DamageOracle& oracle, const WrapUpRoute& route,
                                                std::optional<std::uint8_t> handed) {
    EndingScenario s = byHand();
    trace::takeTheCartridgesTables(s.state, oracle.cartridge());
    s.state.equipmentChangeFlags[kEmptySlot] = kChangedInTheMenu;
    s.actorLeftByTheFrame = handed;
    trace::EndingResult port;
    trace::EndingResult guest;
    switch (route.caller) {
        case battle::WrapUpCaller::TheWin:
            port = trace::portWin(s);
            guest = oracle.win(s);
            break;
        case battle::WrapUpCaller::TheLoss:
            port = trace::portLoss(s, battle::kMessageAnnihilated);
            guest = oracle.loss(s, battle::kMessageAnnihilated);
            break;
        case battle::WrapUpCaller::ASpecialEnding:
            port = trace::portWrapUp(s);
            guest = oracle.wrapUp(s);
            break;
    }
    EXPECT_EQ(trace::differences(port, guest), "");
    expectEveryReadWritten(oracle, "the wrap-up's refresh");

    const std::uint8_t actor = handed.value_or(route.interruptsActor);
    const game::CharacterRecord below = recordBelowTheFirstAtTheWrapUp(s, actor, route.status1);
    const battle::DerivedStats sums =
        battle::deriveEquipment(below, s.state.characterProperties[static_cast<std::size_t>(actor)]);
    for (const trace::EndingResult* result : {&port, &guest}) {
        SCOPED_TRACE(result == &port ? "the port" : "the cartridge");
        ASSERT_TRUE(result->refresh.has_value());
        const std::optional<trace::RefreshedSlot>& slot = result->refresh->slots[kEmptySlot];
        ASSERT_TRUE(slot.has_value());
        EXPECT_EQ(slot->vigor, std::min(0xFF, 2 * sums.vigor));
        EXPECT_EQ(slot->speed, sums.speed);
        EXPECT_EQ(slot->stamina, sums.stamina);
        EXPECT_EQ(slot->magicPower, sums.magicPower);
        EXPECT_EQ(slot->defense, sums.defense);
        EXPECT_EQ(slot->magicDefense, sums.magicDefense);
        EXPECT_EQ(slot->weaponHandBattlePower, sums.weaponHand.battlePower);
        EXPECT_EQ(slot->shieldHandBattlePower, sums.shieldHand.battlePower);
        EXPECT_EQ(slot->runFactor, sums.runFactor);
    }
}

// After a win the first status byte is $73, whose Imp bit is set.
TEST_F(BattleEndOracleTest, AWinsWrapUpRefreshesAnEmptySlotThroughTheWinsFrame) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        expectTheEmptySlotRefreshedThroughItsFrame(oracle, kTheWin, std::nullopt);
    });
}

TEST_F(BattleEndOracleTest, ALossesWrapUpRefreshesAnEmptySlotThroughTheLossesFrame) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        expectTheEmptySlotRefreshedThroughItsFrame(oracle, kTheLoss, std::nullopt);
    });
}

TEST_F(BattleEndOracleTest, ASpecialEndingsWrapUpRefreshesAnEmptySlotThroughItsFrame) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        expectTheEmptySlotRefreshedThroughItsFrame(oracle, kASpecialEnding, std::nullopt);
    });
}

TEST_F(BattleEndOracleTest, AWinsWrapUpRefreshesAnEmptySlotAsTheGaugeCallLeftItsActor) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        expectTheEmptySlotRefreshedThroughItsFrame(oracle, kTheWin, kGaugeCallsReturnHighByte);
    });
}

TEST_F(BattleEndOracleTest, AWinsWrapUpRefreshesAnEmptySlotAsTheBlankingCallLeftItsActor) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        expectTheEmptySlotRefreshedThroughItsFrame(oracle, kTheWin, kBlankingCallsReturnLowByte);
    });
}

TEST_F(BattleEndOracleTest, ASpecialEndingsWrapUpRefreshesAnEmptySlotAsTheGaugeLettersLeftItsActor) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        expectTheEmptySlotRefreshedThroughItsFrame(oracle, kASpecialEnding, kGaugeLettersReturnLowByte);
    });
}

TEST_F(BattleEndOracleTest, ASpecialEndingsWrapUpRefreshesAnEmptySlotAsTheDigitsLeftItsActor) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        expectTheEmptySlotRefreshedThroughItsFrame(oracle, kASpecialEnding, kDigitCallsReturnHighByte);
    });
}

// --- the endings' returns in the trace ---------------------------------------------------------------
//
// Each ending check runs on its callers' frame and ends at the write-back's entry, past every return the trace
// logs: the trace logs each ending's entry and its return as the guest passes them, the wrap-up's inside the win's
// and the loss's (trace_log.h, kSnapshotRoutines).

// The enter and return lines of the trace's snapshots, in order: routine, how, address.
std::vector<std::string> snapshotLandings(const std::vector<std::string>& lines) {
    std::vector<std::string> landings;
    for (const std::string& line : lines) {
        const std::size_t snapshot = line.find(" snapshot ");
        if (snapshot == std::string::npos) {
            continue;
        }
        const std::string rest = line.substr(snapshot + std::string{" snapshot "}.size());
        if (rest.find(" enter $") != std::string::npos || rest.find(" return $") != std::string::npos) {
            landings.push_back(rest);
        }
    }
    return landings;
}

TEST_F(BattleEndOracleTest, TheTraceLogsAnEndingsReturnAtItsLanding) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const EndingScenario s = byHand();
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        oracle.trace(true);
        (void)oracle.win(s);
        EXPECT_EQ(snapshotLandings(oracle.takeTrace()),
                  (std::vector<std::string>{"WinBattle enter $C2:5D57", "_c24903 enter $C2:4903",
                                            "_c24903 return $C2:5D74", "WinBattle return $C2:488F"}));
        (void)oracle.loss(s, battle::kMessageAnnihilated);
        EXPECT_EQ(snapshotLandings(oracle.takeTrace()),
                  (std::vector<std::string>{"LoseBattle enter $C2:5FCA", "_c24903 enter $C2:4903",
                                            "_c24903 return $C2:5FD3", "LoseBattle return $C2:4831"}));
        (void)oracle.wrapUp(s);
        EXPECT_EQ(snapshotLandings(oracle.takeTrace()),
                  (std::vector<std::string>{"_c24903 enter $C2:4903", "_c24903 return $C2:48A4"}));
        oracle.trace(false);
    });
}

// Each ending check waits where the shipped game's ending does: the wrap-up's frame waits inside the win and the
// loss at a stack pointer of $15E0, below the end check's return, the caller's, its `php` or `pha` and the wrap-up's
// own return; the wrap-up alone's at $15E3, below the end check's return and its own. Each wait lies the six bytes
// BtlGfx_01 pushes below the graphics call's stack pointer (btlgfx_main.asm:393-395).
TEST_F(BattleEndOracleTest, EachEndingCheckWaitsWhereItsCallersPutTheWait) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const EndingScenario s = byHand();
    withStartedOracle(image(), [&](DamageOracle& oracle) {
        const auto expectTheWaitsAt = [&](std::uint16_t wait, const char* what) {
            int waits = 0;
            for (const trace::GraphicsCall& call : oracle.graphicsCalls()) {
                if (call.command == cartridge::graphics::kOneFrame) {
                    EXPECT_EQ(call.stackPointer - cartridge::routines::kGraphicsProgramBytesToTheWait, wait) << what;
                    ++waits;
                }
            }
            EXPECT_GT(waits, 0) << what;
        };
        (void)oracle.win(s);
        expectTheWaitsAt(0x15E0, "the win");
        (void)oracle.loss(s, battle::kMessageAnnihilated);
        expectTheWaitsAt(0x15E0, "the loss");
        (void)oracle.wrapUp(s);
        expectTheWaitsAt(0x15E3, "the wrap-up alone");
    });
}

template <typename Port, typename Guest>
void sweep(DamageOracle& oracle, Port port, Guest guest) {
    std::mt19937 rng{trace::kSweepSeed};
    RefreshesDrawn drawn;
    for (int draw = 0; draw < kDraws; ++draw) {
        const EndingScenario s = trace::drawWinScenario(rng, oracle.cartridge());
        drawn.count(s);
        const std::string differs = trace::differences(port(s), guest(oracle, s));
        ASSERT_EQ(differs, "") << "draw " << draw << ": " << trace::describe(s);
        for (const trace::UnwrittenRead& read : oracle.unwrittenReads()) {
            ASSERT_TRUE(trace::leftAsTheMachineHasIt(read.at)) << "draw " << draw << " read " << std::hex << read.at;
        }
    }
    drawn.expectEachReached();
}

TEST_F(BattleEndOracleTest, WinSweep) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        sweep(oracle, [](const EndingScenario& s) { return trace::portWin(s); },
              [](DamageOracle& o, const EndingScenario& s) { return o.win(s); });
    });
}

TEST_F(BattleEndOracleTest, LossSweep) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        sweep(oracle, [](const EndingScenario& s) { return trace::portLoss(s, battle::kMessageAnnihilated); },
              [](DamageOracle& o, const EndingScenario& s) { return o.loss(s, battle::kMessageAnnihilated); });
    });
}

TEST_F(BattleEndOracleTest, WriteBackSweep) {
    OSTINATO_SKIP_WHEN_BRIEF();
    withStartedOracle(image(), [](DamageOracle& oracle) {
        sweep(oracle, [](const EndingScenario& s) { return trace::portWriteBack(s); },
              [](DamageOracle& o, const EndingScenario& s) { return o.writeBack(s); });
    });
}

}  // namespace
}  // namespace ostinato::test
