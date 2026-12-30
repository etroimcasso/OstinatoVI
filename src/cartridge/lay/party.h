// The party as the cartridge keeps it in its cells: where each character record and spell list lies, and every
// cell the party fills, in address order.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "ostinato/character_prop_id.h"

#include "cartridge/lay/laid.h"

namespace ostinato::cartridge::detail {

// The first cell of character record `index`.
std::uint32_t recordAt(std::size_t index);

// The first cell of `actor`'s spell list, a byte per learnable spell.
std::uint32_t spellListAt(CharacterPropId actor);

// One cell of the party's image: where it is and what it holds.
struct PartyCell {
    std::uint32_t at = 0;
    std::uint8_t value = 0;
};

// Every cell the party's image fills, in address order: the sixteen records, their party bytes, the gil, the play
// time at the last save and the steps walked, the spells the first twelve characters know, the Morph supply, the
// SwdTechs, the Blitzes, the lores, the rages, the dances known, the SwdTechs' names, the configuration and the
// window palettes.
std::vector<PartyCell> partyImage(const PartyCells& cells);

}  // namespace ostinato::cartridge::detail
