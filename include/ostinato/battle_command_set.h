// A four-byte set of battle commands: one bit for each command 0-31. Command n is bit n % 8 of
// byte n / 8, the order the cartridge's GetBitPtr gives (battle_main.asm:13474), so the set is
// the same four bytes as the cartridge's command masks (the confused, berserk and retarget
// tables).
//
//     constexpr BattleCommandSet set = BattleCommandSet::of(BattleCommandId::FIGHT, BattleCommandId::JUMP);
//     set.has(BattleCommandId::JUMP);   // true
//
// has() and set() take a command under 32. The random pick tests a command row of 32 and up too,
// reading the bytes the cartridge keeps after its two tables; it does so through its own run
// (confusedPickAllows() and berserkPickAllows() in data/battle_tables.h), never through this type.
#pragma once

#include <array>
#include <cassert>
#include <concepts>
#include <cstdint>

#include "ostinato/battle_command_id.h"

namespace ostinato {

struct BattleCommandSet {
    std::array<std::uint8_t, 4> bytes = {};

    // The commands the set holds a bit for.
    static constexpr std::uint8_t kCommands = 32;

    // Whether command `cmd` is in the set. `cmd` is under 32.
    constexpr bool has(BattleCommandId cmd) const {
        const auto n = static_cast<std::uint8_t>(cmd);
        assert(n < kCommands && "a command past the set's four bytes");
        return (bytes[n >> 3] & static_cast<std::uint8_t>(1u << (n & 0x07))) != 0;
    }

    // Put command `cmd` in the set. `cmd` is under 32.
    constexpr void set(BattleCommandId cmd) {
        const auto n = static_cast<std::uint8_t>(cmd);
        assert(n < kCommands && "a command past the set's four bytes");
        bytes[n >> 3] |= static_cast<std::uint8_t>(1u << (n & 0x07));
    }

    // The set of the commands given: BattleCommandSet::of(FIGHT, STEAL, ...). With none, the empty set.
    static constexpr BattleCommandSet of(std::same_as<BattleCommandId> auto... cmds) {
        BattleCommandSet result{};
        (result.set(cmds), ...);
        return result;
    }
};

static_assert(sizeof(BattleCommandSet) == 4, "BattleCommandSet is the cartridge's four-byte command mask");

}  // namespace ostinato
