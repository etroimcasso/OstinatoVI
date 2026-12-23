// What the game keeps from a battle, read off a machine running the cartridge where its write-back leaves it
// (UpdateSRAM): the party as its cells hold it, the inventory, the battle switches' variables, the Veldt's
// battles, what lies past the party's records, and the field's cells the battle hands back.
//
//     const cartridge::WriteBackResult kept = cartridge::writeBackOn(machine.vm());
//
// The same cells read as the field takes a battle back, as a battle::BattleResult: the cells the battle changes
// are read against the battle's beginning, taken once its start has been laid, and the ending is the one the battle
// program decided, observed where its end check decides it (cartridge/battle_run.h).
//
//     const cartridge::RunBeginning beginning = cartridge::beginningOn(machine.vm());   // the start laid
//     // ... the battle runs to its close ...
//     const battle::BattleResult result = cartridge::resultOn(machine.vm(), beginning, endingObserved);
#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <optional>
#include <string>

#include "retropp/vm.h"

#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/field_battle_flags.h"
#include "battle/field_direct_page.h"
#include "battle/items_obtained.h"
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

// The last three places of the items the party comes away with, as their cells hold them.
[[nodiscard]] battle::ItemsObtainedTail itemsObtainedTailOn(retropp::Vm& vm);

// The cells a battle's result is read against, as they stand once the battle's start has been laid: the Veldt's
// battles, the field's available characters (Shadow's bit among them), the story's flags (Gau recruited among them)
// and the field's direct page as the battle saved it.
struct RunBeginning {
    std::bitset<512> veldtBattles;
    std::uint8_t availableCharacters = 0;
    std::uint8_t storyFlags = 0;
    std::array<std::uint8_t, battle::kFieldDirectPageCells> fieldDirectPage{};
};

[[nodiscard]] RunBeginning beginningOn(retropp::Vm& vm);

// What the game keeps from a battle that has closed, read as the field takes it back. Everything but the outcome is
// read off the cells: the party and the inventory, the switches, what lies past the records, the items obtained's
// last three places and the field's cells as writeBackOn() reads them; the field's direct page as the cells that
// differ from `beginning`'s; the Veldt formation as the one Veldt bit set since `beginning` (a std::logic_error for
// more than one); Shadow and Gau leaving as their bits cleared since `beginning`.
//
// The outcome is `ending`, the ending the battle program decided. A battle that closed with none decided — one
// that reached the close without passing the end check's decisions — is read from the switches as the field reads
// them: the party defeated a loss with no message, ran out of time, the timer run out and Zone Eater each their
// ending, and none of them a win.
[[nodiscard]] battle::BattleResult resultOn(retropp::Vm& vm, const RunBeginning& beginning,
                                            std::optional<battle::BattleOutcome> ending);

// Where two results of one battle differ, a line per difference naming the field and each side ("port", "run"):
// the outcome, the party (records, party bytes, the party played, gil, steps, the play time at the last save, the
// spells and abilities known, the Morph supply, the techniques' names, the configuration and the inventory), the
// switches, the Veldt formation, Shadow and Gau leaving, the items obtained's last three places, what lies past the
// records, the byte after the background, the field's flags and the bytes after them, the field's equipment effects,
// and the field's direct page as the field holds it — `pageBefore` with each side's writes laid over. Empty when they
// agree.
[[nodiscard]] std::string resultDifferences(const battle::BattleResult& port, const battle::BattleResult& run,
                                            const std::array<std::uint8_t, battle::kFieldDirectPageCells>& pageBefore);

}  // namespace ostinato::cartridge
