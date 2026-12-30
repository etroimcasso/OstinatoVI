// Where the cartridge's battle program is about to jump through one of its two tables past the table's end, read
// from the machine as the instruction that takes the index finds it: a level-up's esper bonus (DoLevelUp
// battle_main.asm:15775-15786, routines::kLevelUpBonusIndex) and a command run (ExecCmd :3110-3113 and the attack's
// command at :3325-3327, routines::kCommandIndex and kAttacksCommandIndex).
//
//     // In the handler of the escape at routines::kCommandIndex:
//     if (const std::optional<std::uint8_t> index = cartridge::indexPastTheTable(machine, battle::PastATable::Command)) {
//         // the jump at routines::kCommandCall goes past the command bodies with *index
//     }
#pragma once

#include <cstdint>
#include <optional>

#include "battle/past_a_table.h"

#include "cartridge/machine.h"

namespace ostinato::cartridge {

// The index about to be taken at `where`'s table when it lands past the table; none when it lands in it, or names
// no esper or no bonus. A level-up's is the bonus byte of the esper the leveled record holds, the record found
// through the party slot the level-up loop names; a slot no record holds reads the record past the records, across
// into the next bank. A command's is the command, which the battle program doubles in a narrow register.
[[nodiscard]] std::optional<std::uint8_t> indexPastTheTable(Machine& machine, battle::PastATable where);

}  // namespace ostinato::cartridge
