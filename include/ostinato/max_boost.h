// How much a character's maximum HP or MP is raised.
#pragma once

#include <cstdint>

namespace ostinato {

// How much a character's maximum HP or MP is raised: what their equipment gives, of which only the largest
// boost worn counts, and what their record keeps beside its maxima for the battle to read
// (game::CharacterRecord::maxHpBoost and maxMpBoost).
enum class MaxBoost : std::uint8_t {
    None,
    Plus12Point5Percent,
    Plus25Percent,
    Plus50Percent,
};

}  // namespace ostinato
