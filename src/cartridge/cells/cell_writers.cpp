// What last wrote each cell of work RAM before a jump past a table (cartridge/cells/cell_writers.h).

#include "cartridge/cells/cell_writers.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <stdexcept>

namespace ostinato::cartridge::cells {

namespace {

constexpr auto kRuns = std::to_array<CellWriters>({
#include "cartridge/cells/cell_writers_data.inc"
});

constexpr bool coversWorkRamWhole() {
    if (kRuns.front().first != kFirstWorkRamCell || kRuns.back().last != kLastWorkRamCell) {
        return false;
    }
    for (std::size_t i = 0; i < kRuns.size(); ++i) {
        if (kRuns[i].last < kRuns[i].first || (i > 0 && kRuns[i].first != kRuns[i - 1].last + 1)) {
            return false;
        }
    }
    return true;
}

static_assert(coversWorkRamWhole(), "the runs cover $7E:0000-$7F:FFFF in address order, with no gap and no overlap");

}  // namespace

std::span<const CellWriters> cellWriters() { return kRuns; }

const CellWriters& writersOf(std::uint32_t cell) {
    if (cell < kFirstWorkRamCell || cell > kLastWorkRamCell) {
        char text[64];
        std::snprintf(text, sizeof text, "the cell $%06X is not in work RAM", static_cast<unsigned>(cell));
        throw std::logic_error(text);
    }
    // The last run that starts at or before the cell; the runs leave no gap, so it holds the cell.
    const auto after = std::upper_bound(kRuns.begin(), kRuns.end(), cell,
                                        [](std::uint32_t at, const CellWriters& run) { return at < run.first; });
    return *(after - 1);
}

}  // namespace ostinato::cartridge::cells
