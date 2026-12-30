#include "data/battle_tables.h"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

#include "data/battle_commands.h"

namespace ostinato {

namespace {

// The dance/background tables are in key order, so a key indexes its own row.
// Everything the accessors do rests on that, so it is checked at compile time.
constexpr bool danceOrder() {
    for (std::size_t i = 0; i < kDanceBackgrounds.size(); ++i) {
        if (kDanceBackgrounds[i].dance != static_cast<DanceId>(i)) {
            return false;
        }
    }
    return true;
}

constexpr bool backgroundOrder() {
    for (std::size_t i = 0; i < kBackgroundDances.size(); ++i) {
        if (kBackgroundDances[i].background !=
            static_cast<BattleBackgroundId>(i)) {
            return false;
        }
    }
    return true;
}

constexpr bool itemTypeOrder() {
    for (std::size_t i = 0; i < kItemTypeBattleFlags.size(); ++i) {
        if (kItemTypeBattleFlags[i].type != static_cast<ItemType>(i)) {
            return false;
        }
    }
    return true;
}

constexpr bool characterOrder() {
    for (std::size_t i = 0; i < kDesperationAttacks.size(); ++i) {
        if (kDesperationAttacks[i].character != static_cast<CharacterId>(i)) {
            return false;
        }
    }
    return true;
}

static_assert(danceOrder(), "kDanceBackgrounds must be in dance order");
static_assert(backgroundOrder(),
              "kBackgroundDances must be in background order");
static_assert(itemTypeOrder(),
              "kItemTypeBattleFlags must be in item-type order");
static_assert(characterOrder(),
              "kDesperationAttacks must be in character order");

constexpr std::size_t kBitsInAByte = 8;

// Bit n % 8 of byte n / 8 of the sixteen bytes a pick test reads from its
// table's start.
bool pickTestAllows(std::span<const std::uint8_t, kRandomPickTestedBytes> table, BattleCommandId command) {
    const auto n = static_cast<std::uint8_t>(command);
    assert((n & kRemovedCommandBit) == 0 && "the pick skips a removed row before it tests");
    return (table[n / kBitsInAByte] & (1u << (n % kBitsInAByte))) != 0;
}

}  // namespace

BattleBackgroundId danceBackground(DanceId dance) {
    const auto i = static_cast<std::size_t>(dance);
    assert(i < kDanceBackgrounds.size() && "dance out of range");
    return kDanceBackgrounds[i].background;
}

DanceId backgroundDance(BattleBackgroundId background) {
    const auto i = static_cast<std::size_t>(background);
    assert(i < kBackgroundDances.size() && "battle background out of range");
    return kBackgroundDances[i].dance;
}

std::int16_t equipEvadeBoost(std::uint8_t rating) {
    assert(rating < kEquipEvadeBoost.size() && "evade rating out of range");
    return kEquipEvadeBoost[rating].boost;
}

std::uint8_t aiCommandSize(AiScriptCommand command) {
    const auto first = static_cast<std::uint8_t>(kAiCommandSizes.front().command);
    const auto value = static_cast<std::uint8_t>(command);
    assert(value >= first && "not an AI script command");
    const auto i = static_cast<std::size_t>(value - first);
    assert(i < kAiCommandSizes.size() && "not an AI script command");
    return kAiCommandSizes[i].size;
}

ItemTypeBattleFlags itemTypeBattleFlags(ItemType type) {
    const auto i = static_cast<std::size_t>(type);
    assert(i < kItemTypeBattleFlags.size() && "item type out of range");
    return kItemTypeBattleFlags[i].flags;
}

AttackId desperationAttack(CharacterId character) {
    const auto i = static_cast<std::size_t>(character);
    assert(i < kDesperationAttacks.size() && "character out of range");
    return kDesperationAttacks[i].attack;
}

MagicOrderRun compiledMagicOrderRun() {
    static const std::array<std::uint8_t, kMagicOrderRunBytes> run = [] {
        std::array<std::uint8_t, kMagicOrderRunBytes> bytes{};
        std::size_t at = 0;
        for (const auto* band : {&kBlackMagicOrder, &kEffectMagicOrder, &kWhiteMagicOrder}) {
            for (const MagicOrderOffsetEntry& entry : *band) {
                bytes[at++] = static_cast<std::uint8_t>(entry.offset);
            }
        }
        return bytes;
    }();
    return run;
}

RandomPickRun compiledRandomPickRun() {
    static const std::array<std::uint8_t, kRandomPickRunBytes> run = [] {
        std::array<std::uint8_t, kRandomPickRunBytes> bytes{};
        std::size_t at = 0;
        for (const BattleCommandSet* table : {&kConfusedAllowedCommands, &kBerserkAllowedCommands}) {
            for (const std::uint8_t byte : table->bytes) {
                bytes[at++] = byte;
            }
        }
        return bytes;
    }();
    return run;
}

bool confusedPickAllows(RandomPickRun run, BattleCommandId command) {
    return pickTestAllows(run.first<kRandomPickTestedBytes>(), command);
}

bool berserkPickAllows(RandomPickRun run, BattleCommandId command) {
    return pickTestAllows(run.subspan<sizeof(BattleCommandSet)>(), command);
}

}  // namespace ostinato
