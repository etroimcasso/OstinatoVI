// The two places where the battle jumps through a table of routines by an index the battle's state holds, and an
// index past the table's end lands in the middle of other code.
//
//   - A level-up's esper bonus: the leveled record's esper names a row of the esper properties, and the row's bonus
//     byte picks one of the seventeen bonuses (EsperBonus). A byte from 17 to 127 picks past them
//     (jumpsPastTheBonusTable() in battle/leveling.h); a byte of 128 or more is no bonus.
//   - A command run: the command picks one of the battle's fifty-two command bodies. A command from 52 to 127 picks
//     past them (jumpsPastTheCommandTable()). A party member's random pick can queue one.
//
// Where the battle's state reaches one of them, the battle records the jump (BattleState::handedToTheCartridge) and
// does nothing more of that step: from there the cartridge's own battle program runs the battle (battle/battle_sim.h).
//
//     if (battle::jumpsPastTheCommandTable(command.command)) {
//         state.handedToTheCartridge = battle::JumpPastATable{.where = battle::PastATable::Command,
//                                                             .index = static_cast<std::uint8_t>(command.command)};
//     }
#pragma once

#include <cstdint>

#include "ostinato/battle_command_id.h"
#include "ostinato/esper_bonus.h"

namespace ostinato::battle {

struct BattleState;

// Which table the battle jumps past.
enum class PastATable : std::uint8_t { LevelUpBonus, Command };

// A jump past a table: where, and the index taken.
struct JumpPastATable {
    PastATable where = PastATable::Command;
    std::uint8_t index = 0;

    friend bool operator==(const JumpPastATable&, const JumpPastATable&) = default;
};

// The esper bonuses a level-up picks from, HP_10 to MAGPWR_2 (GenjuBonusTbl, battle_main.asm:15842-15859).
inline constexpr std::uint8_t kLevelUpBonuses = static_cast<std::uint8_t>(EsperBonus::MAGPWR_2) + 1;
// The command bodies a command run picks from, $00 to $33 (CmdTbl, battle_main.asm:4157-4209).
inline constexpr std::uint8_t kCommandTableRows = 52;
// A byte with this bit is no bonus and no command: the battle skips it before it reads the table.
inline constexpr std::uint8_t kPastATableNoneBit = 0x80;

// Whether running this command jumps past the command bodies: a command from 52 to 127.
[[nodiscard]] constexpr bool jumpsPastTheCommandTable(BattleCommandId command) {
    const auto byte = static_cast<std::uint8_t>(command);
    return (byte & kPastATableNoneBit) == 0 && byte >= kCommandTableRows;
}

// Whether a battle as it starts can reach a jump past a table: a party slot seats a character no record holds,
// whose loads, levels and commands go through the bytes past the party's records; or one of the party's records
// has an esper byte past the espers (27 to 127), whose bonus is read past the esper properties, or a command row
// past the command bodies. No other battle reaches one.
//
//     const battle::BattleState state = battle::startBattle(start, party, switches, text, sprites, executor);
//     if (battle::jumpsArePossible(state)) { /* the cartridge's battle program is kept running beside it */ }
[[nodiscard]] bool jumpsArePossible(const BattleState& state);

}  // namespace ostinato::battle
