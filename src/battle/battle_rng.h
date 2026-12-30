// The battle's random numbers.
//
// Every random choice a battle makes reads the next entry of the shipped 256-entry RNG table
// (rngByte), from a position that advances one entry per draw and wraps after the last. The
// battle loop also moves the position on by one entry, without drawing, as it is entered and on
// every step it takes, so the numbers a battle sees depend on how many steps it has run.
//
//     BattleRng rng(seed);
//     std::uint8_t r = rng.next();       // 0-255
//     std::uint8_t k = rng.below(8);     // 0-7
//     bool heads = rng.coin();
//     auto target = rng.pickFrom(aliveMonsters);
//
// The position is a byte: its width is the table's length, and wrapping is how the table repeats.
//
// One roll reads other entries: the Chain Saw's kill (battle/item_attack.cpp) reads the 256 bytes
// that lie 256 × N bytes past the table's start, where N is a byte the field leaves above the
// position — the table itself while N is 0. nextFrom() steps the same position and reads such a
// set of entries instead:
//
//     std::uint8_t roll = rng.nextFrom(state.chainSawRollEntries);
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "battle/battler_set.h"
#include "data/rng_table.h"
#include "ostinato/random_threshold.h"

namespace ostinato::battle {

// 256 bytes a roll reads by the position: entry i is what a roll at position i returns.
using RngEntries = std::array<std::uint8_t, 256>;

// The RNG table's own entries, in position order: what next() reads.
inline constexpr RngEntries kRngTableEntries = [] {
    RngEntries entries{};
    for (std::size_t i = 0; i < entries.size(); ++i) {
        entries[i] = kRngTable[i].value;
    }
    return entries;
}();

class BattleRng {
public:
    explicit constexpr BattleRng(std::uint8_t position = 0) : position_(position) {}

    // The position of the last entry read.
    constexpr std::uint8_t position() const { return position_; }

    // Move on one entry without drawing — the battle loop's once-per-step advance.
    void advance() { ++position_; }

    // The next entry: 0-255.
    std::uint8_t next();

    // Move on one entry, as next() does, and return the entry of `entries` at the new position.
    // With kRngTableEntries it is next().
    std::uint8_t nextFrom(const RngEntries& entries);

    // A number from 0 to n - 1: the next entry scaled by n / 256. Always draws, even for n of 1,
    // and returns 0 for n of 0.
    std::uint8_t below(std::uint8_t n);

    // A coin flip: the low bit of the next entry.
    bool coin();

    // One member of `set`, each equally likely, counting the party's members first (by position)
    // and then the monsters'. An empty set draws nothing and returns nothing; a set of one still
    // draws.
    std::optional<BattlerSlot> pickFrom(BattlerSet set);

private:
    std::uint8_t position_;
};

// One of four choices drawn by a row of weights (kRandomBitRates): each offered choice reaches up
// to its weight + 1 further along a running total, and a draw below that total picks the first
// choice whose reach it falls short of. Returns the index of that choice, or nothing when none is
// offered. Always draws.
//
//     const std::array<bool, 4> offered{true, true, false, false};
//     std::optional<std::size_t> picked = pickWeighted(rng, kRandomBitRates[0].weights, offered);
std::optional<std::size_t> pickWeighted(BattleRng& rng, const std::array<RandomThreshold, 4>& weights,
                                        const std::array<bool, 4>& offered);

}  // namespace ostinato::battle
