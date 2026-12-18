// The layer's own writes and reads of the cells, each through its CellWriter.

#include "cartridge/lay/state_layer.h"

#include <array>
#include <cstdint>
#include <span>

#include "retropp/memory_region.h"

namespace ostinato::cartridge {

void StateLayer::writeBytes(const retropp::MemoryRegion& place, std::span<const std::uint8_t> bytes) {
    cells_.write(place.at, bytes.first(place.size), CellWrite::State);
}

void StateLayer::writeInFlightBytes(const retropp::MemoryRegion& place, std::span<const std::uint8_t> bytes) {
    cells_.write(place.at, bytes.first(place.size), CellWrite::InFlight);
}

void StateLayer::writeInFlightByte(std::uint32_t at, std::uint8_t value) {
    const std::array<std::uint8_t, 1> bytes{value};
    cells_.write(at, bytes, CellWrite::InFlight);
}

void StateLayer::writeInFlightWord(std::uint32_t at, std::uint16_t value) {
    const std::array<std::uint8_t, 2> bytes{static_cast<std::uint8_t>(value & 0xFF), static_cast<std::uint8_t>(value >> 8)};
    cells_.write(at, bytes, CellWrite::InFlight);
}

void StateLayer::writeByte(std::uint32_t at, std::uint8_t value) {
    const std::array<std::uint8_t, 1> bytes{value};
    cells_.write(at, bytes, CellWrite::State);
}

void StateLayer::writeWord(std::uint32_t at, std::uint16_t value) {
    const std::array<std::uint8_t, 2> bytes{static_cast<std::uint8_t>(value & 0xFF), static_cast<std::uint8_t>(value >> 8)};
    cells_.write(at, bytes, CellWrite::State);
}

std::uint8_t StateLayer::readByte(std::uint32_t at) {
    return cells_.read(at);
}

}  // namespace ostinato::cartridge
