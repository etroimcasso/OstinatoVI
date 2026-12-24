// What last wrote each cell of work RAM ($7E:0000-$7F:FFFF) at the loop frame wait before a jump past one of the
// battle program's tables, run on the real machine from two battles — the first fight, and a second battle at another
// formation — and whose program that writer is.
//
// A battle the cartridge's battle program is kept running beside from its start holds a cell's own byte when the
// battle program or its clock wrote it last; what the graphics program, the field and the other programs, the sound
// program or nothing since power-on left there is what the console holds and a machine laid from the port's state
// does not — the programs whose port holds it (heldBy()). A landing past a table can read any of these cells first.
//
//     using namespace ostinato::cartridge::cells;
//     const CellWriters& writers = writersOf(0x7E1069);
//     writers.onTheFirstFight;           // LandingReadWriter::TheScanlineInterruptInTheField
//     heldBy(writers.onTheFirstFight);   // LandingReadHolder::TheFieldAndTheOtherPrograms
//
// The rows are runs of consecutive cells whose two writers are the same, in address order, with no gap and no
// overlap; writersOf() throws std::logic_error for a cell outside work RAM.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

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
    // The field's scanline interrupt, which advances the map's eight BG1/BG2 animation counters ($1069 + 13i) and
    // the BG3 counter ($10D1) on the field's frames, the last of them just before a battle's entry.
    TheScanlineInterruptInTheField,
    // The field's code entered through its extension entries. In a battle that is the field's timer routine, which
    // the graphics program calls on every frame of its frame work it does not pause and once at its opening: its
    // register saves and the call's return on the field stack's page, and the timer flag byte $1DD1.
    TheFieldsRoutinesOtherProgramsCall,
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

// How many holders there are, for a count kept per holder.
inline constexpr std::size_t kLandingReadHolders = static_cast<std::size_t>(LandingReadHolder::PowerOn) + 1;

// The program whose port makes the byte `writer` leaves. The field's routines other programs call are the graphics
// program's: in a battle every byte of theirs is made at the graphics program's call, on its frames.
[[nodiscard]] constexpr LandingReadHolder heldBy(LandingReadWriter writer) {
    switch (writer) {
        case LandingReadWriter::TheBattlesStart:
        case LandingReadWriter::ABattleStep:
        case LandingReadWriter::TheBattlesClock: return LandingReadHolder::TheBattleProgram;
        case LandingReadWriter::TheGraphicsProgram:
        case LandingReadWriter::TheFrameInterruptInTheGraphicsProgram:
        case LandingReadWriter::TheFieldsRoutinesOtherProgramsCall: return LandingReadHolder::TheGraphicsProgram;
        case LandingReadWriter::TheField:
        case LandingReadWriter::TheFieldsReset:
        case LandingReadWriter::TheFrameInterruptInTheField:
        case LandingReadWriter::TheScanlineInterruptInTheField:
        case LandingReadWriter::TheMenu:
        case LandingReadWriter::TheWorld:
        case LandingReadWriter::TheCutscene: return LandingReadHolder::TheFieldAndTheOtherPrograms;
        case LandingReadWriter::TheSoundProgram: return LandingReadHolder::TheSoundProgram;
        case LandingReadWriter::NothingSincePowerOn: return LandingReadHolder::PowerOn;
    }
    return LandingReadHolder::PowerOn;
}

// The two battles the measurements were run from.
enum class MeasuredBattle : std::uint8_t { TheFirstFight, TheSecondBattle };

// The first and the last cell of work RAM.
inline constexpr std::uint32_t kFirstWorkRamCell = 0x7E0000;
inline constexpr std::uint32_t kLastWorkRamCell = 0x7FFFFF;

// A run of consecutive cells, first to last, and the last writer of each before the jump on each battle.
struct CellWriters {
    std::uint32_t first = 0;
    std::uint32_t last = 0;
    LandingReadWriter onTheFirstFight = LandingReadWriter::NothingSincePowerOn;
    LandingReadWriter onTheSecondBattle = LandingReadWriter::NothingSincePowerOn;
};

// Every run, in address order, covering work RAM whole.
[[nodiscard]] std::span<const CellWriters> cellWriters();

// The run `cell` lies in. Throws std::logic_error for a cell outside $7E:0000-$7F:FFFF.
[[nodiscard]] const CellWriters& writersOf(std::uint32_t cell);

}  // namespace ostinato::cartridge::cells
