// The battle's cells laid straight into a machine's work RAM: the CellWriter a battle run on the cartridge lays the
// port's state through.
//
//     cartridge::MachineCells cells{machine};
//     cartridge::StateLayer layer{cells, places};
//     layer.writeBattleState(state);          // every cell written to the machine as it is laid
#pragma once

#include <cstdint>
#include <span>

#include "cartridge/cell_writer.h"
#include "cartridge/machine.h"

namespace ostinato::cartridge {

class MachineCells final : public CellWriter {
public:
    // A writer onto `machine`, which must outlive it.
    explicit MachineCells(Machine& machine) noexcept : machine_(machine) {}

    // Every write lands on the machine in the order it is made, whatever it lays.
    void write(std::uint32_t at, std::span<const std::uint8_t> bytes, CellWrite kind) override;
    [[nodiscard]] std::uint8_t read(std::uint32_t at) override;
    void layPastTheBattlesCells(std::uint32_t at, std::span<const std::uint8_t> bytes) override;

private:
    Machine& machine_;
};

}  // namespace ostinato::cartridge
