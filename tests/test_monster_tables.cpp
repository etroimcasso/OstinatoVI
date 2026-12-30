// Full-corpus tests of the six monster satellite tables: steal/drop items,
// rage, sketch, control, special-attack animation, and vertical alignment.
// The byte-equivalence tests assert EVERY packed record is byte-identical to
// the ROM bytes (no subset) and that every entry's identity field matches
// its position; the semantic tests exercise the lookups and the structural
// invariants the tables carry (rage/control BATTLE slots, control NONE
// padding, the named animation and alignment surfaces).

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include <gtest/gtest.h>

#include "data/monster_align.h"
#include "data/monster_attacks.h"
#include "data/monster_items.h"
#include "data/monster_special_anim.h"

#include "ostinato/attack_id.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_attack_animation.h"
#include "ostinato/monster_id.h"
#include "ostinato/monster_vertical_alignment.h"

#include "fixtures/monster_align_expected.h"
#include "fixtures/monster_control_expected.h"
#include "fixtures/monster_items_expected.h"
#include "fixtures/monster_rage_expected.h"
#include "fixtures/monster_sketch_expected.h"
#include "fixtures/monster_special_anim_expected.h"

namespace {

// Full corpus: identity fields on both sides match the position, and one
// memcmp per packed record catches slot-order, padding, and symbol drift
// against the ROM bytes in a single comparison.
template <typename Table, typename Fixture>
void expectTablesByteIdentical(const Table& table, const Fixture& fixture) {
    ASSERT_EQ(table.size(), fixture.size());
    for (std::size_t i = 0; i < table.size(); ++i) {
        EXPECT_EQ(fixture[i].id, i) << "fixture entry " << i;
        EXPECT_EQ(static_cast<std::size_t>(table[i].id), i)
            << "table entry " << i;
        EXPECT_EQ(std::memcmp(&table[i].record, &fixture[i].record,
                              sizeof(fixture[i].record)), 0)
            << "monster index " << i;
    }
}

TEST(MonsterItems, AllRecordsAreByteIdenticalToRom) {
    expectTablesByteIdentical(ostinato::monsterItems(),
                              ostinato::test::kExpectedMonsterItemsEntries);
}

// The lookup indexes by MonsterId. GUARD's row is hand-traced from
// monster_items.asm's "; 0: guard" block: steal POTION/TONIC, drop
// TONIC/EMPTY.
TEST(MonsterItems, LookupSurface) {
    using ostinato::ItemId;

    const auto& guard = ostinato::getMonsterItems(ostinato::MonsterId::GUARD);
    EXPECT_EQ(guard.rareSteal, ItemId::POTION);
    EXPECT_EQ(guard.commonSteal, ItemId::TONIC);
    EXPECT_EQ(guard.rareDrop, ItemId::TONIC);
    EXPECT_EQ(guard.commonDrop, ItemId::EMPTY);
}

// --- the run the win's drop reads (battle_main.asm:15487-15494) ------------------

namespace {

// A run whose every byte is its own offset's low byte, so a read names the offset it was made at.
const std::array<std::uint8_t, ostinato::kMonsterItemsRunBytes>& runOfOffsets() {
    static const std::array<std::uint8_t, ostinato::kMonsterItemsRunBytes> run = [] {
        std::array<std::uint8_t, ostinato::kMonsterItemsRunBytes> bytes{};
        for (std::size_t at = 0; at < bytes.size(); ++at) {
            bytes[at] = static_cast<std::uint8_t>(at);
        }
        return bytes;
    }();
    return run;
}

// A run of nothing but ItemId::EMPTY with a Thunderblade and a Jewel Ring in its last two bytes.
const std::array<std::uint8_t, ostinato::kMonsterItemsRunBytes>& runEndingInTwoItems() {
    static const std::array<std::uint8_t, ostinato::kMonsterItemsRunBytes> run = [] {
        std::array<std::uint8_t, ostinato::kMonsterItemsRunBytes> bytes{};
        bytes.fill(static_cast<std::uint8_t>(ostinato::ItemId::EMPTY));
        bytes[0xFFFE] = static_cast<std::uint8_t>(ostinato::ItemId::THUNDERBLADE);
        bytes[0xFFFF] = static_cast<std::uint8_t>(ostinato::ItemId::JEWEL_RING);
        return bytes;
    }();
    return run;
}

}  // namespace

// Every monster's own record gives its drops: the rare drop for a rare roll, the common for a common one.
TEST(MonsterItems, EveryMonsterDropsFromItsOwnRecordInTheCompiledRun) {
    const ostinato::MonsterItemsRun run = ostinato::compiledMonsterItemsRun();
    for (const ostinato::MonsterItemsEntry& entry : ostinato::monsterItems()) {
        const auto index = static_cast<std::uint16_t>(entry.id);
        EXPECT_EQ(ostinato::droppedItem(run, index, true), entry.record.rareDrop) << index;
        EXPECT_EQ(ostinato::droppedItem(run, index, false), entry.record.commonDrop) << index;
    }
}

// The compiled run is the table's 1,536 bytes and ItemId::EMPTY after them.
TEST(MonsterItems, TheCompiledRunIsTheTableAndNothingAfterIt) {
    const ostinato::MonsterItemsRun run = ostinato::compiledMonsterItemsRun();
    const auto& fixture = ostinato::test::kExpectedMonsterItemsEntries;
    for (std::size_t i = 0; i < fixture.size(); ++i) {
        const auto& record = fixture[i].record;
        EXPECT_EQ(run[4 * i + 0], record.rareSteal) << i;
        EXPECT_EQ(run[4 * i + 1], record.commonSteal) << i;
        EXPECT_EQ(run[4 * i + 2], record.rareDrop) << i;
        EXPECT_EQ(run[4 * i + 3], record.commonDrop) << i;
    }
    for (std::size_t at = 4 * fixture.size(); at < run.size(); ++at) {
        ASSERT_EQ(run[at], static_cast<std::uint8_t>(ostinato::ItemId::EMPTY)) << at;
    }
}

// A slot holding no monster has the index word $FFFF: a common drop reads the run's second-to-last byte and a rare
// drop its last. Over the compiled run both are nothing.
TEST(MonsterItems, ASlotHoldingNoMonsterReadsTheRunsLastTwoBytes) {
    const ostinato::MonsterItemsRun run{runEndingInTwoItems()};
    EXPECT_EQ(ostinato::droppedItem(run, 0xFFFF, false), ostinato::ItemId::THUNDERBLADE);
    EXPECT_EQ(ostinato::droppedItem(run, 0xFFFF, true), ostinato::ItemId::JEWEL_RING);
    const ostinato::MonsterItemsRun compiled = ostinato::compiledMonsterItemsRun();
    EXPECT_EQ(ostinato::droppedItem(compiled, 0xFFFF, false), ostinato::ItemId::EMPTY);
    EXPECT_EQ(ostinato::droppedItem(compiled, 0xFFFF, true), ostinato::ItemId::EMPTY);
}

// The offset is two plus four times the index kept to sixteen bits, plus one for the pair's second byte: an index
// of $4000 is record 0's pair; $7FFF reads the run's last byte for a common drop and the one before for a rare one;
// from $8000 the index's top bit trades the two, so $8000 reads offset 3 for a rare drop and 2 for a common one.
TEST(MonsterItems, TheOffsetIsFourTimesTheIndexKeptToSixteenBits) {
    const ostinato::MonsterItemsRun compiled = ostinato::compiledMonsterItemsRun();
    const auto& guard = ostinato::getMonsterItems(ostinato::MonsterId::GUARD);
    EXPECT_EQ(ostinato::droppedItem(compiled, 0x4000, true), guard.rareDrop);
    EXPECT_EQ(ostinato::droppedItem(compiled, 0x4000, false), guard.commonDrop);

    const ostinato::MonsterItemsRun offsets{runOfOffsets()};
    const auto readAt = [&](std::uint16_t index, bool rare) {
        return static_cast<std::uint8_t>(ostinato::droppedItem(offsets, index, rare));
    };
    EXPECT_EQ(readAt(0x0001, true), 6);
    EXPECT_EQ(readAt(0x0001, false), 7);
    EXPECT_EQ(readAt(0x7FFF, true), 0xFE);
    EXPECT_EQ(readAt(0x7FFF, false), 0xFF);
    EXPECT_EQ(readAt(0x8000, true), 3);
    EXPECT_EQ(readAt(0x8000, false), 2);
    EXPECT_EQ(readAt(0x8001, true), 7);
    EXPECT_EQ(readAt(0x8001, false), 6);
}

TEST(MonsterRage, AllRecordsAreByteIdenticalToRom) {
    expectTablesByteIdentical(ostinato::monsterRages(),
                              ostinato::test::kExpectedMonsterRageEntries);
}

// Slot 0 is structurally always BATTLE (the upstream macro supplies it —
// monster_rage.asm:3-5); the table covers the consumers' 8-bit index space
// only. GUARD's second slot is hand-traced (SPECIAL).
TEST(MonsterRage, BattleSlotInvariantAndLookup) {
    using ostinato::AttackId;

    const auto table = ostinato::monsterRages();
    EXPECT_EQ(table.size(), 256u);
    for (const auto& entry : table) {
        EXPECT_EQ(entry.record.attacks[0], AttackId::BATTLE)
            << "monster index " << static_cast<std::size_t>(entry.id);
    }

    const auto& guard = ostinato::getMonsterRage(ostinato::MonsterId::GUARD);
    EXPECT_EQ(guard.attacks[1], AttackId::SPECIAL);
}

TEST(MonsterSketch, AllRecordsAreByteIdenticalToRom) {
    expectTablesByteIdentical(ostinato::monsterSketches(),
                              ostinato::test::kExpectedMonsterSketchEntries);
}

// GUARD's and NINJA's rows are hand-traced from monster_sketch.asm's first
// invocations; slot 1 is the 3/4 pick, slot 0 the 1/4 one.
TEST(MonsterSketch, LookupSurface) {
    using ostinato::AttackId;
    using ostinato::MonsterId;

    const auto& guard = ostinato::getMonsterSketch(MonsterId::GUARD);
    EXPECT_EQ(guard.attacks[0], AttackId::BATTLE);
    EXPECT_EQ(guard.attacks[1], AttackId::BATTLE);

    const auto& ninja = ostinato::getMonsterSketch(MonsterId::NINJA);
    EXPECT_EQ(ninja.attacks[0], AttackId::FIRE_SKEAN);
    EXPECT_EQ(ninja.attacks[1], AttackId::WATER_EDGE);
}

TEST(MonsterControl, AllRecordsAreByteIdenticalToRom) {
    expectTablesByteIdentical(ostinato::monsterControls(),
                              ostinato::test::kExpectedMonsterControlEntries);
}

// Slot 0 is structurally always BATTLE and blank macro arguments emit the
// NONE sentinel (monster_control.asm:3-20). GUARD's row is all-blank;
// NINJA's is fully populated — both hand-traced.
TEST(MonsterControl, EmptySlotSentinelsAndLookup) {
    using ostinato::AttackId;
    using ostinato::MonsterId;

    for (const auto& entry : ostinato::monsterControls()) {
        EXPECT_EQ(entry.record.attacks[0], AttackId::BATTLE)
            << "monster index " << static_cast<std::size_t>(entry.id);
    }

    const auto& guard = ostinato::getMonsterControl(MonsterId::GUARD);
    EXPECT_EQ(guard.attacks[1], AttackId::NONE);
    EXPECT_EQ(guard.attacks[2], AttackId::NONE);
    EXPECT_EQ(guard.attacks[3], AttackId::NONE);

    const auto& ninja = ostinato::getMonsterControl(MonsterId::NINJA);
    EXPECT_EQ(ninja.attacks[1], AttackId::FIRE_SKEAN);
    EXPECT_EQ(ninja.attacks[2], AttackId::WATER_EDGE);
    EXPECT_EQ(ninja.attacks[3], AttackId::BOLT_EDGE);
}

// Full corpus: every animation enumerator's underlying value matches the
// ROM byte and every identity field matches its position. GUARD's CRITICAL
// and MAG_ROADER_1's WHEEL are hand-traced spot checks of the named
// surface.
TEST(MonsterSpecialAnim, AllValuesMatchRom) {
    using ostinato::MonsterAttackAnimation;
    using ostinato::MonsterId;

    const auto table = ostinato::monsterSpecialAnims();
    const auto& fixture = ostinato::test::kExpectedMonsterSpecialAnimEntries;
    ASSERT_EQ(table.size(), fixture.size());
    for (std::size_t i = 0; i < table.size(); ++i) {
        EXPECT_EQ(fixture[i].id, i) << "fixture entry " << i;
        EXPECT_EQ(static_cast<std::size_t>(table[i].id), i)
            << "table entry " << i;
        EXPECT_EQ(static_cast<std::uint8_t>(table[i].specialAnim),
                  fixture[i].specialAnim)
            << "monster index " << i;
    }

    EXPECT_EQ(ostinato::monsterSpecialAnim(MonsterId::GUARD),
              MonsterAttackAnimation::CRITICAL);
    EXPECT_EQ(ostinato::monsterSpecialAnim(MonsterId::MAG_ROADER_1),
              MonsterAttackAnimation::WHEEL);
}

// Full corpus: every alignment enumerator's underlying value matches the
// ROM byte and every identity field matches its position. GUARD (ground),
// TRAPPER (ceiling — one of only three records), and PTERODON (flying) are
// hand-traced spot checks of the named surface.
TEST(MonsterAlign, AllValuesMatchRom) {
    using ostinato::MonsterId;
    using ostinato::MonsterVerticalAlignment;

    const auto table = ostinato::monsterAlignments();
    const auto& fixture = ostinato::test::kExpectedMonsterAlignEntries;
    ASSERT_EQ(table.size(), fixture.size());
    EXPECT_EQ(table.size(), 256u);
    for (std::size_t i = 0; i < table.size(); ++i) {
        EXPECT_EQ(fixture[i].id, i) << "fixture entry " << i;
        EXPECT_EQ(static_cast<std::size_t>(table[i].id), i)
            << "table entry " << i;
        EXPECT_EQ(static_cast<std::uint8_t>(table[i].alignment),
                  fixture[i].alignment)
            << "monster index " << i;
    }

    EXPECT_EQ(ostinato::getMonsterAlignment(MonsterId::GUARD),
              MonsterVerticalAlignment::GROUND);
    EXPECT_EQ(ostinato::getMonsterAlignment(MonsterId::TRAPPER),
              MonsterVerticalAlignment::CEILING);
    EXPECT_EQ(ostinato::getMonsterAlignment(MonsterId::PTERODON),
              MonsterVerticalAlignment::FLYING);
}

}  // namespace
