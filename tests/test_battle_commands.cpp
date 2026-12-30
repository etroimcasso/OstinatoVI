// Full-corpus tests of the battle-command data: BattleCmdProp (the table's 32
// rows) and the command-domain satellite tables — the three membership masks,
// the three command-id lists, the two per-command mappings (ATB delay,
// targeting-init byte), and the two pair tables (relic swaps, command->base
// attack). The tests assert every row matches the source's bytes; the semantic
// tests exercise the GetBitPtr-order membership, the random pick's two tests over
// the run it reads, the CommandTargetingInit field decode, the accessors and the
// properties of every command byte.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>

#include <gtest/gtest.h>

#include "data/battle_commands.h"
#include "data/battle_tables.h"

#include "ostinato/attack_id.h"
#include "ostinato/battle_command_flags.h"
#include "ostinato/battle_command_id.h"

#include "fixtures/battle_cmd_prop_expected.h"
#include "fixtures/battle_cmd_tables_expected.h"
#include "party_test_support.h"

namespace {

using ostinato::BattleCommandId;
using ostinato::BattleCommandFlags;

std::uint8_t u8(BattleCommandId c) { return static_cast<std::uint8_t>(c); }

// The table's 32 rows match the source's bytes, in command-id order; rows $1E
// and $1F hold no flags and MENU targeting.
TEST(BattleCmdProp, RecordsAreByteIdenticalToRom) {
    const auto table = ostinato::battleCommandProperties();
    ASSERT_EQ(table.size(), ostinato::test::kExpectedBattleCmdProp.size());
    ASSERT_EQ(table.size(), 32u);
    for (std::size_t i = 0; i < table.size(); ++i) {
        EXPECT_EQ(ostinato::test::kExpectedBattleCmdProp[i].index, i);
        EXPECT_EQ(u8(table[i].command), i) << "command order at " << i;
        EXPECT_EQ(std::memcmp(&table[i].record,
                              ostinato::test::kExpectedBattleCmdProp[i].bytes.data(),
                              sizeof(table[i].record)),
                  0) << "record " << i;
    }
    for (std::size_t pad = 30; pad < 32; ++pad) {
        EXPECT_EQ(table[pad].record.flags.bits, 0x00);
        EXPECT_EQ(table[pad].record.targeting.bits, 0xFF);
    }
}

// With no cartridge, every command byte past the table's rows reads zeros.
TEST(BattleCmdProp, TheCompiledPropertiesOfEveryCommandByteAreTheTablesThenZeros) {
    const auto all = ostinato::compiledBattleCommandProperties();
    for (std::size_t command = 0; command < all.size(); ++command) {
        const std::uint8_t* expected = command < ostinato::test::kExpectedBattleCmdProp.size()
                                           ? ostinato::test::kExpectedBattleCmdProp[command].bytes.data()
                                           : nullptr;
        const std::uint8_t zeros[2] = {0, 0};
        EXPECT_EQ(std::memcmp(&all[command], expected != nullptr ? expected : zeros, sizeof(all[command])), 0)
            << "command byte " << command;
    }
}

// Read from bytes, command byte c's properties are the two bytes c rows past
// the start.
TEST(BattleCmdProp, ThePropertiesReadFromBytesAreTwoBytesPerCommandByte) {
    std::array<std::uint8_t, ostinato::kCommandBytes * 2> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::uint8_t>(i * 7 + 3);
    }
    const ostinato::BattleCommandPropertiesByCommand all = ostinato::battleCommandPropertiesFrom(bytes);
    for (std::size_t command = 0; command < all.size(); ++command) {
        EXPECT_EQ(all[command].flags.bits, bytes[2 * command]) << command;
        EXPECT_EQ(all[command].targeting.bits, bytes[2 * command + 1]) << command;
    }
    EXPECT_THROW((void)ostinato::battleCommandPropertiesFrom(std::span(bytes).first(bytes.size() - 1)),
                 std::invalid_argument);
}

