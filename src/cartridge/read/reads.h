// A byte, a word or a run of the machine's memory, as the readers in cartridge/read/ take them.
#pragma once

#include <cstdint>
#include <vector>

#include "retropp/memory_region.h"
#include "retropp/vm.h"

namespace ostinato::cartridge {

[[nodiscard]] inline std::uint8_t byteAt(retropp::Vm& vm, std::uint32_t at) {
    return vm.read(retropp::MemoryRegion{.at = at, .size = 1})[0];
}

// A little-endian word.
[[nodiscard]] inline std::uint16_t wordAt(retropp::Vm& vm, std::uint32_t at) {
    const std::vector<std::uint8_t> bytes = vm.read(retropp::MemoryRegion{.at = at, .size = 2});
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

[[nodiscard]] inline std::vector<std::uint8_t> bytesAt(retropp::Vm& vm, std::uint32_t at, std::uint32_t count) {
    return vm.read(retropp::MemoryRegion{.at = at, .size = count});
}

}  // namespace ostinato::cartridge
