// What the game keeps from a battle run on the cartridge, read off its cells as the field takes it back
// (cartridge::resultOn()): each field read from the cells laid, the bits and the field's page read against the
// battle's beginning, and the outcome the ending decided, or the switches' where none was.

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <variant>
#include <vector>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/items_obtained.h"
#include "cartridge/calls.h"
#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/lay/item_records.h"
#include "cartridge/machine.h"
#include "cartridge/read/write_back.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "oracle/damage_oracle.h"
#include "retropp/memory_region.h"
#include "vanilla_rom.h"
#include "with_cartridge.h"

namespace ostinato::test {
namespace {

using namespace cartridge::cells;

// A machine with nothing of a battle run on it: every escape hands back the stack pointer it was given.
class NoHooks final : public cartridge::MachineHooks {
public:
    std::uint16_t enterTheBattle(std::uint16_t stackPointer) override { return stackPointer; }
    void battleProgramBegan() override {}
    void loopResumed() override {}
    void reachedTheFrameWait() override {}
    std::uint16_t endTheStep(std::uint16_t stackPointer, bool) override { return stackPointer; }
    std::uint16_t leaveTheStep(std::uint16_t stackPointer) override { return stackPointer; }
    std::uint16_t graphicsCalled(const cartridge::GraphicsCall& call) override { return call.stackPointer; }
    std::uint16_t resetVectorReached(std::uint16_t stackPointer) override { return stackPointer; }
    void soundCalled(const cartridge::SoundCall&) override {}
};

// The Veldt battle the beginning has met, the one the battle meets and a second one.
constexpr std::size_t kVeldtBattleMetBefore = 5;
constexpr std::size_t kVeldtBattleMet = 300;
constexpr std::size_t kAnotherVeldtBattle = 301;
// Two cells of the field's page a spell order of 6 or 7 writes, and the bytes they hold before and after.
constexpr std::size_t kScratchpadCell = 0x24;
constexpr std::size_t kMapCell = 0x8B;
constexpr std::uint8_t kPageByteBefore = 0x11;
constexpr std::uint8_t kPageByteAfter = 0x22;

class CartridgeResultTest : public ::testing::Test {
public:
    static void SetUpTestSuite() { image_ = new std::vector<std::uint8_t>{vanillaRom()}; }
    static void TearDownTestSuite() {
        delete image_;
        image_ = nullptr;
    }

