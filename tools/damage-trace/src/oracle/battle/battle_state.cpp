// The battle whole on the oracle: a BattleState laid into the cartridge's cells and compared with
// them by the bits that have meaning, and the gates that keep the comparison whole — every cell the
// battle program writes compared or listed, and every listed cell it reads written first.

#include "oracle/damage_oracle.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "battle/party_setup.h"
#include "data/formations.h"
#include "game/character_record.h"
#include "ostinato/item_id.h"
#include "ostinato/status_id.h"

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/lay/item_records.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::detail;

namespace {

// LoadBattleProp toggles the top four bits of the formation's first byte as it copies it (:7975-7977).
// $3205,x: bit 7 the battler may act after a Jump (set :264-266, cleared :1797-1799, read :2789, :5758);
// bit 2 Air Anchor is not on it (:1129-1131, :9024-9028, :9743-9745); bit 1 its near-fatal spell has not
// been cast this battle (:1626-1629).
// $3AA0,x, every bit a field: 0 on the field, 1 its commands come from the menu (:1437), 2 its menu is
// open, 3 its gauge is stopped, 4 a status holds it, 5 its action is queued (:2747), 6 control holds it
// (:1386-1409), 7 its menu may open (:1441).
// $B1's bits beyond the counterattack, the run (kCounterattackBit, kCannotRunBit, kEscapeBlockedBit) and
// the menus (kMenusClosedBit).
// A party slot's place in the monsters' index list (kMonsterIndex), $1FF9-$2000: no monster stands there.
}  // namespace

void DamageOracle::keptByTheGraphicsProgram(std::uint32_t at) {
    if (capture_ != nullptr) {
        capture_->graphicsProgramsCells.insert(at);
    }
}

void DamageOracle::holdPosition(std::uint32_t at, std::uint32_t count) {
    if (capture_ == nullptr) {
        return;
    }
    for (std::uint32_t cell = at; cell < at + count; ++cell) {
        capture_->cells.erase(cell);
        capture_->disagreements.erase(cell);
        capture_->positions.insert(cell);
    }
}

void DamageOracle::leaveOut(std::uint32_t at, std::uint32_t count) {
    if (capture_ == nullptr) {
        return;
    }
    for (std::uint32_t cell = at; cell < at + count; ++cell) {
        capture_->cells.erase(cell);
        capture_->disagreements.erase(cell);
        capture_->leftOut.insert(cell);
    }
}

void DamageOracle::leaveOutBits(std::uint32_t at, std::uint8_t bits) {
    if (capture_ != nullptr) {
        capture_->bitsLeftOut[at] |= bits;
    }
}

std::uint8_t DamageOracle::comparedBits(const LaidState& laid, std::uint32_t cell) {
    const auto leftOut = laid.bitsLeftOut.find(cell);
    return static_cast<std::uint8_t>(meaningBits(cell) & ~(leftOut == laid.bitsLeftOut.end() ? 0 : leftOut->second));
}

void DamageOracle::leaveOutAsCarriedToNothing(std::uint32_t at, std::uint32_t count) {
    leaveOut(at, count);
    if (capture_ == nullptr) {
        return;
    }
    for (std::uint32_t cell = at; cell < at + count; ++cell) {
        capture_->carriedToNothing.insert(cell);
    }
}

DamageOracle::LaidState DamageOracle::layState(const battle::BattleState& state,
                                               const BattleCells* cartridge) {
    LaidState laid;
    capture_ = &laid;
    positionsFrom_ = cartridge;
    layer_.writeBattleState(state);
    positionsFrom_ = nullptr;
    capture_ = nullptr;
    return laid;
}

std::string DamageOracle::compareBattleState(const battle::BattleState& state, const BattleCells& cartridge,
                                             const BattleCells* beforeTheRoutine) {
    const LaidState laid = layState(state, &cartridge);
    std::string lines;
    char text[112];
    for (const auto& [cell, bits] : laid.disagreements) {
        if ((bits & comparedBits(laid, cell)) != 0) {
            std::snprintf(text, sizeof text, "$7E:%04X two writers lay it differently (bits %02X)\n", cell & 0xFFFF,
                          bits & comparedBits(laid, cell));
            lines += text;
        }
    }
    for (const auto& [cell, port] : laid.cells) {
        const std::uint32_t offset = cell - kWorkRam;
        if (cell < kWorkRam || offset >= cartridge.size()) {
            continue;
        }
        if (beforeTheRoutine != nullptr && laid.graphicsProgramsCells.contains(cell)) {
            const std::uint8_t before = (*beforeTheRoutine)[offset];
            if (cartridge[offset] != before) {
                std::snprintf(text, sizeof text,
                              "$7E:%04X the graphics program's, written by the routine: before %02X after %02X\n",
                              offset, before, cartridge[offset]);
                lines += text;
            }
            continue;
        }
        const std::uint8_t meaning = comparedBits(laid, cell);
        if (((cartridge[offset] ^ port) & meaning) != 0) {
            std::snprintf(text, sizeof text, "$7E:%04X port %02X cartridge %02X (bits %02X)\n", offset, port,
                          cartridge[offset], meaning);
            lines += text;
        }
    }
    return lines;
}

std::string DamageOracle::uncoveredWrites(const battle::BattleState& state,
                                          const std::set<std::uint32_t>& written, const BattleCells* cartridge) {
    const LaidState laid = layState(state, cartridge);
    std::string lines;
    char text[80];
    for (const std::uint32_t cell : written) {
        // A bit the state laid leaves out has no meaning in that state: written, it is still covered.
        const auto bitsLeftOut = laid.bitsLeftOut.find(cell);
        const std::uint8_t compared =
            laid.cells.contains(cell) ? meaningBits(cell) : 0;
        const std::uint8_t stateless = bitsLeftOut == laid.bitsLeftOut.end() ? 0 : bitsLeftOut->second;
        const auto left = static_cast<std::uint8_t>(~(compared | stateless | notComparedBits(cell)));
        if (left != 0 && !laid.leftOut.contains(cell) && !laid.positions.contains(cell)) {
            std::snprintf(text, sizeof text, "$7E:%04X written, bits %02X not compared\n", cell & 0xFFFF, left);
            lines += text;
        }
    }
    return lines;
}

std::string DamageOracle::carriedReads(const battle::BattleState& state,
                                       const std::vector<UnwrittenRead>& reads, const BattleCells* cartridge,
                                       CarriedFrom from) {
    const LaidState laid = layState(state, cartridge);
    std::set<std::uint32_t> named;
    std::string lines;
    char text[80];
    for (const UnwrittenRead& read : reads) {
        // A cell compared in part is held by the bits compared: its row on kCellsNotCompared names
        // every reader of the rest. A return reads what its own call pushed.
        const bool held = (laid.cells.contains(read.at) && comparedBits(laid, read.at) != 0) ||
                          laid.positions.contains(read.at) || laid.carriedToNothing.contains(read.at);
        const bool leftAsItIs =
            from == CarriedFrom::AStep ? leftAsTheMachineHasItInAStep(read.at) : leftAsTheMachineHasIt(read.at);
        if (held || onTheStack(read.at) || leftAsItIs || named.contains(read.at)) {
            continue;
        }
        named.insert(read.at);
        std::snprintf(text, sizeof text, "$7E:%04X read after the comparison, %02X, not compared\n", read.at & 0xFFFF,
                      read.value);
        lines += text;
    }
    return lines;
}

}  // namespace ostinato::trace
