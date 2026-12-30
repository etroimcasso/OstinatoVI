// Where the cartridge's battle program is about to jump past one of its two tables (cartridge/past_a_table.h).

#include "cartridge/past_a_table.h"

#include <cstdint>
#include <optional>

#include "retropp/memory_region.h"

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;

namespace {

// The level-up loop names the party slot being leveled in the message's second variable before it checks the
// slot's record (`tya; lsr; sta $2f38`, battle/battle_main.asm:15426-15428).
constexpr std::uint32_t kSlotBeingLeveled = kMessageAmount;

std::uint8_t byteAt(Machine& machine, std::uint32_t at) {
    return machine.vm().read(retropp::MemoryRegion{.at = at, .size = 1})[0];
}

}  // namespace

std::optional<std::uint8_t> indexPastTheTable(Machine& machine, battle::PastATable where) {
    switch (where) {
        case battle::PastATable::LevelUpBonus: {
            // The leveled record's esper (`lda $161e,x` with the record's place in X, :15775), and its bonus byte
            // in the esper table (:15780-15782). A record a slot holds through no record is the one past the
            // records, its place $FFFF: the read crosses into bank $7F. A byte with bit 7 is skipped before the
            // table is read (:15776, :15783).
            const std::uint8_t slot = byteAt(machine, kSlotBeingLeveled);
            const auto place = static_cast<std::uint16_t>(byteAt(machine, kRecordOffset + 2u * slot) |
                                                          byteAt(machine, kRecordOffset + 2u * slot + 1) << 8);
            const std::uint8_t esper = byteAt(machine, static_cast<std::uint32_t>(kCharacterRecords + place + kRecordEsper));
            if ((esper & battle::kPastATableNoneBit) != 0) {
                return std::nullopt;
            }
            const std::uint8_t bonus = byteAt(machine, kEsperTable + esper * kEsperRowBytes + kEsperBonusByte);
            if ((bonus & battle::kPastATableNoneBit) == 0 && bonus >= battle::kLevelUpBonuses) {
                return bonus;
            }
            return std::nullopt;
        }
        case battle::PastATable::Command: {
            // The command doubled in the narrow index register (:3110-3112, :3325-3327).
            const std::uint8_t command = byteAt(machine, kCommand);
            if (static_cast<std::uint8_t>(command << 1) >= 2 * battle::kCommandTableRows) {
                return command;
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

}  // namespace ostinato::cartridge
