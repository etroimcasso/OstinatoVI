// What the game keeps from a battle, read off a machine running the cartridge where its write-back leaves it
// (UpdateSRAM): the party as its cells hold it, the inventory, the battle switches' variables, the Veldt's
// battles, what lies past the party's records, and the field's cells the battle hands back.
//
//     const cartridge::WriteBackResult kept = cartridge::writeBackOn(machine.vm());
#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <optional>

#include "retropp/vm.h"

#include "battle/field_battle_flags.h"
#include "battle/field_direct_page.h"
#include "battle/past_the_records.h"
#include "game/battle_switches.h"
#include "game/character_record.h"

#include "cartridge/lay/laid.h"

namespace ostinato::cartridge {

// What the game keeps from a battle, as the cartridge writes it to the party's cells: the party
// (each record's statuses, HP and MP, and who is in the party), the inventory, the battle switches,
// and the battles Gau can find on the Veldt (a bit per battle below 512).
struct WriteBackResult {
    PartyCells cells;
    // What lies past the party's records: the record a member no record holds is written back to, and the
    // record below the first's maxima high bytes a refresh writes.
    battle::PastTheRecords pastTheRecords;
    std::array<game::InventorySlot, game::kInventorySlots> inventory{};
    game::BattleSwitches switches;
    std::bitset<512> veldtBattles;
    // The byte after the background, the field's battle flags and the seven bytes after them, which a spell order
    // of 6 or 7 writes over; and the field's direct page as the battle hands it back, when the side knows it: the
    // cartridge's as its cells hold it, the port's as the battle's start held it with the battle's writes laid
    // over (a whole battle's check).
    std::uint8_t byteAfterTheBackground = 0;
    battle::FieldBattleFlags fieldFlags;
    std::array<std::uint8_t, battle::kBytesAfterTheFieldFlags> bytesAfterTheFieldFlags{};
    std::optional<std::array<std::uint8_t, battle::kFieldDirectPageCells>> fieldDirectPage;
    // The field's equipment effects as the battle leaves them, every refresh's OR in them.
    std::uint8_t fieldEquipmentEffects = 0;
};

// The party as its cells hold it: every record, who is in the party, the gil, the play time at the last save, the
// steps, the spells known, the Morph supply, the techniques, blitzes, lores, rages and dances known, the
// techniques' names, the configuration and the window palettes.
[[nodiscard]] PartyCells partyOn(retropp::Vm& vm);

// What the game keeps, read as the write-back leaves it.
[[nodiscard]] WriteBackResult writeBackOn(retropp::Vm& vm);

}  // namespace ostinato::cartridge
