// What the frame interrupt leaves on the stack page when it interrupts the graphics program's frame wait, the status
// a graphics call is made in, and the waits at which the console crashes on its next interrupt.
//
// The battle program waits for a frame by calling graphics command $01 (battle/battle_main.asm:72-73 at the loop,
// :12077-12078 at the wrap-up). The interrupt that ends the wait pushes its sixteen-byte frame below the wait's stack
// pointer; one byte of it lands at $15DB at the loop's own wait, the actor of the record below the first, which a slot
// with no record index is refreshed as. A machine that runs no interrupt has the frame laid instead:
// byteTheInterruptLeaves() lays it out from the wait's stack pointer and names the byte at a cell.
//
// Two checks hold the status the laid frame names to the machine's own. checkTheStatusAtACall() reads the live status
// at every graphics call on the four bits every call is made with; checkTheOverflowAtTheLoopsCall() reads overflow in
// the status the loop pushed at its own call, the one wait the frame's statuses are laid at.
//
//     const std::uint8_t actor = byteTheInterruptLeaves(cells::kBelowTheRecordsActor, 0x15E0);
//     // the accumulator's high byte: 0, the byte a win's or a loss's wrap-up waits leave there
//     const std::uint8_t y = byteTheInterruptLeaves(cells::kWorkRam + 0x15DD, 0x15E7, call.y);
//     // the loop's own Y, low byte
#pragma once

#include <cstdint>
#include <optional>

#include "cartridge/calls.h"

namespace ostinato::cartridge {

// The status the frame interrupt pushes at the loop's frame wait, twice — the CPU's own push and BattleNMI's `php`
// (btlgfx_main.asm:1630): the accumulator narrow and interrupts disabled, every other bit clear. The field calls the
// battle with interrupts disabled (ExecBattle field/battle.asm:68, `sei` at field/reset.asm:503) and ExecBtlGfx keeps
// that across every graphics call (`php` and `plp`, battle_main.asm:16372, :16384), with the accumulator narrow and
// the index registers wide (:16373-16374).
inline constexpr std::uint8_t kStatusTheInterruptPushes = 0x24;
// The bits every graphics call is made with whoever calls: the accumulator narrow and the index registers wide, which
// ExecBtlGfx sets before its long call (battle_main.asm:16373-16374); interrupts disabled, which the field's `sei`
// sets before the battle (field/reset.asm:503) and nothing in the battle program writes; and decimal clear, which no
// `sed` anywhere in the cartridge sets. Negative, overflow, zero and carry are the battle program's last instructions'.
inline constexpr std::uint8_t kStatusBitsAtEveryCall = 0x3C;
// The overflow bit of the status. At the loop's own call it is clear, as the frame's laid statuses name it; away from
// that call it is whatever the battle program's last add, subtract or `bit` left.
inline constexpr std::uint8_t kOverflowBit = 0x40;

// The byte the frame interrupt (BattleNMI btlgfx_main.asm:1630-1639) leaves at `cell` when it interrupts the
// graphics program's frame wait (WaitVblank :3566-3570) at a stack pointer of `waitStackPointer`. The CPU pushes
// the program bank at S, the program counter at S-1 and S-2 and the status at S-3; BattleNMI pushes the status
// again at S-4 and then, both widths wide, the accumulator at S-5 and S-6, X at S-7 and S-8, Y at S-9 and S-10,
// the data bank at S-11, the direct page at S-12 and S-13 and a zero word at S-14 and S-15, each pair's high byte
// above its low.
//
// The program bank is the graphics program's; the accumulator, X and the direct page are the graphics program's at
// its wait (routines::kAccumulatorAtTheFrameWait, routines::kIndexAtTheFrameWait, and the battle's direct page);
// the data bank is the battle's. The statuses and Y are known at the loop's own wait alone, where `loopsY` is the
// loop's Y as the graphics call found it (GraphicsCall::y): the statuses are kStatusTheInterruptPushes there.
//
// Throws std::logic_error for the program counter's two bytes, whose value depends on where in its wait the
// interrupt lands; for a status or Y byte when no `loopsY` is given; and for a cell above the wait's stack pointer,
// more than fifteen below it, or outside work RAM's first bank.
[[nodiscard]] std::uint8_t byteTheInterruptLeaves(std::uint32_t cell, std::uint16_t waitStackPointer,
                                                  std::optional<std::uint16_t> loopsY = std::nullopt);

// Whether the frame interrupt's frame below a wait at `waitStackPointer` names a byte at `cell` that
// byteTheInterruptLeaves() answers (with `loopsY` as it would be given).
[[nodiscard]] bool theInterruptLeavesAByteThere(std::uint32_t cell, std::uint16_t waitStackPointer,
                                                std::optional<std::uint16_t> loopsY = std::nullopt);

// The status `liveStatus` a graphics call is made in, checked on kStatusBitsAtEveryCall against
// kStatusTheInterruptPushes. Throws std::logic_error naming the command and the status when they differ.
void checkTheStatusAtACall(const GraphicsCall& call, std::uint8_t liveStatus);

// The status the loop pushed at its own call (GraphicsCall::status, ExecBtlGfx's `php` at battle_main.asm:16372),
// checked on kOverflowBit: the interrupt that ends the loop's wait pushes that status again, and the frame laid there
// names it with overflow clear. Throws std::logic_error naming the command and the status when overflow is set.
void checkTheOverflowAtTheLoopsCall(const GraphicsCall& call);

// The cartridge's NMI and IRQ trampolines, $7E:1500-$7E:1507, which the graphics program's start points at its
// interrupt handlers (btlgfx_main.asm:220-221; field/reset.asm:801-802): this is their top byte.
inline constexpr std::uint16_t kTrampolinesTop = 0x1507;
// How far below where the frame interrupt lands its handler's pushes reach, measured on the real machine.
inline constexpr std::uint16_t kInterruptHandlerReachBelowItsLanding = 30;
// How far below the loop's frame wait the frame interrupt lands at its deepest, over every course of the battle
// program measured on the real machine: at the graphics program's own waits and inside its frame work.
inline constexpr std::uint16_t kInterruptsDeepestLandingBelowTheLoopsWait = 49;

// Whether a loop frame wait at `loopsWaitStackPointer` is one the console crashes at on its next interrupt: the
// interrupt's handler, landing as deep below it as it lands at its deepest, writes over the trampolines. A battle
// run on a machine with no interrupt is stalled there by this rule. A battle whose frames push deeper than
// kInterruptsDeepestLandingBelowTheLoopsWait below the loop's wait crashes on the console at a wait this rule passes.
[[nodiscard]] bool theInterruptCrashesAtTheLoopsWait(std::uint16_t loopsWaitStackPointer);

// Whether a wait's stack pointer lies outside work RAM's stack, where nothing can be laid below it and the console's
// pushes go into the register space: a battle is stalled at such a wait.
[[nodiscard]] bool aWaitsStackLiesOutsideWorkRam(std::uint16_t waitStackPointer);

}  // namespace ostinato::cartridge
