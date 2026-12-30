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
#include <utility>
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

#include "cartridge/cells/battle/state.h"
#include "scenarios/battle/records.h"
#include "cartridge/lay/bytes.h"
#include "scenarios/common/draws.h"
#include "scenarios/common/report_text.h"

namespace ostinato::trace {

using namespace detail;
using namespace cartridge::detail;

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
// A Blitz byte from here up is not checked against the blitzes known (FixPlayerAttack :12754).
constexpr int kUncheckedBlitzFrom = 0x80;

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

constexpr std::array<std::string_view, 28> kIntakeRows{{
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
    "a Blitz count past the eight",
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

enum IntakeRow : std::size_t {
    kOneRecordRow,
    kTwoRecordsRow,
    kThreeRecordsRow,
    kFourRecordsRow,
    kWrappingRow,
    kMagicRow,
    kXMagicRow,
    kLoreRow,
    kSummonEquippedRow,
    kSummonNamedRow,
    kMagitekRow,
    kBushidoRow,
    kBlitzKnownRow,
    kBlitzNotKnownRow,
    kBlitzPastTheEightRow,
    kPastTheLastAttackRow,
    kItemRow,
    kThrowRow,
    kToolsRow,
    kJokerDoomRow,
    kReelsEsperRow,
    kAnotherReelRow,
    kDanceAtRandomRow,
    kDanceNamedRow,
    kRageAtRandomRow,
    kRageNamedRow,
    kMuddledRow,
    kEndPlaysRow,
};
static_assert(kEndPlaysRow + 1 == kIntakeRows.size(), "one enumerator per intake row");
static_assert(kWrappingRow - kOneRecordRow == cartridge::cells::kPlayerRecordCount, "one row per count of records");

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

enum AimRow : std::size_t {
    kMemberCommandRow,
    kMonsterCommandRow,
    kPastTheMenuRow,
    kWaitFromUnsetRow,
    kWaitToTheLongestRow,
    kTargetsGivenRow,
    kTargetsAimedRow,
    kAwayKeptRow,
    kAwayLeftOutRow,
};
static_assert(kAwayLeftOutRow + 1 == kAimRows.size(), "one enumerator per aim row");

// A row of the aim sweep's table a case's targets are left for the aim in.
bool leavesTheTargets(std::string_view aimed) {
    return aimed == kAimRows[kTargetsAimedRow] || aimed == kAimRows[kAwayKeptRow] || aimed == kAimRows[kAwayLeftOutRow];
}

// The commands the intake rows of one command name.
constexpr std::array<std::pair<IntakeRow, BattleCommandId>, 20> kRowCommands{{
    {kMagicRow, BattleCommandId::MAGIC},
    {kXMagicRow, BattleCommandId::X_MAGIC},
    {kLoreRow, BattleCommandId::LORE},
    {kSummonEquippedRow, BattleCommandId::SUMMON},
    {kSummonNamedRow, BattleCommandId::SUMMON},
    {kMagitekRow, BattleCommandId::MAGITEK},
    {kBushidoRow, BattleCommandId::BUSHIDO},
    {kBlitzKnownRow, BattleCommandId::BLITZ},
    {kBlitzNotKnownRow, BattleCommandId::BLITZ},
    {kBlitzPastTheEightRow, BattleCommandId::BLITZ},
    {kItemRow, BattleCommandId::ITEM},
    {kThrowRow, BattleCommandId::THROW},
    {kToolsRow, BattleCommandId::TOOLS},
    {kJokerDoomRow, BattleCommandId::SLOT},
    {kReelsEsperRow, BattleCommandId::SLOT},
    {kAnotherReelRow, BattleCommandId::SLOT},
    {kDanceAtRandomRow, BattleCommandId::DANCE},
    {kDanceNamedRow, BattleCommandId::DANCE},
    {kRageAtRandomRow, BattleCommandId::RAGE},
    {kRageNamedRow, BattleCommandId::RAGE},
}};

// The command a record holds to reach the intake row `aimed`: the row's own, or for a count past the last
// attack one of the commands that count from a base; none for a row no command names.
std::optional<BattleCommandId> commandForRow(std::mt19937& rng, std::string_view aimed) {
    for (const auto& [row, command] : kRowCommands) {
        if (aimed == kIntakeRows[row]) {
            return command;
        }
    }
    if (aimed == kIntakeRows[kPastTheLastAttackRow]) {
        return kCommandAttackBases[rng() % kCommandAttackBases.size()].command;
    }
    return std::nullopt;
}

// One intake case, aimed at the row `aimed` (none when empty): for a count of records, that many wanted; for
// the ring wrapping, two or more records read from its last place; for a row a command names, the command in
// a row of each member's menu, as the menu lets it be chosen; a Muddled or Zombie member, and the end playing,
// for their rows.
IntakeCase drawIntakeOnce(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                          BattleBackgroundId noDanceBackground,
                          const assets::HiRomImage& cartridge, std::string_view aimed) {
    const auto recordsRow =
        std::find(kIntakeRows.begin() + kOneRecordRow, kIntakeRows.begin() + kWrappingRow, aimed);
    const int recordsAimed = recordsRow == kIntakeRows.begin() + kWrappingRow
                                 ? 0
                                 : static_cast<int>(recordsRow - (kIntakeRows.begin() + kOneRecordRow)) + 1;
    const bool wrapping = aimed == kIntakeRows[kWrappingRow];
    const int fewest = wrapping ? 2 : std::max(recordsAimed, 1);
    while (true) {
        LoopStep step = drawLoopStep(rng, text, sprites, noDanceBackground, cartridge);
        battle::BattleState& state = step.state;
        std::vector<battle::BattlerSlot> members = seatedAndStanding(state);
        if (static_cast<int>(members.size()) < fewest) {
            continue;
        }
        std::shuffle(members.begin(), members.end(), rng);
        const int most = static_cast<int>(std::min<std::size_t>(members.size(), cartridge::cells::kPlayerRecordCount));
        const int wanted = recordsAimed > 0 ? recordsAimed : fewest + upTo(rng, most - fewest);
        const std::optional<BattleCommandId> aimedCommand = commandForRow(rng, aimed);
        for (const battle::BattlerSlot member : members) {
            if (static_cast<int>(state.chosenActions.size()) == wanted) {
                break;
            }
            if (aimedCommand) {
                state.at(member).commands[static_cast<std::size_t>(upTo(rng, 3))] =
                    battle::MenuCommand{.command = *aimedCommand,
                                        .usable = true,
                                        .targeting = battleCommandProperties(*aimedCommand).targeting};
            }
            const std::optional<battle::PlayerAction> record = drawPlayerRecord(rng, state, member);
            if (!record) {
                continue;
            }
            battle::Battler& battler = state.at(member);
            battler.inBattleMenu = true;
            if (aimed == kIntakeRows[kMuddledRow] || oneIn(rng, 4)) {
                battler.status.set(oneIn(rng, 2) ? StatusId::CONFUSE : StatusId::ZOMBIE);
            }
            state.chosenActions.push_back(*record);
        }
        if (state.chosenActions.empty()) {
            continue;
        }
        if (aimed == kIntakeRows[kEndPlaysRow] || oneIn(rng, 8)) {
            state.ending = battle::BattleEnding{};
            state.menusDisabled = true;
        }
        const int lastPlace = static_cast<int>(cartridge::cells::kPlayerRecordCount) - 1;
        const auto place = static_cast<std::uint32_t>(wrapping ? lastPlace : upTo(rng, lastPlace));
        const auto next = static_cast<std::uint8_t>(place * cartridge::cells::kPlayerRecordSize);
        const auto loopsX = static_cast<std::uint8_t>(rng());
        const auto loopsY = static_cast<std::uint8_t>(rng());
        return IntakeCase{.step = std::move(step), .recordsNext = next, .loopsX = loopsX, .loopsY = loopsY};
    }
}

// One aim case, aimed at the row `aimed` (none when empty): the actor a party member or a monster for their
// rows; a command past the menu's for its row and one of the menu's for every row after it; the wait unset,
// or near its longest, for theirs; targets given or left for the aim; a battler away, kept in reach or left
// out.
AimCase drawAimOnce(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                    BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge, std::string_view aimed) {
    const auto at = [&](AimRow row) { return aimed == kAimRows[row]; };
    const bool aMenuCommand = !aimed.empty() && !at(kMemberCommandRow) && !at(kMonsterCommandRow) && !at(kPastTheMenuRow);
    while (true) {
        LoopStep step = drawLoopStep(rng, text, sprites, noDanceBackground, cartridge);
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
        if (at(kMemberCommandRow) || at(kMonsterCommandRow)) {
            const bool monster = at(kMonsterCommandRow);
            std::erase_if(actors, [&](battle::BattlerSlot slot) { return slot.isMonster() != monster; });
        }
        if (actors.empty()) {
            continue;
        }
        AimCase c;
        c.actor = actors[rng() % actors.size()];
        const bool pastTheMenu = at(kPastTheMenuRow) || (!aMenuCommand && oneIn(rng, 16));
        const auto command = pastTheMenu ? kMenuCommands + upTo(rng, kLastCommandByte - kMenuCommands)
                                         : upTo(rng, kMenuCommands - 1);
        const auto attack = static_cast<AttackId>(upTo(rng, kLastCommandByte));
        const bool targetsLeft = leavesTheTargets(aimed) || (!at(kTargetsGivenRow) && oneIn(rng, 2));
        c.command = battle::CommandAction{.command = static_cast<BattleCommandId>(command),
                                          .attack = attack,
                                          .targets = targetsLeft ? battle::BattlerSet{} : drawRecordTargets(rng, state)};
        battle::Battler& actor = state.at(c.actor);
        if (at(kWaitFromUnsetRow) || (!at(kWaitToTheLongestRow) && oneIn(rng, 8))) {
            actor.advanceWait.reset();
        } else if (at(kWaitToTheLongestRow) || oneIn(rng, 4)) {
            actor.advanceWait = static_cast<std::uint8_t>(kNearTheLongestWait + upTo(rng, kLongestWait - kNearTheLongestWait));
        } else {
            actor.advanceWait = static_cast<std::uint8_t>(upTo(rng, kLongestWait));
        }
        const bool someoneAway = at(kAwayKeptRow) || at(kAwayLeftOutRow);
        if ((someoneAway || oneIn(rng, 2)) && !present.empty()) {
            // One battler away, or every battler present on its side, so the aim's choice hangs on them.
            const battle::BattlerSlot away = present[rng() % present.size()];
            const bool wholeSide = oneIn(rng, 2);
            for (const battle::BattlerSlot slot : present) {
                if (slot == away || (wholeSide && slot.isCharacter() == away.isCharacter())) {
                    state.awayFromTheField.add(slot);
                }
            }
        }
        state.awayFromTheFieldUnreachable = at(kAwayLeftOutRow) || (!at(kAwayKeptRow) && oneIn(rng, 2));
        c.step = std::move(step);
        return c;
    }
}

}  // namespace

IntakeCase drawIntakeCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                          BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    return drawIntakeOnce(rng, text, sprites, noDanceBackground, cartridge, {});
}

AimedIntakeCase drawAimedIntakeCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                    BattleBackgroundId noDanceBackground,
                                    const assets::HiRomImage& cartridge, std::string_view row) {
    AimedIntakeCase drawn;
    drawn.row = row;
    for (int tried = 0; tried < kAimTries; ++tried) {
        drawn.c = drawIntakeOnce(rng, text, sprites, noDanceBackground, cartridge, row);
        const std::vector<std::string_view> reached = intakeReached(drawn.c);
        if (std::find(reached.begin(), reached.end(), row) != reached.end()) {
            drawn.reached = true;
            return drawn;
        }
    }
    return drawn;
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

std::span<const std::string_view> intakeReachRows() { return kIntakeRows; }

std::vector<std::string_view> intakeReached(const IntakeCase& c) {
    const battle::BattleState& state = c.step.state;
    std::vector<std::string_view> reached;
    const std::size_t records = state.chosenActions.size();
    reached.push_back(kIntakeRows[records - 1]);
    if (c.recordsNext / cartridge::cells::kPlayerRecordSize + records > cartridge::cells::kPlayerRecordCount) {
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
                } else if (attack < kUncheckedBlitzFrom) {
                    reached.emplace_back("a Blitz count past the eight");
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
                    BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    return drawAimOnce(rng, text, sprites, noDanceBackground, cartridge, {});
}

AimedAimCase drawAimedAimCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                              BattleBackgroundId noDanceBackground,
                              const assets::HiRomImage& cartridge, std::string_view row) {
    AimedAimCase drawn;
    drawn.row = row;
    for (int tried = 0; tried < kAimTries; ++tried) {
        drawn.c = drawAimOnce(rng, text, sprites, noDanceBackground, cartridge, row);
        const std::vector<std::string_view> reached = aimReached(drawn.c);
        if (std::find(reached.begin(), reached.end(), row) != reached.end()) {
            drawn.reached = true;
            return drawn;
        }
    }
    return drawn;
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
