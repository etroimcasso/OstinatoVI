// The battle's cells laid straight into a machine's work RAM (cartridge/machine_cells.h).

#include "cartridge/machine_cells.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "retropp/memory_region.h"

#include "cartridge/cells/damage/per_target.h"

namespace ostinato::cartridge {

void MachineCells::beginALay() {
    before_.clear();
    const std::vector<std::uint8_t> cells = machine_.vm().read(
        retropp::MemoryRegion{.at = cells::kWorkRam, .size = static_cast<std::uint32_t>(positions_.size())});
    std::copy(cells.begin(), cells.end(), positions_.begin());
    laying_ = true;
}

void MachineCells::write(std::uint32_t at, std::span<const std::uint8_t> bytes, CellWrite kind) {
    // What a routine has in flight is laid for a routine run alone on a laid state. A battle program kept running
    // has nothing in flight at a loop frame wait: those cells hold what its own last action left, and stay so.
    if (kind == CellWrite::InFlight) {
        return;
    }
    const retropp::MemoryRegion where{.at = at, .size = static_cast<std::uint32_t>(bytes.size())};
    const std::vector<std::uint8_t> held = machine_.vm().read(where);
    for (std::size_t i = 0; i < held.size(); ++i) {
        before_.try_emplace(at + static_cast<std::uint32_t>(i), held[i]);
    }
    machine_.vm().write(where, bytes);
}

void MachineCells::putBack(std::uint32_t at, std::uint8_t bits) {
    const auto held = before_.find(at);
    if (held == before_.end()) {
        return;
    }
    const auto byte = static_cast<std::uint8_t>((read(at) & ~bits) | (held->second & bits));
    const std::array<std::uint8_t, 1> bytes{byte};
    machine_.vm().write(retropp::MemoryRegion{.at = at, .size = 1}, bytes);
}

void MachineCells::leaveOut(std::uint32_t at, std::uint32_t count) {
    for (std::uint32_t cell = at; cell < at + count; ++cell) {
        putBack(cell, 0xFF);
    }
}

void MachineCells::leaveOutBits(std::uint32_t at, std::uint8_t bits) { putBack(at, bits); }

void MachineCells::leaveOutAsCarriedToNothing(std::uint32_t at, std::uint32_t count) { leaveOut(at, count); }

std::uint8_t MachineCells::read(std::uint32_t at) {
    return machine_.vm().read(retropp::MemoryRegion{.at = at, .size = 1})[0];
}

void MachineCells::layPastTheBattlesCells(std::uint32_t at, std::span<const std::uint8_t> bytes) {
    write(at, bytes, CellWrite::State);
}

}  // namespace ostinato::cartridge
