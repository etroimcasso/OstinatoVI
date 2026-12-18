// What the frame interrupt leaves on the stack page when it interrupts the graphics program's frame wait.
//
// The battle program waits for a frame by calling graphics command $01 (battle/battle_main.asm:72-73 at the loop,
// :12077-12078 at the wrap-up). The interrupt that ends the wait pushes its frame below the wait's stack pointer, and
// one byte of that frame lands at $15DB, the actor of the record below the first, which a slot with no record index
// is refreshed as. byteTheInterruptLeaves() lays the frame out from the wait's stack pointer and names the byte at a
// cell:
//
//     const std::uint8_t actor = byteTheInterruptLeaves(cells::kBelowTheRecordsActor, 0x15E0);
//     // the accumulator's high byte: 0, the byte a win's or a loss's wrap-up waits leave there
#pragma once

#include <cstdint>

namespace ostinato::cartridge {

// The byte the frame interrupt (BattleNMI btlgfx_main.asm:1630-1639) leaves at `cell` when it interrupts the
// graphics program's frame wait (WaitVblank :3566-3570) at a stack pointer of `waitStackPointer`. The CPU pushes
// the program bank, the program counter's two bytes and the status at S down to S-3; BattleNMI pushes the status
// again at S-4 and then, both widths wide, the accumulator at S-5 and S-6, X at S-7 and S-8, Y at S-9 and S-10,
// the data bank at S-11, the direct page at S-12 and S-13 and a zero word at S-14 and S-15, each pair's high byte
// above its low. The accumulator, X and the direct page are the graphics program's at its wait
// (routines::kAccumulatorAtTheFrameWait, routines::kIndexAtTheFrameWait, and the battle's direct page, whose high
// byte is cells::kDirectPageHighByteTheInterruptSaves).
//
// Returns the byte of the accumulator, X or the direct page that lands at `cell`: at $15DB the direct page's high
// byte for the loop's wait at $15E7, the accumulator's high byte for a win's or a loss's wrap-up wait at $15E0,
// and X's low byte for a special ending's at $15E3. Throws std::logic_error for a cell Y, the data bank, a status,
// the CPU's four bytes or the zero word covers, or that nothing the interrupt pushes reaches: a depth the battle
// has not been seen to wait at.
std::uint8_t byteTheInterruptLeaves(std::uint32_t cell, std::uint16_t waitStackPointer);

}  // namespace ostinato::cartridge