// FIGHT to MAGITEK are the menu's commands; the rows after them are the
// battle's own (CalcCmdDelay's `cmp #$1e`, battle_main.asm:621).
TEST(BattleCmdProp, TheMenusCommandsAreFightToMagitek) {
    EXPECT_TRUE(ostinato::isMenuCommand(BattleCommandId::FIGHT));
    EXPECT_TRUE(ostinato::isMenuCommand(BattleCommandId::MAGITEK));
    EXPECT_FALSE(ostinato::isMenuCommand(BattleCommandId{0x1E}));
    EXPECT_FALSE(ostinato::isMenuCommand(BattleCommandId::NONE));
}

// The three command-membership masks are byte-identical to the ROM four-byte
// masks.
TEST(BattleCommandMasks, AreByteIdenticalToRom) {
    EXPECT_EQ(std::memcmp(&ostinato::kConfusedAllowedCommands,
                          ostinato::test::kExpectedConfusedCmd.data(), 4), 0);
    EXPECT_EQ(std::memcmp(&ostinato::kBerserkAllowedCommands,
                          ostinato::test::kExpectedBerserkCmd.data(), 4), 0);
    EXPECT_EQ(std::memcmp(&ostinato::kRetargetCommands,
                          ostinato::test::kExpectedRetargetCmd.data(), 4), 0);
}

// has() reads the GetBitPtr bit order (command n -> byte n/8, bit n%8).
TEST(BattleCommandMasks, MembershipUsesGetBitPtrOrder) {
    EXPECT_TRUE(ostinato::kConfusedAllowedCommands.has(BattleCommandId::FIGHT));
    EXPECT_TRUE(ostinato::kConfusedAllowedCommands.has(BattleCommandId::MAGITEK));
    EXPECT_FALSE(ostinato::kConfusedAllowedCommands.has(BattleCommandId::ITEM));

    EXPECT_TRUE(ostinato::kBerserkAllowedCommands.has(BattleCommandId::RAGE));
    EXPECT_TRUE(ostinato::kBerserkAllowedCommands.has(BattleCommandId::JUMP));
    EXPECT_FALSE(ostinato::kBerserkAllowedCommands.has(BattleCommandId::MAGIC));

    EXPECT_TRUE(ostinato::kRetargetCommands.has(BattleCommandId::DANCE));
    EXPECT_TRUE(ostinato::kRetargetCommands.has(BattleCommandId::BUSHIDO));
    EXPECT_FALSE(ostinato::kRetargetCommands.has(BattleCommandId::FIGHT));
}

// The bytes past the menu's commands the cartridge's run lets through its confused test (RandCharAction
// :692-696, GetBitPtr :13474-13489), and the ones it lets through both tests (:699-703).
constexpr std::array<std::uint8_t, 23> kPastTheMenusTheConfusedTestLetsThrough = {
    0x20, 0x26, 0x30, 0x36, 0x3D, 0x41, 0x48, 0x49, 0x4A, 0x4C, 0x50, 0x51,
    0x52, 0x59, 0x5B, 0x64, 0x68, 0x69, 0x6C, 0x72, 0x73, 0x78, 0x79};
constexpr std::array<std::uint8_t, 10> kPastTheMenusBothTestsLetThrough = {
    0x30, 0x48, 0x49, 0x4C, 0x52, 0x59, 0x64, 0x68, 0x73, 0x78};

bool holds(std::span<const std::uint8_t> bytes, std::uint8_t byte) {
    for (const std::uint8_t held : bytes) {
        if (held == byte) {
            return true;
        }
    }
    return false;
}

