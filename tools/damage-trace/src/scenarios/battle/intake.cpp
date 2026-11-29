// The intake and aim cases, their port sides and their reach tables.

#include "scenarios/battle/intake.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "battle/actions.h"
#include "battle/battle_hooks.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/command_executor.h"
#include "battle/player_intake.h"
#include "data/battle_commands.h"
#include "data/battle_tables.h"
#include "data/monster_sprites.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/status_id.h"

#include "cells/battle/state.h"
#include "scenarios/battle/records.h"
#include "scenarios/common/bytes.h"
#include "scenarios/common/draws.h"
#include "scenarios/common/report_text.h"

namespace ostinato::trace {

using namespace detail;

namespace {

// The menu's commands, Fight to Magitek; a command past them takes no wait and no aim (CalcCmdDelay
// :621-622).
constexpr int kMenuCommands = 30;
constexpr int kLastCommandByte = 0xFE;
// An advance wait near the longest a wait can be (:629-635): the longest is 254.
constexpr int kNearTheLongestWait = 230;
constexpr int kLongestWait = 254;
// The slot reel outcomes 0 and 1 are the two Joker Dooms.
constexpr std::size_t kJokerDoomOutcomes = 2;
constexpr int kBlitzes = 8;

std::vector<battle::BattlerSlot> seatedAndStanding(const battle::BattleState& state) {
    std::vector<battle::BattlerSlot> members;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        const battle::Battler& member = state.at(slot);
        if (member.actor && member.present && !member.status.has(StatusId::DEAD)) {
            members.push_back(slot);
        }
    }
    return members;
}

std::optional<int> attackBase(BattleCommandId command) {
    for (const CommandAttackBase& base : kCommandAttackBases) {
        if (base.command == command) {
            return static_cast<int>(base.attackBase);
        }
    }
    return std::nullopt;
}

}  // namespace

IntakeCase drawIntakeCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                          const assets::HiRomImage& cartridge) {
    while (true) {
        LoopStep step = drawLoopStep(rng, text, sprites, cartridge);
        battle::BattleState& state = step.state;
        std::vector<battle::BattlerSlot> members = seatedAndStanding(state);
        if (members.empty()) {
            continue;
        }
        std::shuffle(members.begin(), members.end(), rng);
        const int wanted = 1 + upTo(rng, static_cast<int>(std::min<std::size_t>(members.size(), cells::kPlayerRecordCount)) - 1);
        for (const battle::BattlerSlot member : members) {
            if (static_cast<int>(state.chosenActions.size()) == wanted) {
                break;
            }
            const std::optional<battle::PlayerAction> record = drawPlayerRecord(rng, state, member);
            if (!record) {
                continue;
            }
            battle::Battler& battler = state.at(member);
            battler.inBattleMenu = true;
            if (oneIn(rng, 4)) {
                battler.status.set(oneIn(rng, 2) ? StatusId::CONFUSE : StatusId::ZOMBIE);
            }
            state.chosenActions.push_back(*record);
        }
        if (state.chosenActions.empty()) {
            continue;
        }
        if (oneIn(rng, 8)) {
            state.ending = battle::BattleEnding{};
            state.menusDisabled = true;
        }
        const auto place = static_cast<std::uint32_t>(upTo(rng, static_cast<int>(cells::kPlayerRecordCount) - 1));
        const auto next = static_cast<std::uint8_t>(place * cells::kPlayerRecordSize);
        return IntakeCase{.step = std::move(step), .recordsNext = next};
    }
}

battle::BattleState portIntake(const IntakeCase& c) {
    battle::BattleHooks hooks;
    const MonsterSprites sprites{};
    battle::CommandExecutor executor{hooks, noText(), sprites};
    battle::BattleState state = c.step.state;
    battle::takePlayerActions(state, executor);
    return state;
}

std::string describe(const IntakeCase& c) {
    std::string text = "records from " + std::to_string(c.recordsNext) + ":";
    for (const battle::PlayerAction& record : c.step.state.chosenActions) {
        text += " " + slotText(record.character) + " command " + std::to_string(static_cast<int>(record.command)) +
                " attack " + std::to_string(static_cast<int>(record.attack)) + " targets " + setText(record.targets);
        if (record.command == BattleCommandId::X_MAGIC) {
            text += " then " + std::to_string(static_cast<int>(record.secondAttack)) + " targets " +
                    setText(record.secondTargets);
        }
        text += ",";
    }
    if (c.step.state.ending) {
        text += " while the end plays";
    }
    return text;
}

