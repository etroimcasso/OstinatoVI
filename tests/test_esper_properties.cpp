// Full-corpus test of the esper properties table.
// The byte-equivalence test asserts EVERY one of the 27
// packed records is byte-identical to the ROM's 11-byte record (no subset)
// and that every entry's identity field matches its position in the
// $36-based GENJU index space; the semantic tests exercise the lookup, the
// rate-first pair order, and the blank-slot / missing-bonus sentinels.

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>

#include <gtest/gtest.h>

#include "data/esper_properties.h"

#include "ostinato/attack_id.h"
#include "ostinato/esper_bonus.h"
#include "ostinato/esper_id.h"

#include "fixtures/genju_prop_expected.h"

namespace {

// Full corpus: identity fields on both sides match the position (offset by
// the first esper id), and one memcmp per packed record compares its eleven
// bytes with the source's, so a field, a pair or a sentinel out of place fails.
TEST(EsperProperties, AllRecordsAreByteIdenticalToRom) {
    ASSERT_EQ(ostinato::kEsperProperties.size(),
              ostinato::test::kExpectedEsperEntries.size());
    for (std::size_t i = 0; i < ostinato::kEsperProperties.size(); ++i) {
        const auto& expected = ostinato::test::kExpectedEsperEntries[i];
        EXPECT_EQ(expected.id, i + ostinato::test::kExpectedEsperFirstId)
            << "fixture entry " << i;
        EXPECT_EQ(static_cast<std::size_t>(ostinato::kEsperProperties[i].id),
                  static_cast<std::size_t>(expected.id))
            << "table entry " << i;
        EXPECT_EQ(std::memcmp(&ostinato::kEsperProperties[i].record,
                              &expected.record, 11), 0)
            << "esper index " << i;
    }
}

// The lookup indexes by EsperId ($36..$50). Spot-check named records'
// semantic surfaces against values hand-traced from genju_prop.asm: Ramuh's
// rate-first pairs, and Starlet's bonus.
TEST(EsperProperties, LookupSemanticSurface) {
    using ostinato::AttackId;
    using ostinato::EsperBonus;
    using ostinato::EsperId;
    using ostinato::getEsperProperties;

    const auto& ramuh = getEsperProperties(EsperId::RAMUH);
    EXPECT_EQ(ramuh.spells[0].learnRate, 10u);
    EXPECT_EQ(ramuh.spells[0].spell, AttackId::BOLT);
    EXPECT_EQ(ramuh.spells[1].learnRate, 2u);
    EXPECT_EQ(ramuh.spells[1].spell, AttackId::BOLT_2);
    EXPECT_EQ(ramuh.spells[2].learnRate, 5u);
    EXPECT_EQ(ramuh.spells[2].spell, AttackId::POISON);
    EXPECT_EQ(ramuh.bonus, EsperBonus::STAMINA_1);

    const auto& starlet = getEsperProperties(EsperId::STARLET);
    EXPECT_EQ(starlet.spells[0].learnRate, 25u);
    EXPECT_EQ(starlet.spells[0].spell, AttackId::CURE);
    EXPECT_EQ(starlet.bonus, EsperBonus::STAMINA_2);
}

// Empty slots and missing bonuses come from the upstream macro's blank-arg
// semantics: Ragnarok holds one spell + four blank slots + no bonus; Shiva
// holds five spells + no bonus (bonus-less is independent of slot count).
TEST(EsperProperties, BlankSlotAndMissingBonusSentinels) {
    using ostinato::AttackId;
    using ostinato::EsperBonus;
    using ostinato::EsperId;
    using ostinato::getEsperProperties;

    const auto& ragnarok = getEsperProperties(EsperId::RAGNAROK);
    EXPECT_EQ(ragnarok.spells[0].learnRate, 1u);
    EXPECT_EQ(ragnarok.spells[0].spell, AttackId::ULTIMA);
    for (std::size_t slot = 1; slot < 5; ++slot) {
        EXPECT_EQ(ragnarok.spells[slot].learnRate, 0u) << "slot " << slot;
        EXPECT_EQ(ragnarok.spells[slot].spell, AttackId::NONE)
            << "slot " << slot;
    }
    EXPECT_EQ(ragnarok.bonus, EsperBonus::NONE);

    const auto& shiva = getEsperProperties(EsperId::SHIVA);
    EXPECT_EQ(shiva.spells[4].spell, AttackId::CURE);
    EXPECT_EQ(shiva.bonus, EsperBonus::NONE);
}

// With no cartridge, the esper properties of every esper number are the twenty-seven records and zeros
// past them.
TEST(EsperProperties, TheCompiledPropertiesOfEveryNumberAreTheTablesThenZeros) {
    const auto all = ostinato::compiledEsperProperties();
    const ostinato::EsperProperties zeros{};
    for (std::size_t number = 0; number < all.size(); ++number) {
        const void* expected = number < ostinato::kEsperProperties.size()
                                   ? static_cast<const void*>(&ostinato::kEsperProperties[number].record)
                                   : static_cast<const void*>(&zeros);
        EXPECT_EQ(std::memcmp(&all[number], expected, sizeof(ostinato::EsperProperties)), 0) << number;
    }
}

// Read from bytes, number n's properties are the eleven bytes n records past the start (GetGenjuPropPtr,
// battle_main.asm:16116).
TEST(EsperProperties, ThePropertiesReadFromBytesAreElevenBytesPerNumber) {
    std::array<std::uint8_t, ostinato::kEsperNumbers * sizeof(ostinato::EsperProperties)> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::uint8_t>(i * 5 + 1);
    }
    const ostinato::EsperPropertiesByNumber all = ostinato::esperPropertiesFrom(bytes);
    for (std::size_t number = 0; number < all.size(); ++number) {
        EXPECT_EQ(std::memcmp(&all[number], bytes.data() + number * 11, 11), 0) << number;
    }
    EXPECT_THROW((void)ostinato::esperPropertiesFrom(std::span(bytes).first(bytes.size() - 1)), std::invalid_argument);
}

}  // namespace
