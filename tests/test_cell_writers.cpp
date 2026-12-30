// What last wrote each cell of work RAM before a jump past a table (cartridge/cells/cell_writers.h): the runs cover
// work RAM whole and in order, the cells the measured landings read carry the same writers, and the cells the field's
// scanline interrupt and the field's timer routine wrote carry those writers and their holders.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>

#include "cartridge/cells/cell_writers.h"
#include "cartridge/cells/landing_reads.h"

namespace ostinato::test {
namespace {

using cartridge::cells::CellALandingReads;
using cartridge::cells::cellsALandingReads;
using cartridge::cells::CellWriters;
using cartridge::cells::cellWriters;
using cartridge::cells::heldBy;
using cartridge::cells::kFirstWorkRamCell;
using cartridge::cells::kLastWorkRamCell;
using cartridge::cells::LandingReadHolder;
using cartridge::cells::LandingReadWriter;
using cartridge::cells::writersOf;

TEST(CellWriters, TheRunsCoverWorkRamWholeInOrder) {
    const auto runs = cellWriters();
    ASSERT_FALSE(runs.empty());
    EXPECT_EQ(runs.front().first, kFirstWorkRamCell);
    EXPECT_EQ(runs.back().last, kLastWorkRamCell);
    for (std::size_t i = 0; i < runs.size(); ++i) {
        EXPECT_LE(runs[i].first, runs[i].last) << "run " << i;
        if (i > 0) {
            EXPECT_EQ(runs[i].first, runs[i - 1].last + 1) << "run " << i;
            // A run ends where a cell's pair of writers changes.
            EXPECT_FALSE(runs[i].onTheFirstFight == runs[i - 1].onTheFirstFight &&
                         runs[i].onTheSecondBattle == runs[i - 1].onTheSecondBattle)
                << "run " << i;
        }
        EXPECT_EQ(&writersOf(runs[i].first), &runs[i]);
        EXPECT_EQ(&writersOf(runs[i].last), &runs[i]);
    }
    EXPECT_THROW((void)writersOf(kFirstWorkRamCell - 1), std::logic_error);
    EXPECT_THROW((void)writersOf(kLastWorkRamCell + 1), std::logic_error);
}

TEST(CellWriters, EveryCellALandingReadHasTheWritersItWasMeasuredWith) {
    for (const CellALandingReads& read : cellsALandingReads()) {
        const CellWriters& writers = writersOf(read.cell);
        EXPECT_EQ(writers.onTheFirstFight, read.onTheFirstFight) << std::hex << read.cell;
        EXPECT_EQ(writers.onTheSecondBattle, read.onTheSecondBattle) << std::hex << read.cell;
    }
}

TEST(CellWriters, TheLowCellsTheDrawnLandingsReadAreHeldAsMeasured) {
    // The cells below $7E:4000 the drawn battles' landings read first that no measured landing read, and whose
    // program left each, the same on both battles.
    const std::pair<std::uint32_t, LandingReadHolder> cells[] = {
        {0x7E0000, LandingReadHolder::TheGraphicsProgram},
        {0x7E0001, LandingReadHolder::TheGraphicsProgram},
        {0x7E0004, LandingReadHolder::TheGraphicsProgram},
        {0x7E0005, LandingReadHolder::TheGraphicsProgram},
        {0x7E0006, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E0007, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E000F, LandingReadHolder::TheGraphicsProgram},
        {0x7E0034, LandingReadHolder::TheGraphicsProgram},
        {0x7E0035, LandingReadHolder::TheGraphicsProgram},
        {0x7E003A, LandingReadHolder::TheGraphicsProgram},
        {0x7E003B, LandingReadHolder::TheGraphicsProgram},
        {0x7E0040, LandingReadHolder::TheGraphicsProgram},
        {0x7E0041, LandingReadHolder::TheGraphicsProgram},
        {0x7E0048, LandingReadHolder::TheGraphicsProgram},
        {0x7E0049, LandingReadHolder::TheGraphicsProgram},
        {0x7E0060, LandingReadHolder::TheGraphicsProgram},
        {0x7E0061, LandingReadHolder::TheGraphicsProgram},
        {0x7E0092, LandingReadHolder::TheGraphicsProgram},
        {0x7E00C7, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E00D4, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E00D5, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E00D6, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E00E0, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E00E3, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E03E3, LandingReadHolder::TheGraphicsProgram},
        {0x7E03E4, LandingReadHolder::TheGraphicsProgram},
        {0x7E0F42, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E0F43, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E1092, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E1093, LandingReadHolder::TheFieldAndTheOtherPrograms},
        {0x7E1110, LandingReadHolder::TheFieldAndTheOtherPrograms},
    };
    for (const auto& [cell, holder] : cells) {
        const CellWriters& writers = writersOf(cell);
        EXPECT_EQ(heldBy(writers.onTheFirstFight), holder) << std::hex << cell;
        EXPECT_EQ(heldBy(writers.onTheSecondBattle), holder) << std::hex << cell;
    }
}

TEST(CellWriters, TheMapsAnimationCountersAreTheFieldsScanlineInterrupts) {
    // The eight BG1/BG2 animation counters, 13 bytes apart from $1069, and the BG3 counter at $10D1, two cells each.
    for (std::uint32_t counter = 0x7E1069; counter <= 0x7E10D1; counter += 13) {
        for (const std::uint32_t cell : {counter, counter + 1}) {
            const CellWriters& writers = writersOf(cell);
            EXPECT_EQ(writers.onTheFirstFight, LandingReadWriter::TheScanlineInterruptInTheField) << std::hex << cell;
            EXPECT_EQ(writers.onTheSecondBattle, LandingReadWriter::TheScanlineInterruptInTheField) << std::hex << cell;
        }
    }
    EXPECT_EQ(heldBy(LandingReadWriter::TheScanlineInterruptInTheField), LandingReadHolder::TheFieldAndTheOtherPrograms);
    EXPECT_NE(writersOf(0x7E106B).onTheFirstFight, LandingReadWriter::TheScanlineInterruptInTheField);
}

TEST(CellWriters, TheTimerRoutinesCellsAreHeldByTheGraphicsProgram) {
    const CellWriters& timerFlags = writersOf(0x7E1DD1);
    EXPECT_EQ(timerFlags.onTheFirstFight, LandingReadWriter::TheFieldsRoutinesOtherProgramsCall);
    EXPECT_EQ(timerFlags.onTheSecondBattle, LandingReadWriter::TheFieldsRoutinesOtherProgramsCall);
    // The routine's register saves and the call's return on the field stack's page, at the depth of the graphics
    // program's call that made them, which the two battles reached differently.
    EXPECT_EQ(writersOf(0x7E15A9).onTheFirstFight, LandingReadWriter::TheFieldsRoutinesOtherProgramsCall);
    EXPECT_EQ(writersOf(0x7E15A9).onTheSecondBattle, LandingReadWriter::TheFieldsRoutinesOtherProgramsCall);
    EXPECT_EQ(writersOf(0x7E15C6).onTheFirstFight, LandingReadWriter::TheFieldsRoutinesOtherProgramsCall);
    EXPECT_EQ(writersOf(0x7E15C6).onTheSecondBattle, LandingReadWriter::TheFieldsRoutinesOtherProgramsCall);
    EXPECT_EQ(writersOf(0x7E15C9).onTheFirstFight, LandingReadWriter::TheFieldsRoutinesOtherProgramsCall);
    EXPECT_EQ(writersOf(0x7E15C9).onTheSecondBattle, LandingReadWriter::TheMenu);
    EXPECT_EQ(heldBy(LandingReadWriter::TheFieldsRoutinesOtherProgramsCall), LandingReadHolder::TheGraphicsProgram);
}

}  // namespace
}  // namespace ostinato::test