namespace {

constexpr std::array<std::string_view, 27> kIntakeRows{{
    "one record",
    "two records",
    "three records",
    "four records",
    "the ring wrapping past its end",
    "Magic",
    "X-Magic",
    "Lore",
    "Summon of the esper equipped",
    "Summon of an esper named",
    "Magitek",
    "Bushido",
    "a Blitz known",
    "a Blitz not known",
    "a count past the last attack",
    "Item",
    "Throw",
    "Tools",
    "a Joker Doom",
    "a reel's esper",
    "another reel",
    "a dance at random",
    "a dance named",
    "a rage at random",
    "a rage named",
    "a Muddled or Zombie member",
    "while the end plays",
}};

}  // namespace

std::span<const std::string_view> intakeReachRows() { return kIntakeRows; }

std::vector<std::string_view> intakeReached(const IntakeCase& c) {
    const battle::BattleState& state = c.step.state;
    std::vector<std::string_view> reached;
    const std::size_t records = state.chosenActions.size();
    reached.push_back(kIntakeRows[records - 1]);
    if (c.recordsNext / cells::kPlayerRecordSize + records > cells::kPlayerRecordCount) {
        reached.emplace_back("the ring wrapping past its end");
    }
    bool muddled = false;
    for (const battle::PlayerAction& record : state.chosenActions) {
        const battle::Battler& member = state.at(record.character);
        muddled = muddled || member.status.has(StatusId::CONFUSE) || member.status.has(StatusId::ZOMBIE);
        const auto attack = static_cast<int>(record.attack);
        if (const std::optional<int> base = attackBase(record.command);
            base && record.attack != AttackId::NONE && attack + *base > static_cast<int>(AttackId::NONE)) {
            reached.emplace_back("a count past the last attack");
        }
        switch (record.command) {
            case BattleCommandId::MAGIC: reached.emplace_back("Magic"); break;
            case BattleCommandId::X_MAGIC: reached.emplace_back("X-Magic"); break;
            case BattleCommandId::LORE: reached.emplace_back("Lore"); break;
            case BattleCommandId::SUMMON:
                reached.emplace_back(record.attack == AttackId::NONE ? "Summon of the esper equipped"
                                                                     : "Summon of an esper named");
                break;
            case BattleCommandId::MAGITEK: reached.emplace_back("Magitek"); break;
            case BattleCommandId::BUSHIDO: reached.emplace_back("Bushido"); break;
            case BattleCommandId::BLITZ:
                if (attack < kBlitzes) {
                    reached.emplace_back(state.party.blitzesKnown.has(static_cast<std::uint8_t>(attack)) ? "a Blitz known"
                                                                                                          : "a Blitz not known");
                }
                break;
            case BattleCommandId::ITEM: reached.emplace_back("Item"); break;
            case BattleCommandId::THROW: reached.emplace_back("Throw"); break;
            case BattleCommandId::TOOLS: reached.emplace_back("Tools"); break;
            case BattleCommandId::SLOT: {
                const auto outcome = static_cast<std::size_t>(attack);
                if (outcome < kJokerDoomOutcomes) {
                    reached.emplace_back("a Joker Doom");
                } else if (outcome < kSlotOutcomes.size() && kSlotOutcomes[outcome].attack == AttackId::NONE) {
                    reached.emplace_back("a reel's esper");
                } else {
                    reached.emplace_back("another reel");
                }
                break;
            }
            case BattleCommandId::DANCE:
                reached.emplace_back(record.attack == AttackId::NONE ? "a dance at random" : "a dance named");
                break;
            case BattleCommandId::RAGE:
                reached.emplace_back(record.attack == AttackId::NONE ? "a rage at random" : "a rage named");
                break;
            default: break;
        }
    }
    if (muddled) {
        reached.emplace_back("a Muddled or Zombie member");
    }
    if (state.ending) {
        reached.emplace_back("while the end plays");
    }
    return reached;
}

