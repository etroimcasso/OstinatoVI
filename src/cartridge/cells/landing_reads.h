// The cells of the battle program's own ($7E:0000-3FFF) that the battle program, landing past one of its tables, read
// before anything wrote them: every landing past the level up's bonus table and the command table, run on the real
// machine from two battles — the first fight, and a second battle at another formation — from the last loop frame wait
// before the jump until the landing's course settled (for a course that stalls through a BRK, until the BRK). None of
// them is a cell a battle's state is laid in, one the battle's start writes, the stack's or one the machine is left
// holding by its own reset code (kCellsLeftAsTheMachineHasThem in the oracle's scenarios).
//
// Each cell carries what last wrote it before the jump on each of the two battles, as cellWriters() has it for every
// cell of work RAM (cartridge/cells/cell_writers.h), and every read of it with the landing that made it and the byte
// read.
//
//     using namespace ostinato::cartridge::cells;
//     if (const CellALandingReads* read = cellALandingReads(0x7E0002)) {
//         heldBy(read->onTheFirstFight);  // LandingReadHolder::TheGraphicsProgram
//     }
//     for (const LandingRead& run : landingReadsOf(0x7E0002)) { /* the landing, the byte read */ }
#pragma once

#include <cstdint>
#include <span>

#include "battle/past_a_table.h"
#include "cartridge/cells/cell_writers.h"

namespace ostinato::cartridge::cells {

// A cell a landing read before anything wrote it, and its last writer before the jump on each battle.
struct CellALandingReads {
    std::uint32_t cell = 0;
    LandingReadWriter onTheFirstFight = LandingReadWriter::NothingSincePowerOn;
    LandingReadWriter onTheSecondBattle = LandingReadWriter::NothingSincePowerOn;
};

// One landing's read of such a cell: the battle it was run from, the table it landed past and its index — the esper
// byte for a level up's bonus, the command for a command — and the byte read.
struct LandingRead {
    std::uint32_t cell = 0;
    MeasuredBattle battle = MeasuredBattle::TheFirstFight;
    battle::PastATable where = battle::PastATable::Command;
    std::uint8_t index = 0;
    std::uint8_t byte = 0;
};

// Every such cell, in address order.
[[nodiscard]] std::span<const CellALandingReads> cellsALandingReads();
// Every read of them, in address order and, for a cell, in the order the runs read it.
[[nodiscard]] std::span<const LandingRead> landingReadsOfTheCells();

// The row of `cell` ($7E:xxxx), or none for a cell no landing read before anything wrote it.
[[nodiscard]] const CellALandingReads* cellALandingReads(std::uint32_t cell);
// The reads of `cell`, empty for a cell no landing read so.
[[nodiscard]] std::span<const LandingRead> landingReadsOf(std::uint32_t cell);

}  // namespace ostinato::cartridge::cells