// Over the cartridge's run, every byte under 128: the menu's commands pass as the two masks hold them, and past
// them the confused test lets through $20, $26, $30 and twenty bytes past the table of commands, the two tests
// together $30 and nine of the twenty.
TEST(RandomPickRun, TheTestsLetThroughWhatTheCartridgesRunHolds) {
    const ostinato::RandomPickRun run{ostinato::test::kCartridgesRandomPickRun};
    for (int n = 0; n < 0x80; ++n) {
        const auto command = static_cast<BattleCommandId>(n);
        const bool confused = ostinato::confusedPickAllows(run, command);
        const bool both = confused && ostinato::berserkPickAllows(run, command);
        if (ostinato::isMenuCommand(command)) {
            EXPECT_EQ(confused, ostinato::kConfusedAllowedCommands.has(command)) << n;
            EXPECT_EQ(ostinato::berserkPickAllows(run, command), ostinato::kBerserkAllowedCommands.has(command)) << n;
            continue;
        }
        EXPECT_EQ(confused, holds(kPastTheMenusTheConfusedTestLetsThrough, static_cast<std::uint8_t>(n))) << n;
        EXPECT_EQ(both, holds(kPastTheMenusBothTestsLetThrough, static_cast<std::uint8_t>(n))) << n;
    }
}

// With no cartridge, the run is the two masks and zeros. The confused test reads the berserk mask for a command of 32
// to 63, as on the cartridge, whose run holds the same eight bytes first, and zeros from 64 on; the berserk test
// reads zeros from 32 on.
TEST(RandomPickRun, TheCompiledRunIsTheTwoMasksAndZerosPastThem) {
    const ostinato::RandomPickRun compiled = ostinato::compiledRandomPickRun();
    const ostinato::RandomPickRun cartridge{ostinato::test::kCartridgesRandomPickRun};
    constexpr int kTwoMasksCommands = 2 * ostinato::BattleCommandSet::kCommands;
    for (int n = 0; n < 0x80; ++n) {
        const auto command = static_cast<BattleCommandId>(n);
        EXPECT_EQ(ostinato::confusedPickAllows(compiled, command),
                  n < kTwoMasksCommands && ostinato::confusedPickAllows(cartridge, command))
            << n;
        EXPECT_EQ(ostinato::berserkPickAllows(compiled, command),
                  n < ostinato::BattleCommandSet::kCommands && ostinato::kBerserkAllowedCommands.has(command))
            << n;
    }
}

// The three command-id lists match the ROM bytes; each value names its command.
TEST(BattleCommandLists, AreByteIdenticalToRom) {
    ASSERT_EQ(ostinato::kRandomHandlerCommands.size(), 10u);
    for (std::size_t i = 0; i < ostinato::kRandomHandlerCommands.size(); ++i) {
        EXPECT_EQ(u8(ostinato::kRandomHandlerCommands[i]),
                  ostinato::test::kExpectedRandCmdId[i]) << "rand " << i;
    }
    ASSERT_EQ(ostinato::kUpdateStateCommands.size(), 8u);
    for (std::size_t i = 0; i < ostinato::kUpdateStateCommands.size(); ++i) {
        EXPECT_EQ(u8(ostinato::kUpdateStateCommands[i]),
                  ostinato::test::kExpectedUpdateCmdId[i]) << "update " << i;
    }
    ASSERT_EQ(ostinato::kInitFunctionCommands.size(), 6u);
    for (std::size_t i = 0; i < ostinato::kInitFunctionCommands.size(); ++i) {
        EXPECT_EQ(u8(ostinato::kInitFunctionCommands[i]),
                  ostinato::test::kExpectedInitCmdId[i]) << "init " << i;
    }
}

// The per-command ATB delay mapping matches the source, all 32 rows in order;
// rows $1E and $1F hold 0.
TEST(CommandAdvanceWait, IsByteIdenticalToRom) {
    ASSERT_EQ(ostinato::kCommandAdvanceWait.size(), 32u);
    for (std::size_t i = 0; i < ostinato::kCommandAdvanceWait.size(); ++i) {
        EXPECT_EQ(u8(ostinato::kCommandAdvanceWait[i].command), i);
        EXPECT_EQ(ostinato::kCommandAdvanceWait[i].wait,
                  ostinato::test::kExpectedCmdDelay[i]) << "delay " << i;
    }
    EXPECT_EQ(ostinato::test::kExpectedCmdDelay[30], 0x00);
    EXPECT_EQ(ostinato::test::kExpectedCmdDelay[31], 0x00);
}