AimCase drawAimCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                    const assets::HiRomImage& cartridge) {
    while (true) {
        LoopStep step = drawLoopStep(rng, text, sprites, cartridge);
        battle::BattleState& state = step.state;
        std::vector<battle::BattlerSlot> actors = seatedAndStanding(state);
        std::vector<battle::BattlerSlot> present;
        for (int index = 0; index < battle::kBattlerSlots; ++index) {
            const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
            if (state.at(slot).present) {
                present.push_back(slot);
                if (slot.isMonster()) {
                    actors.push_back(slot);
                }
            }
        }
        if (actors.empty()) {
            continue;
        }
        AimCase c;
        c.actor = actors[rng() % actors.size()];
        const auto command = oneIn(rng, 16) ? kMenuCommands + upTo(rng, kLastCommandByte - kMenuCommands)
                                            : upTo(rng, kMenuCommands - 1);
        c.command = battle::CommandAction{.command = static_cast<BattleCommandId>(command),
                                          .attack = static_cast<AttackId>(upTo(rng, kLastCommandByte)),
                                          .targets = oneIn(rng, 2) ? battle::BattlerSet{} : drawRecordTargets(rng, state)};
        battle::Battler& actor = state.at(c.actor);
        if (oneIn(rng, 8)) {
            actor.advanceWait.reset();
        } else if (oneIn(rng, 4)) {
            actor.advanceWait = static_cast<std::uint8_t>(kNearTheLongestWait + upTo(rng, kLongestWait - kNearTheLongestWait));
        } else {
            actor.advanceWait = static_cast<std::uint8_t>(upTo(rng, kLongestWait));
        }
        if (oneIn(rng, 2) && !present.empty()) {
            // One battler away, or every battler present on its side, so the aim's choice hangs on them.
            const battle::BattlerSlot away = present[rng() % present.size()];
            const bool wholeSide = oneIn(rng, 2);
            for (const battle::BattlerSlot slot : present) {
                if (slot == away || (wholeSide && slot.isCharacter() == away.isCharacter())) {
                    state.awayFromTheField.add(slot);
                }
            }
        }
        state.awayFromTheFieldUnreachable = oneIn(rng, 2);
        c.step = std::move(step);
        return c;
    }
}

PortAim portAim(const AimCase& c) {
    battle::BattleHooks hooks;
    const MonsterSprites sprites{};
    battle::CommandExecutor executor{hooks, noText(), sprites};
    PortAim port{.state = c.step.state, .command = c.command};
    battle::addAdvanceWait(port.state, executor, c.actor, port.command);
    return port;
}

std::string describe(const AimCase& c) {
    const battle::BattleState& state = c.step.state;
    const std::optional<std::uint8_t> wait = state.at(c.actor).advanceWait;
    return slotText(c.actor) + " command " + std::to_string(static_cast<int>(c.command.command)) + " attack " +
           std::to_string(static_cast<int>(c.command.attack)) + " targets " + setText(c.command.targets) + " wait " +
           (wait ? std::to_string(*wait) : std::string{"unset"}) + " away " + setText(state.awayFromTheField) +
           (state.awayFromTheFieldUnreachable ? " unreachable" : " reachable");
}

namespace {

constexpr std::array<std::string_view, 9> kAimRows{{
    "a party member's command",
    "a monster's command",
    "a command past the menu's",
    "a wait from unset",
    "a wait run up to its longest",
    "targets given",
    "targets aimed",
    "a battler away kept in reach",
    "a battler away left out",
}};

}  // namespace

std::span<const std::string_view> aimReachRows() { return kAimRows; }

std::vector<std::string_view> aimReached(const AimCase& c) {
    const battle::BattleState& state = c.step.state;
    std::vector<std::string_view> reached;
    reached.emplace_back(c.actor.isCharacter() ? "a party member's command" : "a monster's command");
    if (static_cast<int>(c.command.command) >= kMenuCommands) {
        reached.emplace_back("a command past the menu's");
        return reached;
    }
    const std::optional<std::uint8_t> wait = state.at(c.actor).advanceWait;
    if (!wait) {
        reached.emplace_back("a wait from unset");
    } else if (*wait + commandAdvanceWait(c.command.command) >= kLongestWait) {
        reached.emplace_back("a wait run up to its longest");
    }
    if (!c.command.targets.empty()) {
        reached.emplace_back("targets given");
        return reached;
    }
    reached.emplace_back("targets aimed");
    if (!state.awayFromTheField.empty()) {
        reached.emplace_back(state.awayFromTheFieldUnreachable ? "a battler away left out" : "a battler away kept in reach");
    }
    return reached;
}

}  // namespace ostinato::trace