    // `work` run on a started machine.
    static void onAMachine(const std::function<void(retropp::Vm::SNES&)>& work) {
        trace::runOnLoop([&] {
            NoHooks hooks;
            cartridge::Machine machine{assets::stripCopierHeader(*image_), hooks};
            machine.start();
            work(machine.vm());
        });
    }

private:
    static inline std::vector<std::uint8_t>* image_ = nullptr;
};

void writeByte(retropp::Vm::SNES& vm, std::uint32_t at, std::uint8_t byte) {
    vm.write(retropp::MemoryRegion{.at = at, .size = 1}, std::span<const std::uint8_t>(&byte, 1));
}

void writeBytes(retropp::Vm::SNES& vm, std::uint32_t at, std::span<const std::uint8_t> bytes) {
    vm.write(retropp::MemoryRegion{.at = at, .size = static_cast<std::uint32_t>(bytes.size())}, bytes);
}

void setVeldtBit(retropp::Vm::SNES& vm, std::size_t battle) {
    const auto at = static_cast<std::uint32_t>(kVeldtBattles + battle / 8);
    const std::uint8_t byte = vm.read(retropp::MemoryRegion{.at = at, .size = 1})[0];
    writeByte(vm, at, static_cast<std::uint8_t>(byte | 1u << (battle % 8)));
}

// The switches as their cells hold them, with `switchNumber` set.
void setSwitch(retropp::Vm::SNES& vm, int switchNumber) {
    game::BattleSwitches switches;
    switches.variables.fill(0);
    switches.set(switchNumber);
    writeBytes(vm, kSavedVariables, switches.variables);
}

// The outcome a close with none decided reads from the switches laid.
battle::BattleOutcome outcomeFromSwitch(std::optional<int> switchNumber) {
    std::optional<battle::BattleOutcome> outcome;
    CartridgeResultTest::onAMachine([&](retropp::Vm::SNES& vm) {
        game::BattleSwitches none;
        none.variables.fill(0);
        writeBytes(vm, kSavedVariables, none.variables);
        const cartridge::RunBeginning beginning = cartridge::beginningOn(vm);
        if (switchNumber) {
            setSwitch(vm, *switchNumber);
        }
        outcome = cartridge::resultOn(vm, beginning, std::nullopt).outcome;
    });
    return *outcome;
}

battle::BattleEndReason endedFor(const battle::BattleOutcome& outcome) {
    const auto* ended = std::get_if<battle::BattleEnded>(&outcome);
    return ended != nullptr ? ended->reason : battle::BattleEndReason::FinalBattleNextStage;
}

// The cells the write-back reads, each laid, come back in their fields: a record, its party byte, the party played,
// an inventory slot, a switch, what lies past the records' first byte, the items obtained's last places, the byte
// after the background and the field's flags.
TEST_F(CartridgeResultTest, TheCellsTheWriteBackReadsComeBackInEveryField) {
    OSTINATO_SKIP_WHEN_BRIEF();
    constexpr std::uint16_t kHp = 1234;
    constexpr std::uint8_t kPartyByte = 0x41;
    constexpr std::uint8_t kPartyPlayedLaid = 2;
    constexpr std::size_t kSlot = 7;
    constexpr std::uint8_t kItem = 0x5A;
    constexpr std::uint8_t kQuantity = 9;
    constexpr std::uint8_t kByteAfterTheBackground = 0x33;
    constexpr std::uint8_t kFieldFlagsLaid = 0x44;
    battle::ItemsObtainedTail tail = battle::kEmptyItemsObtainedTail;
    tail[1][0] = kItem;
    onAMachine([&](retropp::Vm::SNES& vm) {
        const cartridge::RunBeginning beginning = cartridge::beginningOn(vm);
        game::CharacterRecord record = game::recordFromBytes(
            vm.read(retropp::MemoryRegion{.at = kCharacterRecords, .size = kRecordSize}));
        record.hp = kHp;
        writeBytes(vm, kCharacterRecords, game::recordBytes(record));
        writeByte(vm, kRecordPartyBytes, kPartyByte);
        writeByte(vm, kPartyPlayed, kPartyPlayedLaid);
        writeByte(vm, static_cast<std::uint32_t>(kSavedItems + kSlot), kItem);
        writeByte(vm, static_cast<std::uint32_t>(kSavedQuantities + kSlot), kQuantity);
        setSwitch(vm, game::kRanOutOfTimeSwitch);
        writeBytes(vm, kItemsObtainedTailRecords, cartridge::detail::recordsOf(tail));
        writeByte(vm, kByteAfterTheBackgroundCell, kByteAfterTheBackground);
        writeByte(vm, kFieldFlags, kFieldFlagsLaid);
        const battle::BattleResult result = cartridge::resultOn(vm, beginning, battle::BattleWon{});
        EXPECT_EQ(result.party.characters[0].hp, kHp);
        EXPECT_EQ(result.party.membership[0].byte(), kPartyByte);
        EXPECT_EQ(result.party.currentParty, kPartyPlayedLaid);
        EXPECT_EQ(static_cast<std::uint8_t>(result.party.inventory[kSlot].item), kItem);
        EXPECT_EQ(result.party.inventory[kSlot].quantity, kQuantity);
        EXPECT_TRUE(result.switches.isSet(game::kRanOutOfTimeSwitch));
        EXPECT_EQ(result.itemsObtainedTail, tail);
        EXPECT_EQ(result.byteAfterTheBackground, kByteAfterTheBackground);
        EXPECT_EQ(result.fieldFlags.bits, kFieldFlagsLaid);
    });
}

// The ending decided is the outcome, whatever the switches say.
TEST_F(CartridgeResultTest, TheEndingDecidedIsTheOutcome) {
    OSTINATO_SKIP_WHEN_BRIEF();
    onAMachine([&](retropp::Vm::SNES& vm) {
        const cartridge::RunBeginning beginning = cartridge::beginningOn(vm);
        setSwitch(vm, game::kPartyDefeatedSwitch);
        const battle::BattleResult result = cartridge::resultOn(
            vm, beginning, battle::BattleEnded{.reason = battle::BattleEndReason::GauLeapt});
        EXPECT_EQ(endedFor(result.outcome), battle::BattleEndReason::GauLeapt);
    });
}

// A close with no ending decided reads the switches as the field does: none of them a win, the party defeated a loss
// with no message, and ran out of time, the timer run out and Zone Eater each their ending.
TEST_F(CartridgeResultTest, ACloseWithNoEndingDecidedAndNoSwitchIsAWin) {
    OSTINATO_SKIP_WHEN_BRIEF();
    EXPECT_TRUE(std::holds_alternative<battle::BattleWon>(outcomeFromSwitch(std::nullopt)));
}

TEST_F(CartridgeResultTest, ACloseWithNoEndingDecidedAndThePartyDefeatedIsALossWithNoMessage) {
    OSTINATO_SKIP_WHEN_BRIEF();
    const battle::BattleOutcome outcome = outcomeFromSwitch(game::kPartyDefeatedSwitch);
    const auto* lost = std::get_if<battle::BattleLost>(&outcome);
    ASSERT_NE(lost, nullptr);
    EXPECT_FALSE(lost->message);
}

TEST_F(CartridgeResultTest, ACloseWithNoEndingDecidedReadsTheThreeEndingSwitches) {
    OSTINATO_SKIP_WHEN_BRIEF();
    EXPECT_EQ(endedFor(outcomeFromSwitch(game::kRanOutOfTimeSwitch)), battle::BattleEndReason::RanOutOfTime);
    EXPECT_EQ(endedFor(outcomeFromSwitch(game::kTimerExpiredSwitch)), battle::BattleEndReason::TimerExpired);
    EXPECT_EQ(endedFor(outcomeFromSwitch(game::kEatenByZoneEaterSwitch)), battle::BattleEndReason::EatenByZoneEater);
}

// The Veldt formation is the one Veldt bit set since the beginning; a bit set before is not; two set is no battle's.
TEST_F(CartridgeResultTest, TheVeldtFormationIsTheOneBitSetSinceTheBeginning) {
    OSTINATO_SKIP_WHEN_BRIEF();
    onAMachine([&](retropp::Vm::SNES& vm) {
        setVeldtBit(vm, kVeldtBattleMetBefore);
        const cartridge::RunBeginning beginning = cartridge::beginningOn(vm);
        EXPECT_FALSE(cartridge::resultOn(vm, beginning, battle::BattleWon{}).veldtFormation);
        setVeldtBit(vm, kVeldtBattleMet);
        EXPECT_EQ(cartridge::resultOn(vm, beginning, battle::BattleWon{}).veldtFormation,
                  static_cast<FormationId>(kVeldtBattleMet));
        setVeldtBit(vm, kAnotherVeldtBattle);
        EXPECT_THROW(static_cast<void>(cartridge::resultOn(vm, beginning, battle::BattleWon{})), std::logic_error);
    });
}

// Shadow and Gau have left when their bits, set at the beginning, are clear at the close; a bit clear at the beginning
// is no leaving.
TEST_F(CartridgeResultTest, ShadowAndGauLeaveWhenTheirBitsAreClearedSinceTheBeginning) {
    OSTINATO_SKIP_WHEN_BRIEF();
    onAMachine([&](retropp::Vm::SNES& vm) {
        writeByte(vm, kAvailableCharacters, 0);
        writeByte(vm, kStoryFlags, 0);
        const cartridge::RunBeginning neither = cartridge::beginningOn(vm);
        battle::BattleResult result = cartridge::resultOn(vm, neither, battle::BattleWon{});
        EXPECT_FALSE(result.shadowLeftParty);
        EXPECT_FALSE(result.gauLeftParty);
        writeByte(vm, kAvailableCharacters, kShadowAvailableBit);
        writeByte(vm, kStoryFlags, kGauRecruitedBit);
        const cartridge::RunBeginning both = cartridge::beginningOn(vm);
        result = cartridge::resultOn(vm, both, battle::BattleWon{});
        EXPECT_FALSE(result.shadowLeftParty);
        EXPECT_FALSE(result.gauLeftParty);
        writeByte(vm, kAvailableCharacters, 0);
        writeByte(vm, kStoryFlags, 0);
        result = cartridge::resultOn(vm, both, battle::BattleWon{});
        EXPECT_TRUE(result.shadowLeftParty);
        EXPECT_TRUE(result.gauLeftParty);
    });
}

// The field's page comes back as the cells whose bytes changed since the beginning: a cell written with the byte it
// held is no change.
TEST_F(CartridgeResultTest, TheFieldsPageComesBackAsTheCellsThatChanged) {
    OSTINATO_SKIP_WHEN_BRIEF();
    onAMachine([&](retropp::Vm::SNES& vm) {
        writeByte(vm, static_cast<std::uint32_t>(kFieldDirectPageCopy + kScratchpadCell), kPageByteBefore);
        writeByte(vm, static_cast<std::uint32_t>(kFieldDirectPageCopy + kMapCell), kPageByteBefore);
        const cartridge::RunBeginning beginning = cartridge::beginningOn(vm);
        writeByte(vm, static_cast<std::uint32_t>(kFieldDirectPageCopy + kScratchpadCell), kPageByteAfter);
        writeByte(vm, static_cast<std::uint32_t>(kFieldDirectPageCopy + kMapCell), kPageByteBefore);
        const battle::BattleResult result = cartridge::resultOn(vm, beginning, battle::BattleWon{});
        battle::FieldDirectPageWrites expected;
        expected.cells[kScratchpadCell] = kPageByteAfter;
        EXPECT_EQ(result.fieldDirectPage, expected);
    });
}

}  // namespace
}  // namespace ostinato::test
