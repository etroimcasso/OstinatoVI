// The battle's cells laid straight into a machine's work RAM: the CellWriter a battle run on the cartridge lays the
// port's state through.
//
//     cartridge::MachineCells cells{machine};
//     cartridge::StateLayer layer{cells, places};
//     layer.writeBattleState(state);          // every cell written to the machine as it is laid
//
// What the state does not mean stays the machine's own: a cell the layer writes and then leaves out, or the bits of
// one it leaves out, are put back as the machine held them before the lay's first write of the cell — a cell two
// writers lay keeps the machine's bits, not the first writer's — and what a routine would have in flight
// (CellWrite::InFlight) is not written, so a battle program kept running on the machine keeps its own leavings there.
// Each lay begins with beginALay().
#pragma once

#include <cstdint>
#include <span>
#include <unordered_map>

#include "cartridge/cell_writer.h"
#include "cartridge/machine.h"

namespace ostinato::cartridge {

class MachineCells final : public CellWriter {
public:
    // A writer onto `machine`, which must outlive it.
    explicit MachineCells(Machine& machine) noexcept : machine_(machine) {}

    // A lay of the state begins: what the machine holds from here is what a cell left out is put back to.
    void beginALay() { before_.clear(); }

    // Every write of the state lands on the machine in the order it is made; a write of what a routine has in flight
    // lands nowhere.
    void write(std::uint32_t at, std::span<const std::uint8_t> bytes, CellWrite kind) override;
    [[nodiscard]] std::uint8_t read(std::uint32_t at) override;
    void layPastTheBattlesCells(std::uint32_t at, std::span<const std::uint8_t> bytes) override;
    // The cells, or the bits, put back as the machine held them before the lay's first write of each.
    void leaveOut(std::uint32_t at, std::uint32_t count) override;
    void leaveOutBits(std::uint32_t at, std::uint8_t bits) override;
    void leaveOutAsCarriedToNothing(std::uint32_t at, std::uint32_t count) override;

private:
    void putBack(std::uint32_t at, std::uint8_t bits);

    Machine& machine_;
    // Each cell's byte before the lay's first write of it.
    std::unordered_map<std::uint32_t, std::uint8_t> before_;
};

}  // namespace ostinato::cartridge
