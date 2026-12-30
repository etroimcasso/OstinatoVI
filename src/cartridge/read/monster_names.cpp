#include "cartridge/read/monster_names.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "ostinato/monster_id.h"

namespace ostinato::cartridge {

namespace {

constexpr std::uint16_t kNoName = 0xFFFF;

std::uint16_t wordAt(std::span<const std::uint8_t, cells::kMonsterNameDataBytes> bytes, std::size_t at) {
    return static_cast<std::uint16_t>(bytes[at] | bytes[at + 1] << 8);
}

}  // namespace

battle::MonsterNameLines monsterNameLinesOf(std::span<const std::uint8_t, cells::kMonsterNameDataBytes> bytes) {
    battle::MonsterNameLines lines{};
    for (std::size_t line = 0; line < battle::kMonsterNameLines; ++line) {
        const std::uint16_t name = wordAt(bytes, 2 * line);
        lines[line] = battle::MonsterNameLine{
            .name = name == kNoName ? std::nullopt : std::optional{static_cast<MonsterId>(name)},
            .alive = bytes[2 * battle::kMonsterNameLines + 2 * line]};
    }
    return lines;
}

std::array<std::uint8_t, cells::kMonsterNameDataBytes> monsterNameBytesOf(const battle::MonsterNameLines& lines) {
    std::array<std::uint8_t, cells::kMonsterNameDataBytes> bytes{};
    for (std::size_t line = 0; line < battle::kMonsterNameLines; ++line) {
        const std::uint16_t name = lines[line].name ? static_cast<std::uint16_t>(*lines[line].name) : kNoName;
        bytes[2 * line] = static_cast<std::uint8_t>(name);
        bytes[2 * line + 1] = static_cast<std::uint8_t>(name >> 8);
        bytes[2 * battle::kMonsterNameLines + 2 * line] = lines[line].alive;
    }
    return bytes;
}

}  // namespace ostinato::cartridge
