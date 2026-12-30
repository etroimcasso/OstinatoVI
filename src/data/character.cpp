#include "data/character.h"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace ostinato {

namespace {

// The 64-entry table. The generated rows carry the ROM record data; designated
// initializers at every row keep each field self-labeling, and each entry
// carries its identity as the CharacterPropId enumerator. Empty records are
// the ROM's zero-filled padding slots (all-zero, distinct from the 0xFF
// EMPTY/NONE sentinels).
constexpr std::array<CharacterBaseStatsEntry, 64> kCharacterBaseStats = {{
#include "data/generated/char_prop_data.inc"
}};

// Self-consistency of the emitted rows: every entry's id field must equal its
// array position, checked at compile time.
static_assert([] {
    for (std::size_t i = 0; i < kCharacterBaseStats.size(); ++i) {
        if (static_cast<std::size_t>(kCharacterBaseStats[i].id) != i) {
            return false;
        }
    }
    return true;
}(), "kCharacterBaseStats entry id fields must match array positions");

}  // namespace

const CharacterBaseStats& getCharacterBaseStats(CharacterPropId id) {
    const auto index = static_cast<std::size_t>(id);
    assert(index < kCharacterBaseStats.size() &&
           "CharacterPropId out of range (0..63)");
    return kCharacterBaseStats[index].record;
}

std::span<const CharacterBaseStatsEntry> characterBaseStats() {
    return kCharacterBaseStats;
}

std::span<const CharacterBaseStats, kActorBytes> compiledCharacterProperties() {
    static const CharacterPropertiesByActor properties = [] {
        CharacterPropertiesByActor all{};
        for (const CharacterBaseStatsEntry& entry : kCharacterBaseStats) {
            all[static_cast<std::size_t>(entry.id)] = entry.record;
        }
        return all;
    }();
    return properties;
}

CharacterPropertiesByActor characterPropertiesFrom(std::span<const std::uint8_t> fromTheTable) {
    static_assert(std::is_trivially_copyable_v<CharacterBaseStats>);
    if (fromTheTable.size() < kActorBytes * sizeof(CharacterBaseStats)) {
        throw std::invalid_argument("the character properties of every actor byte need 256 records' bytes");
    }
    CharacterPropertiesByActor all{};
    for (std::size_t actor = 0; actor < kActorBytes; ++actor) {
        std::memcpy(&all[actor], fromTheTable.data() + actor * sizeof(CharacterBaseStats), sizeof(CharacterBaseStats));
    }
    return all;
}

}  // namespace ostinato
