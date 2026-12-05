// A character record's esper, as the record keeps it: one byte. A byte under 128 is an esper number, the
// row a battle reads in the esper table — the twenty-seven espers, Ramuh to Phoenix, are 0 to 26, and the
// rows go on to 127 past them. A byte of 128 or more is no esper, and is kept as it is.
//
//     game::CharacterRecord& terra = party.characters[0];
//     terra.esper = EquippedEsper::of(EsperId::SHIVA);
//     terra.esper.number();      // 2
//     terra.esper.summonedAs();  // EsperId::SHIVA: the attack the Summon command makes
//     terra.esper = EquippedEsper::none();
//     terra.esper.isEquipped();  // false
//
// summonedAs() is the esper's attack: the number plus EsperId::RAMUH. For a number past 26 it is a row of the
// attack table past the espers', which no EsperId enumerator names.
#pragma once

#include <cstdint>

#include "ostinato/esper_id.h"

namespace ostinato {

class EquippedEsper {
public:
    // The byte a record holds with no esper equipped.
    static constexpr std::uint8_t kNoneByte = 0xFF;
    // A byte with this bit set names no esper.
    static constexpr std::uint8_t kNoEsperBit = 0x80;

    // No esper: the byte kNoneByte.
    constexpr EquippedEsper() = default;

    static constexpr EquippedEsper of(EsperId esper) {
        return fromByte(static_cast<std::uint8_t>(static_cast<std::uint8_t>(esper) -
                                                  static_cast<std::uint8_t>(EsperId::RAMUH)));
    }
    static constexpr EquippedEsper none() { return EquippedEsper{}; }
    static constexpr EquippedEsper fromByte(std::uint8_t byte) {
        EquippedEsper esper;
        esper.byte_ = byte;
        return esper;
    }

    constexpr std::uint8_t byte() const { return byte_; }
    constexpr bool isEquipped() const { return (byte_ & kNoEsperBit) == 0; }

    // The row the battle reads in the esper table. Only for an equipped esper.
    constexpr std::uint8_t number() const { return byte_; }

    // The attack the esper's summon makes. Only for an equipped esper.
    constexpr EsperId summonedAs() const {
        return static_cast<EsperId>(static_cast<std::uint8_t>(byte_ + static_cast<std::uint8_t>(EsperId::RAMUH)));
    }

    constexpr bool operator==(const EquippedEsper&) const = default;

private:
    std::uint8_t byte_ = kNoneByte;
};

static_assert(sizeof(EquippedEsper) == 1, "EquippedEsper is the record's one esper byte");

}  // namespace ostinato
