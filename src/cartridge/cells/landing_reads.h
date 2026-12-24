// The cells of the battle program's own ($7E:0000-3FFF) that the battle program, landing past one of its tables, read
// before anything wrote them: every landing past the level up's bonus table and the command table, run on the real
// machine from two battles — the first fight, and a second battle at another formation — from the last loop frame wait
// before the jump until the landing's course settled (for a course that stalls through a BRK, until the BRK). None of
// them is a cell a battle's state is laid in, one the battle's start writes, the stack's or one the machine is left
// holding by its own reset code (kCellsLeftAsTheMachineHasThem in the oracle's scenarios).
//
// Each cell carries what last wrote it before the jump on each of the two battles, and every read of it with the
// landing that made it and the byte read. A battle the cartridge's battle program is kept running beside from its
// start holds a cell's own byte when the battle program or its clock wrote it last; what the graphics program, the
// field and the other programs, the sound program or nothing since power-on left there is what the console holds and
// a machine laid from the port's state does not — the programs whose port holds it (heldBy()).
//
//     using namespace ostinato::cartridge::cells;
//     if (const CellALandingReads* read = cellALandingReads(kWorkRam + 0x0002)) {
//         heldBy(read->onTheFirstFight);  // LandingReadHolder::TheGraphicsProgram
//     }
//     for (const LandingRead& run : landingReadsOf(kWorkRam + 0x0002)) { /* the landing, the byte read */ }
#pragma once

#include <cstdint>
#include <span>

#include "battle/past_a_table.h"

namespace ostinato::cartridge::cells {

// What last wrote a cell before a jump past a table, as the measurement told the programs apart by their entries.
enum class LandingReadWriter : std::uint8_t {
    TheBattlesStart,
    ABattleStep,
    TheBattlesClock,
    TheGraphicsProgram,
    TheFrameInterruptInTheGraphicsProgram,
    TheField,
    TheFieldsReset,
    TheFrameInterruptInTheField,
    TheMenu,
    TheWorld,
    TheCutscene,
    TheSoundProgram,
    NothingSincePowerOn,
};

// Whose program a cell's byte comes from, for a battle kept running beside the port's: the battle program's own, the
// graphics program's, the field's and the other programs' a battle starts from, the sound program's, or the
// console's power-on bytes, which nothing has written.
enum class LandingReadHolder : std::uint8_t {
    TheBattleProgram,
    TheGraphicsProgram,
    TheFieldAndTheOtherPrograms,
    TheSoundProgram,
    PowerOn,
};

[[nodiscard]] constexpr LandingReadHolder heldBy(LandingReadWriter writer) {
    switch (writer) {
        case LandingReadWriter::TheBattlesStart:
        case LandingReadWriter::ABattleStep:
        case LandingReadWriter::TheBattlesClock: return LandingReadHolder::TheBattleProgram;
        case LandingReadWriter::TheGraphicsProgram:
        case LandingReadWriter::TheFrameInterruptInTheGraphicsProgram: return LandingReadHolder::TheGraphicsProgram;
        case LandingReadWriter::TheField:
        case LandingReadWriter::TheFieldsReset:
        case LandingReadWriter::TheFrameInterruptInTheField:
        case LandingReadWriter::TheMenu:
        case LandingReadWriter::TheWorld:
        case LandingReadWriter::TheCutscene: return LandingReadHolder::TheFieldAndTheOtherPrograms;
        case LandingReadWriter::TheSoundProgram: return LandingReadHolder::TheSoundProgram;
        case LandingReadWriter::NothingSincePowerOn: return LandingReadHolder::PowerOn;
    }
    return LandingReadHolder::PowerOn;
}

// The two battles the landings were run from.
enum class MeasuredBattle : std::uint8_t { TheFirstFight, TheSecondBattle };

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
