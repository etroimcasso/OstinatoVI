#include "battle/record_index.h"

#include <cassert>
#include <cstddef>

#include "game/character_record.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/item_id.h"

namespace ostinato::battle {

namespace {

// The play time's three bytes are its hours, minutes and seconds.
constexpr std::size_t kSecondsInThePlayTime = 2;

// The steps walked are three bytes, the low one first.
constexpr std::uint32_t kLowByte = 0xFF;

// The only indices past the sixteen records a slot holds: the graphics bytes the setups give Kefka and
// Gestahl, whom no record holds when those setups run.
[[maybe_unused]] constexpr bool heldPastTheRecords(std::uint8_t byte) {
    return byte == static_cast<std::uint8_t>(CharacterGfxId::KEFKA) ||
           byte == static_cast<std::uint8_t>(CharacterGfxId::GESTAHL);
}

// The byte a membership place holds, and the byte written there.
std::uint8_t membershipByte(const game::Party& party, const MembershipPlace& place) {
    if (const auto* of = std::get_if<MembershipOfRecord>(&place)) {
        return party.membership[of->record].byte();
    }
    if (std::holds_alternative<SavedPlayTimeSeconds>(place)) {
        return party.playTimeAtLastSave.seconds;
    }
    if (std::holds_alternative<StepCountLowByte>(place)) {
        return static_cast<std::uint8_t>(party.steps & kLowByte);
    }
    return static_cast<std::uint8_t>(party.inventory[std::get<InventoryItemIdAt>(place).slot].item);
}

void setMembershipByte(game::Party& party, const MembershipPlace& place, std::uint8_t byte) {
    if (const auto* of = std::get_if<MembershipOfRecord>(&place)) {
        party.membership[of->record] = game::PartyMembership::fromByte(byte);
    } else if (std::holds_alternative<SavedPlayTimeSeconds>(place)) {
        party.playTimeAtLastSave.seconds = byte;
    } else if (std::holds_alternative<StepCountLowByte>(place)) {
        party.steps = (party.steps & ~kLowByte) | byte;
    } else {
        party.inventory[std::get<InventoryItemIdAt>(place).slot].item = static_cast<ItemId>(byte);
    }
}

}  // namespace

// The refresh counts the index's records from the first (UpdateEquip :2305-2310): index n's record begins
// n × kRecordBytes past the first record's first byte, and none, one past the top of the byte, is the record
// below the first.
RefreshRecordPlace RecordIndex::refreshRecordPlace() const {
    if (byte_ == kNone) {
        return TheRecordBelowTheFirst{};
    }
    if (byte_ < game::kCharacterRecords) {
        return CharacterRecordAt{.record = byte_};
    }
    assert(heldPastTheRecords(byte_) && "no slot holds this record index");
    const std::size_t from = byte_ * game::kRecordBytes;
    assert(from >= game::kInventoryItemIdsPastTheRecords &&
           from + game::kRecordBytes <= game::kInventoryItemIdsPastTheRecords + game::kInventorySlots);
    return InventoryItemIdsFrom{.slot = from - game::kInventoryItemIdsPastTheRecords};
}

// A removal and Gau's join index the party bytes by the record index (RemoveChar :11880-11883,
// MiscAIEffect_03 :5213-5226): index n's party byte is n past the first, so an index past the sixteen reaches
// past the party bytes.
MembershipPlace RecordIndex::membershipPlace() const {
    if (byte_ < game::kCharacterRecords) {
        return MembershipOfRecord{.record = byte_};
    }
    assert((byte_ == kNone || heldPastTheRecords(byte_)) && "no slot holds this record index");
    const std::size_t at = game::kMembershipPastTheRecords + byte_;
    if (at == game::kPlayTimePastTheRecords + kSecondsInThePlayTime) {
        return SavedPlayTimeSeconds{};
    }
    if (at == game::kStepsPastTheRecords) {
        return StepCountLowByte{};
    }
    assert(at >= game::kInventoryItemIdsPastTheRecords &&
           at < game::kInventoryItemIdsPastTheRecords + game::kInventorySlots);
    return InventoryItemIdAt{.slot = at - game::kInventoryItemIdsPastTheRecords};
}

void removeFromTheParty(game::Party& party, RecordIndex index) {
    constexpr std::uint8_t kCleared = 0;
    setMembershipByte(party, index.membershipPlace(), kCleared);
}

void joinTheParty(game::Party& party, RecordIndex index, int slot) {
    using game::PartyMembership;
    constexpr std::uint8_t kKept = PartyMembership::kVisibleBit | PartyMembership::kEnabledBit | PartyMembership::kBackRowBit;
    const MembershipPlace place = index.membershipPlace();
    const std::uint8_t kept = static_cast<std::uint8_t>((membershipByte(party, place) | PartyMembership::kEnabledBit) & kKept);
    setMembershipByte(party, place,
                      static_cast<std::uint8_t>(kept | party.currentParty | slot << PartyMembership::kSlotPlace));
}

}  // namespace ostinato::battle
