// Monster steal/drop items: the 384-record MonsterItems table. The row data
// is generated (src/data/generated/monster_items_data.inc); this header owns
// the record type, the entry type, the accessors, and the run the win's drop
// reads.
//
// The table lives at ROM CF/3000 (one monster_steal + monster_drop macro
// pair per monster, monster_items.asm; the MonsterItems label sits at the
// include site, battle_main.asm:16468-16469). The monster loader copies the
// steal pair to the per-monster steal cells (battle_main.asm:7317); the
// victory sequence reads a fallen slot's drop through the slot's index word
// (battle_main.asm:15487-15494), four times it in sixteen bits, so a slot
// holding no monster reads two bytes 64 KB past the table (droppedItem()).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"

namespace ostinato {

// One 4-byte monster-items record: the steal pair then the drop pair, each
// rare-before-common (the monster_steal macro body's byte order,
// monster_items.asm:8-12). ItemId::EMPTY ($FF) marks an empty slot.
struct MonsterItems {
    ItemId rareSteal;
    ItemId commonSteal;
    ItemId rareDrop;
    ItemId commonDrop;
};

static_assert(sizeof(MonsterItems) == 4,
              "MonsterItems must be byte-identical to a 4-byte ROM record");
static_assert(offsetof(MonsterItems, rareSteal) == 0);
static_assert(offsetof(MonsterItems, commonSteal) == 1);
static_assert(offsetof(MonsterItems, rareDrop) == 2);
static_assert(offsetof(MonsterItems, commonDrop) == 3);

// One table entry: the record's identity as a typed field (the MonsterId
// enumerator — identity is a field, never a comment) alongside the packed
// record, which stays sizeof-locked to the ROM bytes. Every generated row
// reads { .id = MonsterId::NAME, .record = { ... } }; a compile-time assert
// verifies id == array position for every entry.
struct MonsterItemsEntry {
    MonsterId id;
    MonsterItems record;
};

// The steal/drop record for a monster. The table is version-invariant (a
// single un-suffixed rip artifact backs all supported ROMs).
const MonsterItems& getMonsterItems(MonsterId id);

// The full 384-entry table (MONSTER index order), for iteration and
// full-corpus tests.
std::span<const MonsterItemsEntry> monsterItems();

// --- the run the win's drop reads --------------------------------------------

// The item table as the win's drop reads it: 65,536 bytes from the table's
// start, every byte a sixteen-bit offset from there reaches. The first 1,536
// are the 384 records in order; the rest are what follows the table on the
// cartridge.
inline constexpr std::size_t kMonsterItemsRunBytes = 65536;
using MonsterItemsRun = std::span<const std::uint8_t, kMonsterItemsRunBytes>;

// The run with no cartridge to read: the 384 records, then ItemId::EMPTY to
// the end — the byte the drop takes as nothing, so a read past the table drops
// nothing. A battle started from the cartridge reads the cartridge's own run
// (assets::IngestedContent::monsterItemsRun).
MonsterItemsRun compiledMonsterItemsRun();

// The item a fallen monster slot drops, read from the run as the win reads it.
// `monsterIndex` is the slot's index word: its monster's number, or $FFFF for
// a slot holding no monster (battle::monsterIndexWord()). The byte read is two
// on from four times the index kept to sixteen bits, plus one for the second
// byte of the pair: for an index under $8000 that is a common drop, so a
// monster's own record gives its rareDrop or commonDrop; for an index of $8000
// or more the index's top bit and the drop's pick meet in one bit, and the
// second byte is read for a rare drop instead. An index of $FFFF reads the
// run's last two bytes, the second for a rare drop — over the FF3 1.1 (U)
// cartridge a Thunderblade for a common drop and a Jewel Ring for a rare one,
// over the compiled run nothing. An index of $4000 reads record 0's pair.
// ItemId::EMPTY is no item.
ItemId droppedItem(MonsterItemsRun run, std::uint16_t monsterIndex, bool rare);

}  // namespace ostinato
