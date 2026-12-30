#include "data/level_up.h"

#include <cassert>
#include <cstddef>

namespace ostinato {

namespace {

// Every progression table is in level order from its first level (the steps'
// from kFirstProgressionLevel, the curves' from kFirstCurveLevel), so a level
// indexes its own row. The accessors rest on that.
template <typename Table>
constexpr bool levelOrder(const Table& table, std::uint8_t first) {
    for (std::size_t i = 0; i < table.size(); ++i) {
        if (table[i].level != first + i) {
            return false;
        }
    }
    return true;
}

constexpr bool levelModOrder() {
    for (std::size_t i = 0; i < kCharacterLevelModifiers.size(); ++i) {
        const auto expected =
            static_cast<LevelMod>(i * (static_cast<std::size_t>(LevelMod::HIGH)));
        if (kCharacterLevelModifiers[i].mod != expected) {
            return false;
        }
    }
    return true;
}

static_assert(levelOrder(kLevelUpExp, kFirstProgressionLevel), "kLevelUpExp must be in level order");
static_assert(levelOrder(kLevelUpHp, kFirstCurveLevel), "kLevelUpHp must be in level order");
static_assert(levelOrder(kLevelUpMpEn, kFirstCurveLevel), "kLevelUpMpEn must be in level order");
static_assert(levelOrder(kLevelUpMpJp, kFirstCurveLevel), "kLevelUpMpJp must be in level order");
static_assert(levelModOrder(),
              "kCharacterLevelModifiers must be in level-mod order");
static_assert(kLevelUpExp.back().level == kMaxLevel && kLevelUpHp.back().level == kMaxLevel &&
                  kLevelUpMpEn.back().level == kMaxLevel && kLevelUpMpJp.back().level == kMaxLevel,
              "the progression tables must end at the maximum level");

// The row of `level` in the experience steps.
std::size_t stepIndex(std::uint8_t level) {
    assert(level >= kFirstProgressionLevel && level <= kMaxLevel &&
           "level out of range");
    return static_cast<std::size_t>(level - kFirstProgressionLevel);
}

// The row of `level` in the HP and MP curves.
std::size_t curveIndex(std::uint8_t level) {
    assert(level >= kFirstCurveLevel && level <= kMaxLevel &&
           "level out of range");
    return static_cast<std::size_t>(level - kFirstCurveLevel);
}

// The run begins two bytes before the steps; each step is a little-endian word.
constexpr std::size_t kBytesBeforeTheSteps = 2;
constexpr std::size_t kStepBytes = sizeof(std::uint16_t);
constexpr unsigned kBitsPerByte = 8;

// The level check's need is 8 times the words' sum, kept to 24 bits.
constexpr std::uint32_t kLevelExperienceScale = 8;
constexpr std::uint32_t kLow24Bits = 0xFFFFFF;

std::uint16_t wordAt(LevelUpExpRun run, std::uint16_t offset) {
    return static_cast<std::uint16_t>(run[offset] | (run[offset + 1u] << kBitsPerByte));
}

}  // namespace

LevelUpExpRun compiledLevelUpExpRun() {
    static const std::array<std::uint8_t, kLevelUpExpRunBytes> run = [] {
        std::array<std::uint8_t, kLevelUpExpRunBytes> bytes{};
        std::size_t at = kBytesBeforeTheSteps;
        for (const LevelUpExpEntry& entry : kLevelUpExp) {
            bytes[at++] = static_cast<std::uint8_t>(entry.exp);
            bytes[at++] = static_cast<std::uint8_t>(entry.exp >> kBitsPerByte);
        }
        return bytes;
    }();
    return run;
}

std::uint32_t experienceNeededToLevelUp(LevelUpExpRun run, std::uint8_t level) {
    assert(level < kMaxLevel && "the level check stops at the maximum level");
    // The offset is sixteen bits wide. It starts at twice the level, and the
    // word there is added before each step down of two, until the offset is
    // zero: the words at twice the level down to 2. A level of 0 adds the word
    // at 0 first and goes round through 65,534 down to 2, adding every word of
    // the run. The sum of at most 32,768 words fits 32 bits; the need is 8 times
    // it kept to 24 bits, which is what the check's carry byte and its three
    // shifts leave.
    std::uint16_t offset = static_cast<std::uint16_t>(level * kStepBytes);
    std::uint32_t sum = 0;
    do {
        sum += wordAt(run, offset);
        offset = static_cast<std::uint16_t>(offset - kStepBytes);
    } while (offset != 0);
    return (sum * kLevelExperienceScale) & kLow24Bits;
}

std::uint16_t levelUpExp(std::uint8_t level) {
    return kLevelUpExp[stepIndex(level)].exp;
}

std::uint8_t levelUpHp(std::uint8_t level) {
    return kLevelUpHp[curveIndex(level)].gain;
}

std::span<const LevelUpStatEntry> levelUpMp(GameVersion version) {
    return language(version) == Language::JP ? std::span<const LevelUpStatEntry>(kLevelUpMpJp)
                                             : std::span<const LevelUpStatEntry>(kLevelUpMpEn);
}

std::uint8_t levelUpMp(GameVersion version, std::uint8_t level) {
    return levelUpMp(version)[curveIndex(level)].gain;
}

std::span<const AbilityLearnLevelEntry> abilityLearnLevels(
    BattleCommandId command) {
    assert((command == BattleCommandId::BUSHIDO ||
            command == BattleCommandId::BLITZ) &&
           "only bushido and blitz have level-gated abilities");
    return command == BattleCommandId::BUSHIDO
               ? std::span<const AbilityLearnLevelEntry>(kBushidoLearnLevels)
               : std::span<const AbilityLearnLevelEntry>(kBlitzLearnLevels);
}

std::int8_t characterLevelModifier(LevelMod mod) {
    const auto i = static_cast<std::size_t>(mod) /
                   static_cast<std::size_t>(LevelMod::HIGH);
    assert(i < kCharacterLevelModifiers.size() && "level modifier out of range");
    return kCharacterLevelModifiers[i].levels;
}

}  // namespace ostinato
