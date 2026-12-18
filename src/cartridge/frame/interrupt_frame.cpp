// The frame the interrupt pushes below the graphics program's frame wait, byte by byte.

#include "cartridge/frame/interrupt_frame.h"

#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>

#include "cartridge/cells/battle/state.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace routines;

namespace {

// How far below the wait's stack pointer each register the interrupt saves lands, its high byte the nearer.
constexpr std::uint16_t kAccumulatorHighByteBelow = 5;
constexpr std::uint16_t kIndexXHighByteBelow = 7;
constexpr std::uint16_t kDirectPageHighByteBelow = 12;
// The interrupt's frame reaches fifteen bytes below the wait's stack pointer (BattleNMI :1630-1638).
constexpr std::uint16_t kFrameReachesBelow = 15;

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

static_assert(cells::kDirectPageHighByteTheInterruptSaves == kBattleDirectPage >> 8,
              "the direct page the interrupt saves is the one the battle and the graphics program run on");

}  // namespace

std::uint8_t byteTheInterruptLeaves(std::uint32_t cell, std::uint16_t waitStackPointer) {
    const auto place = static_cast<std::uint16_t>(cell & 0xFFFF);
    if ((cell & ~std::uint32_t{0xFFFF}) != cells::kWorkRam || place > waitStackPointer ||
        waitStackPointer - place > kFrameReachesBelow) {
        throw std::logic_error("the frame interrupt's frame at a wait of $" + hexWord(waitStackPointer) +
                               " reaches no cell at $" + hexWord(place));
    }
    switch (waitStackPointer - place) {
        case kAccumulatorHighByteBelow: return highByte(kAccumulatorAtTheFrameWait);
        case kAccumulatorHighByteBelow + 1: return lowByte(kAccumulatorAtTheFrameWait);
        case kIndexXHighByteBelow: return highByte(kIndexAtTheFrameWait);
        case kIndexXHighByteBelow + 1: return lowByte(kIndexAtTheFrameWait);
        case kDirectPageHighByteBelow: return cells::kDirectPageHighByteTheInterruptSaves;
        case kDirectPageHighByteBelow + 1: return lowByte(kBattleDirectPage);
        default:
            throw std::logic_error("the frame interrupt's frame at a wait of $" + hexWord(waitStackPointer) +
                                   " puts Y, the data bank, a status, the CPU's own pushes or its zero word at $" +
                                   hexWord(place));
    }
}

}  // namespace ostinato::cartridge
