// Shared helpers for the party-setup tests: character records with a character's starting stats,
// and a battle whose party is a given line-up.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>

#include "battle/battle_state.h"
#include "data/battle_tables.h"
#include "game/character_record.h"

namespace ostinato::test {

// The spell-order run as the cartridge holds it (Cartridge.TheSpellOrderRunIsTheThreeTablesAndTheAddressAfterThem):
// the three tables (battle_main.asm:14342-14349), then AddToSpellListTbl's first address, @5716 (:14289,
// :14353-14354), which a setting of 6 or 7 reads for white magic.
inline constexpr std::array<std::uint8_t, kMagicOrderRunBytes> kCartridgesMagicOrderRun = {
    0x09, 0x1E, 0x00, 0x00, 0x1E, 0x15, 0x09, 0xF1, 0x00, 0x09,
    0xE8, 0xE8, 0xD3, 0xD3, 0x00, 0xEB, 0xE8, 0x00, 0x16, 0x57};

// The random pick's run as the cartridge holds it (Cartridge.TheRandomPickRunIsTheTwoTablesAndTheBytesAfterThem):
// ConfusedCmdTbl, BerserkCmdTbl, RandCmdIDTbl's ten bytes and RandCmdTbl's first address, RandMagic's place
// (battle_main.asm:754-768, @051a).
inline constexpr std::array<std::uint8_t, kRandomPickRunBytes> kCartridgesRandomPickRun = {
    0xED, 0x3E, 0xDD, 0x2D, 0x41, 0x00, 0x41, 0x20, 0x02, 0x17,
    0x07, 0x0A, 0x10, 0x13, 0x0C, 0x03, 0x1D, 0x09, 0x1A, 0x05};

// A level-1 record for `actor` with its starting HP, MP, commands, stats and equipment.
inline game::CharacterRecord startingRecord(CharacterPropId actor) {
    return game::startingRecord(actor);
}

// A record with nothing equipped.
inline game::CharacterRecord unequippedRecord(CharacterPropId actor) {
    game::CharacterRecord record = startingRecord(actor);
    record.weapon = record.shield = record.helmet = record.armor = record.relic1 = record.relic2 = ItemId::EMPTY;
    return record;
}

// A battle whose current party (party 1) is `actors`, record n standing in slot n.
inline battle::BattleState battleWithParty(std::initializer_list<CharacterPropId> actors) {
    battle::BattleState state;
    std::size_t record = 0;
    for (CharacterPropId actor : actors) {
        state.party.characters[record] = startingRecord(actor);
        state.party.membership[record] = {.party = 1, .slot = static_cast<std::uint8_t>(record)};
        ++record;
    }
    state.party.currentParty = 1;
    return state;
}

}  // namespace ostinato::test
