// The cells a battle program landing past one of its tables read before anything wrote them
// (cartridge/cells/landing_reads.h).

#include "cartridge/cells/landing_reads.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace ostinato::cartridge::cells {

namespace {

constexpr auto kCells = std::to_array<CellALandingReads>({
#include "cartridge/cells/landing_read_cells_data.inc"
});

constexpr auto kReads = std::to_array<LandingRead>({
#include "cartridge/cells/landing_reads_data.inc"
});

static_assert(std::adjacent_find(kCells.begin(), kCells.end(),
                                 [](const CellALandingReads& a, const CellALandingReads& b) { return a.cell >= b.cell; }) ==
                  kCells.end(),
              "the cells are in address order, each once");
static_assert(std::is_sorted(kReads.begin(), kReads.end(),
                             [](const LandingRead& a, const LandingRead& b) { return a.cell < b.cell; }),
              "the reads are in address order");

}  // namespace

std::span<const CellALandingReads> cellsALandingReads() { return kCells; }

std::span<const LandingRead> landingReadsOfTheCells() { return kReads; }

const CellALandingReads* cellALandingReads(std::uint32_t cell) {
    const auto found = std::lower_bound(kCells.begin(), kCells.end(), cell,
                                        [](const CellALandingReads& row, std::uint32_t at) { return row.cell < at; });
    return found != kCells.end() && found->cell == cell ? &*found : nullptr;
}

std::span<const LandingRead> landingReadsOf(std::uint32_t cell) {
    const auto [first, last] =
        std::equal_range(kReads.begin(), kReads.end(), LandingRead{.cell = cell},
                         [](const LandingRead& a, const LandingRead& b) { return a.cell < b.cell; });
    return {first, last};
}

}  // namespace ostinato::cartridge::cells
