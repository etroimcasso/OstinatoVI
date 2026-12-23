// The battle's cells laid straight into a machine's work RAM (cartridge/machine_cells.h).

#include "cartridge/machine_cells.h"

#include <cstdint>
#include <span>

#include "retropp/memory_region.h"

namespace ostinato::cartridge {

void MachineCells::write(std::uint32_t at, std::span<const std::uint8_t> bytes, CellWrite) {
    machine_.vm().write(retropp::MemoryRegion{.at = at, .size = static_cast<std::uint32_t>(bytes.size())}, bytes);
}

std::uint8_t MachineCells::read(std::uint32_t at) {
    return machine_.vm().read(retropp::MemoryRegion{.at = at, .size = 1})[0];
}

void MachineCells::layPastTheBattlesCells(std::uint32_t at, std::span<const std::uint8_t> bytes) {
    write(at, bytes, CellWrite::State);
}

}  // namespace ostinato::cartridge
