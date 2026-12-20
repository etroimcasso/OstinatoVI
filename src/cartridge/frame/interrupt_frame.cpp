// The frame the interrupt pushes below the graphics program's frame wait, byte by byte; the status a graphics call is
// made in; and the waits the console crashes at.

#include "cartridge/frame/interrupt_frame.h"

#include <cstdint>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string>

#include "cartridge/cells/battle/state.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace routines;

namespace {

// How far below the wait's stack pointer each byte the interrupt pushes lands, a pair's high byte the nearer.
enum FrameByte : std::uint16_t {
    kProgramBank = 0,
    kProgramCounterHigh = 1,
    kProgramCounterLow = 2,
    kStatusTheCpuPushes = 3,
    kStatusBattleNmiPushes = 4,
    kAccumulatorHigh = 5,
    kAccumulatorLow = 6,
    kIndexXHigh = 7,
    kIndexXLow = 8,
    kIndexYHigh = 9,
    kIndexYLow = 10,
    kDataBank = 11,
    kDirectPageHigh = 12,
    kDirectPageLow = 13,
    kZeroWordHigh = 14,
    kZeroWordLow = 15,
};
// The interrupt's frame reaches fifteen bytes below the wait's stack pointer (BattleNMI :1630-1638).
constexpr std::uint16_t kFrameReachesBelow = kZeroWordLow;
// The highest stack address in work RAM: above it the stack page lies in the register space.
constexpr std::uint16_t kWorkRamStackTop = 0x1FFF;

std::uint8_t highByte(std::uint16_t word) {
    return static_cast<std::uint8_t>(word >> 8);
}

std::uint8_t lowByte(std::uint16_t word) {
    return static_cast<std::uint8_t>(word & 0xFF);
}

// A stack address as the listing writes it: four hexadecimal digits.
std::string hexWord(std::uint16_t word) {
    char text[5];
    std::snprintf(text, sizeof text, "%04X", word);
    return text;
}

std::string hexByte(std::uint8_t byte) {
    char text[3];
    std::snprintf(text, sizeof text, "%02X", byte);
    return text;
}

static_assert(cells::kDirectPageHighByteTheInterruptSaves == kBattleDirectPage >> 8,
              "the direct page the interrupt saves is the one the battle and the graphics program run on");

// The byte at `below` under the wait, or none where the frame's byte is not known.
std::optional<std::uint8_t> frameByte(std::uint16_t below, std::optional<std::uint16_t> loopsY) {
    switch (below) {
        case kProgramBank: return static_cast<std::uint8_t>(kGraphicsProgramBank >> 16);
        case kStatusTheCpuPushes:
        case kStatusBattleNmiPushes:
            return loopsY ? std::optional<std::uint8_t>{kStatusTheInterruptPushes} : std::nullopt;
        case kAccumulatorHigh: return highByte(kAccumulatorAtTheFrameWait);
        case kAccumulatorLow: return lowByte(kAccumulatorAtTheFrameWait);
        case kIndexXHigh: return highByte(kIndexAtTheFrameWait);
        case kIndexXLow: return lowByte(kIndexAtTheFrameWait);
        case kIndexYHigh: return loopsY ? std::optional<std::uint8_t>{highByte(*loopsY)} : std::nullopt;
        case kIndexYLow: return loopsY ? std::optional<std::uint8_t>{lowByte(*loopsY)} : std::nullopt;
        case kDataBank: return kBattleDataBank;
        case kDirectPageHigh: return cells::kDirectPageHighByteTheInterruptSaves;
        case kDirectPageLow: return lowByte(kBattleDirectPage);
        case kZeroWordHigh:
        case kZeroWordLow: return std::uint8_t{0};
        default: return std::nullopt;
    }
}

bool withinTheFrame(std::uint32_t cell, std::uint16_t waitStackPointer) {
    const auto place = static_cast<std::uint16_t>(cell & 0xFFFF);
    return (cell & ~std::uint32_t{0xFFFF}) == cells::kWorkRam && place <= waitStackPointer &&
           waitStackPointer - place <= kFrameReachesBelow;
}

}  // namespace

std::uint8_t byteTheInterruptLeaves(std::uint32_t cell, std::uint16_t waitStackPointer,
                                    std::optional<std::uint16_t> loopsY) {
    const auto place = static_cast<std::uint16_t>(cell & 0xFFFF);
    if (!withinTheFrame(cell, waitStackPointer)) {
        throw std::logic_error("the frame interrupt's frame at a wait of $" + hexWord(waitStackPointer) +
                               " reaches no cell at $" + hexWord(place));
    }
    const auto below = static_cast<std::uint16_t>(waitStackPointer - place);
    if (const std::optional<std::uint8_t> byte = frameByte(below, loopsY)) {
        return *byte;
    }
    if (below == kProgramCounterHigh || below == kProgramCounterLow) {
        throw std::logic_error("the frame interrupt's frame at a wait of $" + hexWord(waitStackPointer) +
                               " puts the program counter, which depends on where the interrupt lands, at $" +
                               hexWord(place));
    }
    throw std::logic_error("the frame interrupt's frame at a wait of $" + hexWord(waitStackPointer) +
                           " puts a status or Y, known at the loop's own wait alone, at $" + hexWord(place));
}

bool theInterruptLeavesAByteThere(std::uint32_t cell, std::uint16_t waitStackPointer,
                                  std::optional<std::uint16_t> loopsY) {
    return withinTheFrame(cell, waitStackPointer) &&
           frameByte(static_cast<std::uint16_t>(waitStackPointer - (cell & 0xFFFF)), loopsY).has_value();
}

void checkTheStatusAtACall(const GraphicsCall& call, std::uint8_t liveStatus) {
    if ((liveStatus & kStatusBitsAtEveryCall) != (kStatusTheInterruptPushes & kStatusBitsAtEveryCall)) {
        throw std::logic_error("graphics command $" + hexByte(call.command) + " was called in status $" +
                               hexByte(liveStatus) + ", not the battle's $" + hexByte(kStatusTheInterruptPushes) +
                               " in the accumulator's and the index registers' widths, decimal and the interrupt "
                               "disable");
    }
}

void checkTheOverflowAtTheLoopsCall(const GraphicsCall& call) {
    if ((call.status & kOverflowBit) != (kStatusTheInterruptPushes & kOverflowBit)) {
        throw std::logic_error("the loop's own call of graphics command $" + hexByte(call.command) +
                               " was made in status $" + hexByte(call.status) +
                               ", overflow set where the frame the interrupt pushes at its wait has it clear");
    }
}

bool theInterruptCrashesAtTheLoopsWait(std::uint16_t loopsWaitStackPointer) {
    return loopsWaitStackPointer <= kTrampolinesTop + kInterruptHandlerReachBelowItsLanding +
                                        kInterruptsDeepestLandingBelowTheLoopsWait;
}

bool aWaitsStackLiesOutsideWorkRam(std::uint16_t waitStackPointer) {
    return waitStackPointer > kWorkRamStackTop;
}

}  // namespace ostinato::cartridge
