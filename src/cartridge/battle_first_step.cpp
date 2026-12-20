// A scenario's statuses, HP, morph under way and gauge laid into the cells as the battle's first loop step is
// reached.

#include "cartridge/battle.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "battle/battler_set.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;

void Battle::layTheFirstStep(const FirstStepLaid& laid) {
    for (int index = 0; index < battle::kBattlerSlots; ++index) {
        const std::uint32_t at = detail::slotIndex(battle::BattlerSlot::fromIndex(index));
        const StatusSet& added = laid.statusesAdded[static_cast<std::size_t>(index)];
        const std::array<std::uint32_t, 4> statusCells{kStatus12 + at, kStatus12 + at + 1, kStatus34 + at,
                                                       kStatus34 + at + 1};
        for (std::size_t byte = 0; byte < statusCells.size(); ++byte) {
            if (added.bytes[byte] != 0) {
                writeByte(statusCells[byte], static_cast<std::uint8_t>(readByte(statusCells[byte]) | added.bytes[byte]));
            }
        }
        // Muddled with what its set handler leaves (SetStatus_0d :11366-11383).
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
        if (added.has(StatusId::CONFUSE)) {
            const std::uint16_t mask = detail::maskOf(battle::BattlerSet::of(slot));
            writeWord(kFlippedSet, static_cast<std::uint16_t>(readWord(kFlippedSet) | mask));
            if (slot.isCharacter()) {
                writeWord(kStatusChangedSet, static_cast<std::uint16_t>(readWord(kStatusChangedSet) | mask));
            }
        }
        if (const std::optional<std::uint16_t> hp = laid.hp[static_cast<std::size_t>(index)]) {
            writeWord(kHp + at, *hp);
        }
    }
    // A morph under way, as UpdateMorph leaves a member it has just morphed (:1679-1756): the status, Morph traded
    // for Revert in the member's commands, the member, the meter and its speed; told to the presentation, the
    // member's two status words copied for the graphics program as UpdateCharGfxBuf copies them (:15269-15272).
    if (laid.morph) {
        const std::uint32_t at = detail::slotIndex(laid.morph->member);
        const StatusSet morph = StatusSet::of(StatusId::MORPH);
        writeByte(kStatus34 + at, static_cast<std::uint8_t>(readByte(kStatus34 + at) | morph.bytes[2]));
        writeByte(kStatus34 + at + 1, static_cast<std::uint8_t>(readByte(kStatus34 + at + 1) | morph.bytes[3]));
        const std::uint32_t rows = kCommandMenus + at / 2 * kCommandMenuSize;
        for (std::uint32_t row = rows; row < rows + kCommandMenuSize; row += kCommandRowSize) {
            if (readByte(row) == static_cast<std::uint8_t>(BattleCommandId::MORPH)) {
                writeByte(row, static_cast<std::uint8_t>(BattleCommandId::REVERT));
            }
        }
        writeByte(kMorphedPartyMember, static_cast<std::uint8_t>(at));
        writeWord(kMorphMeter, laid.morph->counter);
        writeWord(kMorphCounterSpeed, laid.morph->speed);
        if (laid.morph->toldToThePresentation) {
            writeWord(kStatusesForTheGraphics12 + at, readWord(kStatus12 + at));
            writeWord(kStatusesForTheGraphics34 + at, readWord(kStatus34 + at));
        }
    }
    // A member's ATB gauge, the word the time update fills (_c211bb :2755-2763).
    if (laid.gauge) {
        writeWord(kGauge + detail::slotIndex(laid.gauge->member), laid.gauge->counter);
    }
}

}  // namespace ostinato::cartridge
