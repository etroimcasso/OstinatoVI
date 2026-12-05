#include "game/spell_progress_place.h"

#include <bitset>
#include <cassert>
#include <type_traits>

namespace ostinato::game {

namespace {

constexpr int kBitsPerByte = 8;
constexpr std::size_t kColorBytes = 2;
constexpr int kHighBytePlace = 8;
constexpr std::uint16_t kLowByte = 0x00FF;
constexpr std::uint16_t kHighByte = 0xFF00;

// Byte `byte` of a bitset whose bit n is bit n % 8 of byte n ÷ 8.
template <std::size_t N>
std::uint8_t byteOfBits(const std::bitset<N>& bits, std::size_t byte) {
    std::uint8_t value = 0;
    for (std::size_t bit = 0; bit < kBitsPerByte; ++bit) {
        const std::size_t n = byte * kBitsPerByte + bit;
        if (n < N && bits.test(n)) {
            value = static_cast<std::uint8_t>(value | 1u << bit);
        }
    }
    return value;
}

template <std::size_t N>
void setByteOfBits(std::bitset<N>& bits, std::size_t byte, std::uint8_t value) {
    for (std::size_t bit = 0; bit < kBitsPerByte; ++bit) {
        const std::size_t n = byte * kBitsPerByte + bit;
        if (n < N) {
            bits.set(n, (value >> bit & 1u) != 0);
        }
    }
}

CartridgeColor& colorAt(Party& party, const WindowPaletteByte& place) {
    return party.config.windowPalettes[place.palette][place.color];
}

}  // namespace

SpellProgressPlace progressPlaceAt(std::size_t offset) {
    assert(offset < kProgressBytesALearningReaches && "a learning reaches no byte this far");
    if (offset < kSpellProgressBytes) {
        return LearnerProgress{.learner = offset / kLearnableSpells, .spell = offset % kLearnableSpells};
    }
    if (offset == kMorphSupplyProgressByte) {
        return MorphSupply{};
    }
    if (offset == kSwdtechsKnownProgressByte) {
        return SwdtechsKnown{};
    }
    if (offset < kBlitzesKnownProgressByte) {
        const std::size_t at = offset - kSwdTechNamesProgressBytes;
        return SwdTechNameByte{.name = at / kNameBytes, .byte = at % kNameBytes};
    }
    if (offset == kBlitzesKnownProgressByte) {
        return BlitzesKnown{};
    }
    if (offset < kRagesKnownProgressBytes) {
        return LoresKnownByte{.byte = offset - kLoresKnownProgressBytes};
    }
    if (offset < kDancesKnownProgressByte) {
        return RagesKnownByte{.byte = offset - kRagesKnownProgressBytes};
    }
    if (offset == kDancesKnownProgressByte) {
        return DancesKnown{};
    }
    if (offset < kWindowPalettesProgressBytes) {
        return ConfigurationByteAt{.which = static_cast<ConfigurationByte>(offset - kConfigurationProgressBytes)};
    }
    const std::size_t at = offset - kWindowPalettesProgressBytes;
    return WindowPaletteByte{.palette = at / kWindowPaletteBytes,
                             .color = at % kWindowPaletteBytes / kColorBytes,
                             .highByte = at % kColorBytes != 0};
}

SpellProgressPlace spellProgressPlace(std::size_t learner, std::uint8_t spellByte) {
    assert(learner < kSpellLearners && "only the first twelve characters learn spells");
    assert(spellByte <= kHighestSpellByte && "the spell byte 255 is no spell");
    return progressPlaceAt(learner * kLearnableSpells + spellByte);
}

std::uint8_t readProgressByte(const Party& party, const SpellProgressPlace& place) {
    return std::visit(
        [&](const auto& at) -> std::uint8_t {
            using Place = std::decay_t<decltype(at)>;
            if constexpr (std::is_same_v<Place, LearnerProgress>) {
                return party.spells[at.learner].progress[at.spell];
            } else if constexpr (std::is_same_v<Place, MorphSupply>) {
                return party.morphSupply;
            } else if constexpr (std::is_same_v<Place, SwdtechsKnown>) {
                return party.swdtechsKnown.bits;
            } else if constexpr (std::is_same_v<Place, SwdTechNameByte>) {
                return party.swdTechNames[at.name][at.byte];
            } else if constexpr (std::is_same_v<Place, BlitzesKnown>) {
                return party.blitzesKnown.bits;
            } else if constexpr (std::is_same_v<Place, LoresKnownByte>) {
                return byteOfBits(party.loresKnown, at.byte);
            } else if constexpr (std::is_same_v<Place, RagesKnownByte>) {
                return byteOfBits(party.ragesKnown, at.byte);
            } else if constexpr (std::is_same_v<Place, DancesKnown>) {
                return byteOfBits(party.dancesKnown, 0);
            } else if constexpr (std::is_same_v<Place, ConfigurationByteAt>) {
                return byteOf(party.config, at.which);
            } else {
                const std::uint16_t word = party.config.windowPalettes[at.palette][at.color].word;
                return static_cast<std::uint8_t>(at.highByte ? word >> kHighBytePlace : word & kLowByte);
            }
        },
        place);
}

void writeProgressByte(Party& party, const SpellProgressPlace& place, std::uint8_t byte) {
    std::visit(
        [&](const auto& at) {
            using Place = std::decay_t<decltype(at)>;
            if constexpr (std::is_same_v<Place, LearnerProgress>) {
                party.spells[at.learner].progress[at.spell] = byte;
            } else if constexpr (std::is_same_v<Place, MorphSupply>) {
                party.morphSupply = byte;
            } else if constexpr (std::is_same_v<Place, SwdtechsKnown>) {
                party.swdtechsKnown.bits = byte;
            } else if constexpr (std::is_same_v<Place, SwdTechNameByte>) {
                party.swdTechNames[at.name][at.byte] = byte;
            } else if constexpr (std::is_same_v<Place, BlitzesKnown>) {
                party.blitzesKnown.bits = byte;
            } else if constexpr (std::is_same_v<Place, LoresKnownByte>) {
                setByteOfBits(party.loresKnown, at.byte, byte);
            } else if constexpr (std::is_same_v<Place, RagesKnownByte>) {
                setByteOfBits(party.ragesKnown, at.byte, byte);
            } else if constexpr (std::is_same_v<Place, DancesKnown>) {
                setByteOfBits(party.dancesKnown, 0, byte);
            } else if constexpr (std::is_same_v<Place, ConfigurationByteAt>) {
                setByte(party.config, at.which, byte);
            } else {
                CartridgeColor& color = colorAt(party, at);
                color.word = at.highByte ? static_cast<std::uint16_t>((color.word & kLowByte) | byte << kHighBytePlace)
                                         : static_cast<std::uint16_t>((color.word & kHighByte) | byte);
            }
        },
        place);
}

}  // namespace ostinato::game
