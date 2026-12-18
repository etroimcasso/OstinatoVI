// The party's cells as the cartridge keeps them.

#include "cartridge/lay/party.h"

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "game/character_record.h"
#include "game/configuration.h"
#include "ostinato/character_prop_id.h"

#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/status/effects.h"

namespace ostinato::cartridge {

using namespace cells;

namespace {

// Each bit `bits` holds, laid into bytes a bit per place: bit n is bit n % 8 of byte n / 8.
template <std::size_t N>
void putBits(std::vector<detail::PartyCell>& out, std::uint32_t at, const std::bitset<N>& bits) {
    for (std::size_t byte = 0; byte < (N + 7) / 8; ++byte) {
        std::uint8_t value = 0;
        for (std::size_t bit = 0; bit < 8 && byte * 8 + bit < N; ++bit) {
            value = static_cast<std::uint8_t>(value | (bits.test(byte * 8 + bit) ? 1u << bit : 0u));
        }
        out.push_back({.at = at + static_cast<std::uint32_t>(byte), .value = value});
    }
}
}  // namespace

namespace detail {

std::uint32_t recordAt(std::size_t index) {
    return kCharacterRecords + kRecordSize * static_cast<std::uint32_t>(index);
}

std::uint32_t spellListAt(CharacterPropId actor) {
    return kSpellsKnown + static_cast<std::uint32_t>(game::kLearnableSpells) * static_cast<std::uint8_t>(actor);
}

std::vector<PartyCell> partyImage(const PartyCells& cells) {
    const game::Party& party = cells.party;
    std::vector<PartyCell> out;
    for (std::size_t record = 0; record < game::kCharacterRecords; ++record) {
        const std::array<std::uint8_t, kRecordSize> bytes =
            game::recordBytes(party.characters[record]);
        for (std::size_t i = 0; i < bytes.size(); ++i) {
            out.push_back({.at = recordAt(record) + static_cast<std::uint32_t>(i), .value = bytes[i]});
        }
    }
    for (std::size_t record = 0; record < game::kCharacterRecords; ++record) {
        out.push_back({.at = kRecordPartyBytes + static_cast<std::uint32_t>(record), .value = party.membership[record].byte()});
    }
    for (std::uint32_t i = 0; i < kGilSize; ++i) {
        out.push_back({.at = kGil + i, .value = static_cast<std::uint8_t>(party.gil >> (8 * i) & 0xFF)});
    }
    // The play time at the last save and the steps walked, which a removal through a record index past the
    // party bytes writes (battle/record_index.h).
    out.push_back({.at = kSaveHours, .value = party.playTimeAtLastSave.hours});
    out.push_back({.at = kSaveMinutes, .value = party.playTimeAtLastSave.minutes});
    out.push_back({.at = kSaveSeconds, .value = party.playTimeAtLastSave.seconds});
    for (std::uint32_t i = 0; i < kStepBytes; ++i) {
        out.push_back({.at = kSteps + i, .value = static_cast<std::uint8_t>(party.steps >> (8 * i) & 0xFF)});
    }
    for (std::size_t actor = 0; actor < game::kSpellLearners; ++actor) {
        for (std::size_t spell = 0; spell < game::kLearnableSpells; ++spell) {
            out.push_back({.at = spellListAt(static_cast<CharacterPropId>(actor)) + static_cast<std::uint32_t>(spell),
                           .value = party.spells[actor].progress[spell]});
        }
    }
    out.push_back({.at = kMorphSupply, .value = party.morphSupply});
    out.push_back({.at = kSwdtechsKnown, .value = party.swdtechsKnown.bits});
    out.push_back({.at = kBlitzesKnown, .value = party.blitzesKnown.bits});
    putBits(out, kLoresKnown, party.loresKnown);
    putBits(out, kRagesKnown, party.ragesKnown);
    out.push_back({.at = kDancesKnown, .value = static_cast<std::uint8_t>(party.dancesKnown.to_ulong())});
    for (std::uint32_t i = 0; i < kSwdTechNameBytes; ++i) {
        out.push_back({.at = kSwdTechNames + i, .value = party.swdTechNames[i / game::kNameBytes][i % game::kNameBytes]});
    }
    for (std::uint32_t at = 0; at < kConfigurationSettingsBytes; ++at) {
        out.push_back({.at = kConfiguration + at,
                       .value = game::byteOf(party.config, static_cast<game::ConfigurationByte>(at))});
    }
    for (std::uint32_t i = 0; i < kWindowPaletteBytes; ++i) {
        const CartridgeColor color = party.config.windowPalettes[i / (2 * game::kWindowPaletteColors)]
                                                                [i % (2 * game::kWindowPaletteColors) / 2];
        out.push_back({.at = kWindowPalettes + i,
                       .value = static_cast<std::uint8_t>(i % 2 == 0 ? color.word & 0xFF : color.word >> 8)});
    }
    return out;
}

}  // namespace detail

}  // namespace ostinato::cartridge
