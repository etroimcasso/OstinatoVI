// The records a party member's battle menu hands the battle program, drawn by its own lists.

#include "scenarios/battle/records.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <vector>

#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/player_intake.h"
#include "battle/spell_lists.h"
#include "data/battle_commands.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/esper_id.h"
#include "ostinato/item_id.h"

#include "cartridge/cells/battle/state.h"
#include "scenarios/common/draws.h"

namespace ostinato::trace {

using namespace detail;

namespace {

// The eight techniques of Blitz, Bushido and Magitek, and the eight outcomes of the slot reels.
constexpr int kEightChoices = 8;
// The eight dances.
constexpr int kDances = 8;
// An attack byte of any value but the one that means none.
constexpr int kLastAttackByte = 0xFE;

AttackId anyAttackByte(std::mt19937& rng) {
    return static_cast<AttackId>(upTo(rng, kLastAttackByte));
}

AttackId oneOfEight(std::mt19937& rng) {
    return static_cast<AttackId>(upTo(rng, kEightChoices - 1));
}

// The base a command counts its attacks from, for the commands that have one.
std::optional<int> attackBase(BattleCommandId command) {
    for (const CommandAttackBase& base : kCommandAttackBases) {
        if (base.command == command) {
            return static_cast<int>(base.attackBase);
        }
    }
    return std::nullopt;
}

// The spells among `entries` the member can cast.
template <std::size_t N>
std::vector<AttackId> castable(const std::array<std::optional<battle::SpellListEntry>, N>& entries) {
    std::vector<AttackId> spells;
    for (const std::optional<battle::SpellListEntry>& entry : entries) {
        if (entry && entry->castable) {
            spells.push_back(entry->spell);
        }
    }
    return spells;
}

template <typename T>
const T& pick(std::mt19937& rng, const std::vector<T>& from) {
    return from[rng() % from.size()];
}

// The attack a command's record carries, or nothing when the command needs a spell the member cannot cast.
std::optional<AttackId> drawAttack(std::mt19937& rng, const battle::BattleState& state, const battle::Battler& member,
                                   BattleCommandId command) {
    const std::optional<int> base = attackBase(command);
    if (base && oneIn(rng, 8)) {
        return anyAttackByte(rng);
    }
    switch (command) {
        case BattleCommandId::MAGIC:
        case BattleCommandId::X_MAGIC: {
            const std::vector<AttackId> spells = castable(member.spells.magic);
            if (spells.empty()) {
                return std::nullopt;
            }
            return pick(rng, spells);
        }
        case BattleCommandId::LORE: {
            const std::vector<AttackId> lores = castable(member.spells.lores);
            if (lores.empty()) {
                return std::nullopt;
            }
            return static_cast<AttackId>(static_cast<int>(pick(rng, lores)) - base.value_or(0));
        }
        case BattleCommandId::SUMMON:
            if (oneIn(rng, 2) || !member.spells.esper) {
                return AttackId::NONE;
            }
            return static_cast<AttackId>(static_cast<int>(*member.spells.esper) - static_cast<int>(EsperId::RAMUH));
        case BattleCommandId::ITEM:
        case BattleCommandId::THROW:
        case BattleCommandId::TOOLS: {
            std::vector<ItemId> items;
            for (const battle::BattleItem& item : state.inventory.items) {
                const auto id = static_cast<std::uint8_t>(item.item);
                const bool tool = id >= cartridge::cells::kFirstToolItem && id - cartridge::cells::kFirstToolItem < cartridge::cells::kToolCount;
                if (item.item != ItemId::EMPTY && (command != BattleCommandId::TOOLS || tool)) {
                    items.push_back(item.item);
                }
            }
            if (items.empty()) {
                return command == BattleCommandId::TOOLS
                           ? static_cast<AttackId>(cartridge::cells::kFirstToolItem + upTo(rng, cartridge::cells::kToolCount - 1))
                           : static_cast<AttackId>(ItemId::EMPTY);
            }
            return static_cast<AttackId>(pick(rng, items));
        }
        case BattleCommandId::DANCE:
            return oneIn(rng, 2) ? AttackId::NONE : static_cast<AttackId>(upTo(rng, kDances - 1));
        case BattleCommandId::RAGE:
            return oneIn(rng, 2) ? AttackId::NONE : anyAttackByte(rng);
        case BattleCommandId::SLOT:
        case BattleCommandId::BLITZ:
        case BattleCommandId::BUSHIDO:
        case BattleCommandId::MAGITEK:
            return oneOfEight(rng);
        default:
            return anyAttackByte(rng);
    }
}

}  // namespace

battle::BattlerSet drawRecordTargets(std::mt19937& rng, const battle::BattleState& state) {
    if (oneIn(rng, 4)) {
        return {};
    }
    std::vector<battle::BattlerSlot> present;
    for (int index = 0; index < battle::kBattlerSlots; ++index) {
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
        if (state.at(slot).present) {
            present.push_back(slot);
        }
    }
    if (present.empty()) {
        return {};
    }
    const battle::BattlerSlot chosen = pick(rng, present);
    if (oneIn(rng, 2)) {
        return battle::BattlerSet::of(chosen);
    }
    battle::BattlerSet side;
    for (const battle::BattlerSlot slot : present) {
        if (slot.isCharacter() == chosen.isCharacter()) {
            side.add(slot);
        }
    }
    return side;
}

std::optional<battle::PlayerAction> drawPlayerRecordOf(std::mt19937& rng, const battle::BattleState& state,
                                                       battle::BattlerSlot member, BattleCommandId command,
                                                       std::optional<AttackId> attack) {
    const battle::Battler& battler = state.at(member);
    const bool held = std::any_of(battler.commands.begin(), battler.commands.end(), [&](const battle::MenuCommand& row) {
        return row.usable && row.command == command;
    });
    if (!held) {
        return std::nullopt;
    }
    if (!attack) {
        attack = drawAttack(rng, state, battler, command);
        if (!attack) {
            return std::nullopt;
        }
    }
    battle::PlayerAction record{.character = member,
                                .command = command,
                                .attack = *attack,
                                .targets = drawRecordTargets(rng, state)};
    if (command == BattleCommandId::X_MAGIC) {
        record.secondAttack = drawAttack(rng, state, battler, command).value_or(*attack);
        record.secondTargets = drawRecordTargets(rng, state);
    }
    return record;
}

std::optional<battle::PlayerAction> drawPlayerRecord(std::mt19937& rng, const battle::BattleState& state,
                                                     battle::BattlerSlot member) {
    const battle::Battler& battler = state.at(member);
    std::vector<BattleCommandId> rows;
    for (const battle::MenuCommand& row : battler.commands) {
        if (row.usable && row.command != BattleCommandId::NONE) {
            rows.push_back(row.command);
        }
    }
    if (rows.empty()) {
        return std::nullopt;
    }
    const BattleCommandId command = pick(rng, rows);
    const std::optional<AttackId> attack = drawAttack(rng, state, battler, command);
    if (!attack) {
        return std::nullopt;
    }
    battle::PlayerAction record{.character = member,
                                .command = command,
                                .attack = *attack,
                                .targets = drawRecordTargets(rng, state)};
    if (command == BattleCommandId::X_MAGIC) {
        record.secondAttack = drawAttack(rng, state, battler, command).value_or(*attack);
        record.secondTargets = drawRecordTargets(rng, state);
    }
    return record;
}

}  // namespace ostinato::trace
