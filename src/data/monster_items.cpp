#include "data/monster_items.h"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>

namespace ostinato {

namespace {

// The 384-entry table. The generated rows carry the ROM record data;
// designated initializers at every row keep each field self-labeling, and
// each entry carries its identity as the MonsterId enumerator.
constexpr std::array<MonsterItemsEntry, 384> kMonsterItems = {{
#include "data/generated/monster_items_data.inc"
}};

// Self-consistency of the emitted rows: every entry's id field must equal its
// array position, checked at compile time.
static_assert([] {
    for (std::size_t i = 0; i < kMonsterItems.size(); ++i) {
        if (static_cast<std::size_t>(kMonsterItems[i].id) != i) {
            return false;
        }
    }
    return true;
}(), "kMonsterItems entry id fields must match array positions");

// A record's four bytes, and the drop pair's place in it.
constexpr std::size_t kRecordBytes = sizeof(MonsterItems);
constexpr std::size_t kDropPairOffset = offsetof(MonsterItems, rareDrop);

// The index word's top bit, the one the drop's pick shares.
constexpr std::uint16_t kIndexTopBit = 0x8000;

}  // namespace

const MonsterItems& getMonsterItems(MonsterId id) {
    const auto raw = static_cast<std::size_t>(id);
    assert(raw < kMonsterItems.size() && "monster id out of range");
    return kMonsterItems[raw].record;
}

std::span<const MonsterItemsEntry> monsterItems() {
    return kMonsterItems;
}

MonsterItemsRun compiledMonsterItemsRun() {
    static const std::array<std::uint8_t, kMonsterItemsRunBytes> run = [] {
        std::array<std::uint8_t, kMonsterItemsRunBytes> bytes{};
        bytes.fill(static_cast<std::uint8_t>(ItemId::EMPTY));
        std::size_t at = 0;
        for (const MonsterItemsEntry& entry : kMonsterItems) {
            bytes[at++] = static_cast<std::uint8_t>(entry.record.rareSteal);
            bytes[at++] = static_cast<std::uint8_t>(entry.record.commonSteal);
            bytes[at++] = static_cast<std::uint8_t>(entry.record.rareDrop);
            bytes[at++] = static_cast<std::uint8_t>(entry.record.commonDrop);
        }
        return bytes;
    }();
    return run;
}

ItemId droppedItem(MonsterItemsRun run, std::uint16_t monsterIndex, bool rare) {
    // The record's place is four times the index, kept to sixteen bits; its low
    // two bits are clear, so setting the low bit picks the pair's second byte.
    // The win sets it for a common drop when the index's top bit is clear and
    // for a rare drop when it is set. The offset is at most $FFFF.
    const auto record = static_cast<std::uint16_t>(monsterIndex * kRecordBytes);
    const bool indexTopBitSet = (monsterIndex & kIndexTopBit) != 0;
    const std::uint16_t secondOfThePair = rare == indexTopBitSet ? 1 : 0;
    return static_cast<ItemId>(run[kDropPairOffset + (record | secondOfThePair)]);
}

}  // namespace ostinato
