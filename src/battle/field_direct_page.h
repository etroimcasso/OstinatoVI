// The cells of the field's direct page a battle writes.
//
// While a battle runs, the field's 256-byte direct page (its most-used variables: the scratchpad, the map
// layers' clips and pointers, and the rest) is saved in work RAM, and put back when the battle returns,
// before the field reloads the map it was on. The battle reads none of it. A spell order of 6 or 7 places
// some spells past the battle's spell list (battle/spell_lists.h), and the battle writes each such spell's
// number into the saved page: under order 7, white magic over nine cells of the field's scratchpad
// ($24-$2C), and under order 6 or 7 effect magic (and under 7 black magic too) over BG3's vertical clip, the
// map's chunk-change source and position and the map layers' pointers ($8B-$9F).
//
// BattleState::fieldDirectPage collects those writes as the battle makes them, and BattleResult hands them
// back for the field to put into its page:
//
//     BattleResult result = writeBack(state);
//     for (std::size_t cell = 0; cell < kFieldDirectPageCells; ++cell) {
//         if (const auto byte = result.fieldDirectPage.cells[cell]) {
//             fieldDirectPage[cell] = *byte;   // the battle wrote this cell
//         }
//     }
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace ostinato::battle {

inline constexpr std::size_t kFieldDirectPageCells = 256;

// The cells of the field's scratchpad ($0E-$3F) a battle can write.
inline constexpr std::uint8_t kScratchpadRunFirst = 0x24;
inline constexpr std::uint8_t kScratchpadRunLast = 0x2C;

// The map cells a battle can write: BG3's vertical clip ($8B), the map's chunk-change source and position
// ($8C-$90), and the map layers' pointers ($91-$9F, the last the low byte of BG3's first-column pointer).
inline constexpr std::uint8_t kMapRunFirst = 0x8B;
inline constexpr std::uint8_t kMapRunLast = 0x9F;

// The cells of the field's direct page a battle has written, by their place in the page, each holding the
// byte last written there; a cell the battle has not written is empty.
struct FieldDirectPageWrites {
    std::array<std::optional<std::uint8_t>, kFieldDirectPageCells> cells{};

    bool operator==(const FieldDirectPageWrites&) const = default;
};

}  // namespace ostinato::battle
