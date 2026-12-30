// The monsters' name list read off the sixteen bytes the battle program builds for the graphics program and the
// graphics program keeps as the names it last drew (cells/battle/state.h: kMonsterNameData, kMonsterNamesDrawn, kMonsterNameDataBytes).
//
//     const battle::MonsterNameLines drawn = cartridge::monsterNameLinesOf(bytesAt(kMonsterNamesDrawn));
//     writeBytes(kMonsterNamesDrawn, cartridge::monsterNameBytesOf(state.monsterNamesDrawn));
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "battle/battle_state.h"
#include "cartridge/cells/battle/state.h"

namespace ostinato::cartridge {

// Four name words, $FFFF for an empty line, then four count words: each line's name and how many share it, the
// count's low byte (UpdateMonsterGfxBuf battle_main.asm:15169-15262).
[[nodiscard]] battle::MonsterNameLines monsterNameLinesOf(std::span<const std::uint8_t, cells::kMonsterNameDataBytes> bytes);

// The same sixteen bytes written out from the lines, the inverse of monsterNameLinesOf(): what a lay of the battle's
// state writes over the names last drawn.
[[nodiscard]] std::array<std::uint8_t, cells::kMonsterNameDataBytes> monsterNameBytesOf(const battle::MonsterNameLines& lines);

}  // namespace ostinato::cartridge
