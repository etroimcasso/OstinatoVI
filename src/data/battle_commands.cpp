#include "data/battle_commands.h"

#include <array>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace ostinato {

namespace {

// The table's 32 rows, keyed by BattleCommandId. Each row maps a command to
// its properties; the generated rows carry the command as a typed field.
constexpr std::array<BattleCommandPropertiesEntry, 32> kBattleCommandProperties =
    {{
#include "data/generated/battle_cmd_prop_data.inc"
    }};

// Every command-keyed table is in command-id order: the entry at position i is
// command i. This is the invariant the accessors rely on to index by command.
template <typename Table>
constexpr bool commandMatchesPosition(const Table& table) {
    for (std::size_t i = 0; i < table.size(); ++i) {
        if (table[i].command != static_cast<BattleCommandId>(i)) {
            return false;
        }
    }
    return true;
}

static_assert(commandMatchesPosition(kBattleCommandProperties),
              "kBattleCommandProperties must be in command-id order");
static_assert(commandMatchesPosition(kCommandAdvanceWait),
              "kCommandAdvanceWait must be in command-id order");
static_assert(commandMatchesPosition(kCommandTargetingInit),
              "kCommandTargetingInit must be in command-id order");

}  // namespace

const BattleCommandProperties& battleCommandProperties(BattleCommandId cmd) {
    const auto i = static_cast<std::size_t>(cmd);
    assert(i < kBattleCommandProperties.size() && "battle command out of range");
    return kBattleCommandProperties[i].record;
}

std::span<const BattleCommandPropertiesEntry> battleCommandProperties() {
    return kBattleCommandProperties;
}

std::span<const BattleCommandProperties, kCommandBytes> compiledBattleCommandProperties() {
    static const BattleCommandPropertiesByCommand properties = [] {
        BattleCommandPropertiesByCommand all{};
        for (const BattleCommandPropertiesEntry& entry : kBattleCommandProperties) {
            all[static_cast<std::size_t>(entry.command)] = entry.record;
        }
        return all;
    }();
    return properties;
}

BattleCommandPropertiesByCommand battleCommandPropertiesFrom(std::span<const std::uint8_t> fromTheTable) {
    static_assert(std::is_trivially_copyable_v<BattleCommandProperties>);
    if (fromTheTable.size() < kCommandBytes * sizeof(BattleCommandProperties)) {
        throw std::invalid_argument("the properties of every command byte need 128 rows' bytes");
    }
    BattleCommandPropertiesByCommand all{};
    for (std::size_t command = 0; command < kCommandBytes; ++command) {
        std::memcpy(&all[command], fromTheTable.data() + command * sizeof(BattleCommandProperties),
                    sizeof(BattleCommandProperties));
    }
    return all;
}

std::uint8_t commandAdvanceWait(BattleCommandId cmd) {
    const auto i = static_cast<std::size_t>(cmd);
    assert(i < kCommandAdvanceWait.size() && "battle command out of range");
    return kCommandAdvanceWait[i].wait;
}

CommandTargetingInit commandTargetingInit(BattleCommandId cmd) {
    const auto i = static_cast<std::size_t>(cmd);
    assert(i < kCommandTargetingInit.size() && "battle command out of range");
    return kCommandTargetingInit[i].init;
}

}  // namespace ostinato