// The per-command targeting-init mapping matches the ROM byte for byte.
TEST(CommandTargetingInitTable, IsByteIdenticalToRom) {
    ASSERT_EQ(ostinato::kCommandTargetingInit.size(), 30u);
    for (std::size_t i = 0; i < ostinato::kCommandTargetingInit.size(); ++i) {
        EXPECT_EQ(u8(ostinato::kCommandTargetingInit[i].command), i);
        EXPECT_EQ(ostinato::kCommandTargetingInit[i].init.bits,
                  ostinato::test::kExpectedCmdTarget[i]) << "target " << i;
    }
}

// The paired tables map each row's two named columns; assert each column
// against its own ROM table.
TEST(BattleCommandPairs, AreByteIdenticalToRom) {
    ASSERT_EQ(ostinato::kRelicCommandSwaps.size(), 5u);
    for (std::size_t i = 0; i < ostinato::kRelicCommandSwaps.size(); ++i) {
        EXPECT_EQ(u8(ostinato::kRelicCommandSwaps[i].from),
                  ostinato::test::kExpectedRelicCmd1[i]) << "relic from " << i;
        EXPECT_EQ(u8(ostinato::kRelicCommandSwaps[i].to),
                  ostinato::test::kExpectedRelicCmd2[i]) << "relic to " << i;
    }
    ASSERT_EQ(ostinato::kCommandAttackBases.size(), 5u);
    for (std::size_t i = 0; i < ostinato::kCommandAttackBases.size(); ++i) {
        EXPECT_EQ(u8(ostinato::kCommandAttackBases[i].command),
                  ostinato::test::kExpectedCmdWithAttack[i]) << "cmd " << i;
        EXPECT_EQ(static_cast<std::uint8_t>(ostinato::kCommandAttackBases[i].attackBase),
                  ostinato::test::kExpectedCmdAttackOffset[i]) << "attack " << i;
    }
}

// CommandTargetingInit splits its byte into three non-overlapping fields
// ($E1|$18|$06 == $FF): FIGHT($20) sets directBits, MORPH($18) sets
// initialTarget, THROW($06) sets dispatchIndex.
TEST(CommandTargetingInit, FieldDecode) {
    const auto fight = ostinato::commandTargetingInit(BattleCommandId::FIGHT);
    EXPECT_EQ(fight.directBits(), 0x20);
    EXPECT_EQ(fight.initialTarget(), 0x00);
    EXPECT_EQ(fight.dispatchIndex(), 0x00);

    const auto morph = ostinato::commandTargetingInit(BattleCommandId::MORPH);
    EXPECT_EQ(morph.directBits(), 0x00);
    EXPECT_EQ(morph.initialTarget(), 0x18);
    EXPECT_EQ(morph.dispatchIndex(), 0x00);

    const auto th = ostinato::commandTargetingInit(BattleCommandId::THROW);
    EXPECT_EQ(th.directBits(), 0x00);
    EXPECT_EQ(th.initialTarget(), 0x00);
    EXPECT_EQ(th.dispatchIndex(), 0x06);
}

// The command accessors hand-trace to the ROM values.
TEST(BattleCommandAccessors, Trace) {
    const auto& fight = ostinato::battleCommandProperties(BattleCommandId::FIGHT);
    EXPECT_TRUE(fight.flags.has(BattleCommandFlags::GOGO));
    EXPECT_TRUE(fight.flags.has(BattleCommandFlags::IMP));
    EXPECT_EQ(fight.targeting.bits, 0x41);  // MANUAL | ENEMY

    const auto& item = ostinato::battleCommandProperties(BattleCommandId::ITEM);
    EXPECT_FALSE(item.flags.has(BattleCommandFlags::UNKNOWN));
    EXPECT_EQ(item.targeting.bits, 0xFF);  // MENU

    EXPECT_EQ(ostinato::commandAdvanceWait(BattleCommandId::JUMP), 224);
    EXPECT_EQ(ostinato::commandAdvanceWait(BattleCommandId::FIGHT), 16);
    EXPECT_EQ(ostinato::commandTargetingInit(BattleCommandId::SKETCH).bits, 0x80);
}

}  // namespace
