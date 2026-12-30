// The index a battle keeps for each party slot's character record, and the places of the party's memory it
// reaches.
//
// A slot whose character a record holds keeps that record's index. A character a scripted battle seats
// though no record holds them keeps the graphics byte their setup gives instead. Every other slot keeps none:
// a slot nobody fills, and a character no record holds and no setup gives a graphics byte (the colosseum's
// fighter, a setup's character drawn with their own sprite). The battle reaches a slot's record by counting
// records from the first, whatever the index, so what it reaches is whatever lies at that place in the
// party's memory (game/character_record.h lays it out):
//
//   - the equipment refresh reads the record there and writes the two boosts into it
//     (refreshRecordPlace()): a party record for an index under 16, whichever character it holds; the
//     thirty-seven inventory item ids from slot 160 for Kefka's graphics byte and from slot 197 for
//     Gestahl's; and for none, the record below the first (RecordBelowTheFirst, battle/past_the_records.h);
//   - a removal from the party clears the slot's party byte there, and Gau joining writes his
//     (membershipPlace()): a record's party byte for an index under 16; the seconds of the play time at the
//     last save for Kefka's graphics byte; the low byte of the steps walked for Gestahl's; and for none, the
//     item id in inventory slot 230.
//
// The other loads of such a slot (its HP and MP, its commands, its hands, its rewards) go through the record
// past the party's records instead (PastTheRecords::recordForNoRecord).
//
//     const RefreshRecordPlace place = state.at(slot).recordIndex.refreshRecordPlace();
//     if (const auto* items = std::get_if<InventoryItemIdsFrom>(&place)) {
//         // record byte n is the item id in inventory slot items->slot + n
//     }
#pragma once

#include <cstddef>
#include <cstdint>
#include <variant>

#include "game/character_record.h"
#include "ostinato/character_gfx_id.h"

namespace ostinato::battle {

// A party record, by its index among the sixteen.
struct CharacterRecordAt {
    std::size_t record = 0;
    bool operator==(const CharacterRecordAt&) const = default;
};

// Thirty-seven of the inventory's item ids from `slot` on, read and written as a record's bytes: record byte n
// is the item id in slot `slot + n`.
struct InventoryItemIdsFrom {
    std::size_t slot = 0;
    bool operator==(const InventoryItemIdsFrom&) const = default;
};

// The record below the first party record (RecordBelowTheFirst).
struct TheRecordBelowTheFirst {
    bool operator==(const TheRecordBelowTheFirst&) const = default;
};

// Where a slot's equipment refresh reads its record and writes the record's two boosts.
using RefreshRecordPlace = std::variant<CharacterRecordAt, InventoryItemIdsFrom, TheRecordBelowTheFirst>;

// A party record's party byte (game::PartyMembership), by the record's index.
struct MembershipOfRecord {
    std::size_t record = 0;
    bool operator==(const MembershipOfRecord&) const = default;
};

// The seconds of the play time at the last save (game::PlayTime::seconds).
struct SavedPlayTimeSeconds {
    bool operator==(const SavedPlayTimeSeconds&) const = default;
};

// The low byte of the steps walked (game::Party::steps).
struct StepCountLowByte {
    bool operator==(const StepCountLowByte&) const = default;
};

// The item id in one inventory slot.
struct InventoryItemIdAt {
    std::size_t slot = 0;
    bool operator==(const InventoryItemIdAt&) const = default;
};

// Where a removal from the party, or Gau joining it, writes a slot's party byte.
using MembershipPlace = std::variant<MembershipOfRecord, SavedPlayTimeSeconds, StepCountLowByte, InventoryItemIdAt>;

// The record index a battle keeps for a party slot: one byte, compared whole.
class RecordIndex {
public:
    // The index of the party record that holds the slot's character.
    static constexpr RecordIndex ofRecord(std::size_t record) {
        return RecordIndex{static_cast<std::uint8_t>(record)};
    }
    // The graphics byte a scripted setup gives a character no record holds.
    static constexpr RecordIndex ofSetupGraphics(CharacterGfxId graphics) {
        return RecordIndex{static_cast<std::uint8_t>(graphics)};
    }
    // No index: a slot filled with no record and no setup graphics, or a slot nobody fills.
    static constexpr RecordIndex none() { return RecordIndex{kNone}; }
    // The index a byte of the battle's memory holds, for code that reads the battle as the cartridge keeps it.
    static constexpr RecordIndex fromByte(std::uint8_t byte) { return RecordIndex{byte}; }

    constexpr RecordIndex() = default;

    // Where the slot's equipment refresh reads its record and writes the two boosts. Asserts for an index no
    // slot can hold: 16 to 254 but Kefka's and Gestahl's graphics bytes.
    RefreshRecordPlace refreshRecordPlace() const;

    // Where a removal from the party, or Gau joining it, writes the slot's party byte. Asserts for an index no
    // slot can hold, as refreshRecordPlace() does.
    MembershipPlace membershipPlace() const;

    // The index as the battle's memory holds it: the record's index, the setup's graphics byte, or $FF for
    // none.
    constexpr std::uint8_t byte() const { return byte_; }

    bool operator==(const RecordIndex&) const = default;

private:
    static constexpr std::uint8_t kNone = 0xFF;

    explicit constexpr RecordIndex(std::uint8_t byte) : byte_(byte) {}

    std::uint8_t byte_ = kNone;
};

// A removal from the party through `index` (RemoveChar :11879-11885): the byte its membership place holds is
// cleared. A record's party byte becomes a default PartyMembership; past the party bytes, the saved play
// time's seconds, the steps' low byte or an inventory item id becomes 0.
void removeFromTheParty(game::Party& party, RecordIndex index);

// Gau joining the party through `index`, from party slot `slot` (MiscAIEffect_03 :5213-5226): the byte its
// membership place holds keeps its back row and visible bits, is enabled, and takes the party being played
// and the slot.
void joinTheParty(game::Party& party, RecordIndex index, int slot);

}  // namespace ostinato::battle
