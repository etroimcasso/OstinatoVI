// Where a win's spell learning lands in the party.
//
// The game keeps the twelve learners' spell progress as one run of bytes, fifty-four per learner, and goes
// on with the party's other saved bytes after them: the Morph supply, the SwdTechs known and their names,
// the Blitzes, lores, rages and dances known, then the player's configuration and window palettes. A win
// raises a spell's progress at byte 54 × learner + spell of that run, whatever the spell byte is, so an
// esper whose spell byte is 54 or more raises a byte of another learner's progress or of what follows the
// twelve tables. A SpellProgressPlace names that byte as a place in game::Party; readProgressByte() and
// writeProgressByte() read and write it through the field that holds it.
//
//     const game::SpellProgressPlace place = game::spellProgressPlace(2, 37);  // Cyan's progress, spell 37
//     std::uint8_t learned = game::readProgressByte(party, place);
//     game::writeProgressByte(party, game::spellProgressPlace(11, 254), 0x80);  // the configuration's run
//
// The spell byte 255 is no spell, so the last byte a learning reaches is 54 × 11 + 254: the place of a
// byte past it is no place.
#pragma once

#include <cstddef>
#include <cstdint>
#include <variant>

#include "game/character_record.h"
#include "game/configuration.h"

namespace ostinato::game {

// Spell `spell` of learner `learner`'s progress (Party::spells).
struct LearnerProgress {
    std::size_t learner = 0;
    std::size_t spell = 0;
    bool operator==(const LearnerProgress&) const = default;
};

struct MorphSupply {
    bool operator==(const MorphSupply&) const = default;
};

struct SwdtechsKnown {
    bool operator==(const SwdtechsKnown&) const = default;
};

// Byte `byte` of SwdTech `name`'s name (Party::swdTechNames).
struct SwdTechNameByte {
    std::size_t name = 0;
    std::size_t byte = 0;
    bool operator==(const SwdTechNameByte&) const = default;
};

struct BlitzesKnown {
    bool operator==(const BlitzesKnown&) const = default;
};

// The byte holding lores 8 × `byte` to 8 × `byte` + 7, the first in bit 0 (Party::loresKnown).
struct LoresKnownByte {
    std::size_t byte = 0;
    bool operator==(const LoresKnownByte&) const = default;
};

// The byte holding the rages of monsters 8 × `byte` to 8 × `byte` + 7, the first in bit 0 (Party::ragesKnown).
struct RagesKnownByte {
    std::size_t byte = 0;
    bool operator==(const RagesKnownByte&) const = default;
};

struct DancesKnown {
    bool operator==(const DancesKnown&) const = default;
};

// One of the configuration's ten settings bytes (Party::config, byteOf()).
struct ConfigurationByteAt {
    ConfigurationByte which = ConfigurationByte::BattleAndMessage;
    bool operator==(const ConfigurationByteAt&) const = default;
};

// The low or high byte of color `color` of window palette `palette` (Party::config's windowPalettes).
struct WindowPaletteByte {
    std::size_t palette = 0;
    std::size_t color = 0;
    bool highByte = false;
    bool operator==(const WindowPaletteByte&) const = default;
};

using SpellProgressPlace = std::variant<LearnerProgress, MorphSupply, SwdtechsKnown, SwdTechNameByte, BlitzesKnown,
                                        LoresKnownByte, RagesKnownByte, DancesKnown, ConfigurationByteAt,
                                        WindowPaletteByte>;

// How far past the first learner's first progress byte each run begins, in the order the game keeps them.
inline constexpr std::size_t kSpellProgressBytes = kSpellLearners * kLearnableSpells;
inline constexpr std::size_t kMorphSupplyProgressByte = kSpellProgressBytes;
inline constexpr std::size_t kSwdtechsKnownProgressByte = kMorphSupplyProgressByte + 1;
inline constexpr std::size_t kSwdTechNamesProgressBytes = kSwdtechsKnownProgressByte + 1;
inline constexpr std::size_t kBlitzesKnownProgressByte = kSwdTechNamesProgressBytes + kSwdTechCount * kNameBytes;
inline constexpr std::size_t kLoresKnownProgressBytes = kBlitzesKnownProgressByte + 1;
inline constexpr std::size_t kLoreBytes = 3;
inline constexpr std::size_t kRagesKnownProgressBytes = kLoresKnownProgressBytes + kLoreBytes;
inline constexpr std::size_t kRageBytes = 32;
inline constexpr std::size_t kDancesKnownProgressByte = kRagesKnownProgressBytes + kRageBytes;
inline constexpr std::size_t kConfigurationProgressBytes = kDancesKnownProgressByte + 1;
inline constexpr std::size_t kWindowPalettesProgressBytes = kConfigurationProgressBytes + kConfigurationBytes;
inline constexpr std::size_t kWindowPaletteBytes = kWindowPaletteColors * 2;

// The highest spell byte a learning runs on: 255 is no spell.
inline constexpr std::size_t kHighestSpellByte = 254;
// The bytes a learning can reach: every learner's progress and the run after it, up to the last learner's
// spell byte 254, which lands inside the eighth window palette.
inline constexpr std::size_t kProgressBytesALearningReaches = (kSpellLearners - 1) * kLearnableSpells + kHighestSpellByte + 1;
static_assert(kProgressBytesALearningReaches <= kWindowPalettesProgressBytes + kWallpaperCount * kWindowPaletteBytes);

// The place of byte `offset` of the run, which is under kProgressBytesALearningReaches.
SpellProgressPlace progressPlaceAt(std::size_t offset);

// The place a learning lands on for learner `learner` (0-11) and spell byte `spellByte` (0-254): byte
// 54 × learner + spellByte of the run.
SpellProgressPlace spellProgressPlace(std::size_t learner, std::uint8_t spellByte);

// The byte at `place`, as the game keeps it.
std::uint8_t readProgressByte(const Party& party, const SpellProgressPlace& place);

// The byte at `place` set to `byte`, through the field that holds it: any byte reads back unchanged.
void writeProgressByte(Party& party, const SpellProgressPlace& place, std::uint8_t byte);

}  // namespace ostinato::game
