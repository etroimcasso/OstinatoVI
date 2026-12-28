// The command cases, their port side and their reach table.

#include "scenarios/battle/commands.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "battle/actions.h"
#include "battle/attack.h"
#include "battle/battle_hooks.h"
#include "battle/battle_rng.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/command_executor.h"
#include "battle/commands.h"
#include "battle/links.h"
#include "battle/party_setup.h"
#include "data/ai_scripts.h"
#include "data/battle_commands.h"
#include "data/battle_tables.h"
#include "data/dance_properties.h"
#include "data/monster_attacks.h"
#include "data/monster_sprites.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_flags.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/dance_id.h"
#include "ostinato/esper_id.h"
#include "ostinato/item_effects.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"
#include "ostinato/status_id.h"

#include "cartridge/cells/battle/state.h"
#include "scenarios/battle/records.h"
#include "scenarios/common/draws.h"
#include "scenarios/common/report_text.h"

namespace ostinato::trace {

using namespace detail;

namespace {

using Id = BattleCommandId;

// An attack byte of any value but the one that means none.
constexpr int kLastAttackByte = 0xFE;
// The first attack of each run a command counts from, and the last of each run.
constexpr int kFirstSpell = 0x00;
constexpr int kLastSpell = 0x35;
constexpr int kFirstEsper = 0x36;
constexpr int kLastEsper = 0x50;
constexpr int kFirstBushido = 0x55;
constexpr int kFirstBlitz = 0x5D;
constexpr int kFirstMagitek = 0x83;
constexpr int kFirstLore = 0x8B;
constexpr int kLastLore = 0xA2;
// Eight techniques of Blitz, Bushido and Magitek; eight slot outcomes, dances and rage choices of two.
constexpr int kEight = 8;
constexpr int kDanceSteps = 4;
// A Blitz the party has not learned reaches its body as the plain attack, its count past the last attack
// (FixPlayerAttack :12749-12774).
constexpr AttackId kBlitzNotKnown = static_cast<AttackId>(0xEE);
// A monster the rage table holds: the first 255 (RandRage :961-993 reads MonsterRage by the byte).
constexpr int kLastRage = 0xFE;
// The spears that double a Jump's damage, Mithril Pike to Imp Halberd (SpearEffect :3279-3286).
ItemId anySpear(std::mt19937& rng) {
    const auto first = static_cast<int>(ItemId::MITHRIL_PIKE);
    return static_cast<ItemId>(first + upTo(rng, static_cast<int>(ItemId::IMP_HALBERD) - first));
}

// The commands a monster's attack is made as (GetCmdForAI :5006-5032) among the attacks the monsters'
// scripts list: spells, lores, and Fight for the plain hit and the special attack ($EE and $EF). The Bushido
// and Magitek attacks a script lists are in the scripts a scripted battle gives a party member, and no script
// lists a Summon, Tools or Shock attack.
constexpr std::array<Id, 3> kMonsterAttackCommands{{Id::MAGIC, Id::LORE, Id::FIGHT}};
// The commands the monsters' scripts name outright (the script's command step, AICmd_f4 :4413-4416, which
// leaves the attack 0): Steal, Capture, GP Rain and Jump, and no other.
constexpr std::array<Id, 4> kMonsterNamedCommands{{Id::STEAL, Id::CAPTURE, Id::GP_RAIN, Id::JUMP}};

// A monster's special attack, as its script names it.
constexpr AttackId kSpecialAttack = static_cast<AttackId>(0xEF);

// Fight's desperation attack: its conditions (Cmd_00 :3399-3419) and the statuses that bar it — Image and
// Muddled in the second status byte, Zombie and Clear in the first.
constexpr std::array<StatusId, 4> kDesperationBars{{StatusId::IMAGE, StatusId::CONFUSE, StatusId::ZOMBIE,
                                                    StatusId::INVISIBLE}};
// The bits of the random draw that must be clear for it (:3414-3416).
constexpr std::uint8_t kDesperationDrawBits = 0x0F;

AttackId attackAt(int byte) {
    return static_cast<AttackId>(byte);
}

AttackId anyIn(std::mt19937& rng, int first, int last) {
    return attackAt(first + upTo(rng, last - first));
}

template <typename T>
const T& pick(std::mt19937& rng, const std::vector<T>& from) {
    return from[rng() % from.size()];
}

bool standing(const battle::Battler& battler) {
    return battler.present && !battler.status.has(StatusId::DEAD);
}

std::vector<battle::BattlerSlot> seatedAndStanding(const battle::BattleState& state) {
    std::vector<battle::BattlerSlot> members;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        if (state.at(slot).actor && standing(state.at(slot))) {
            members.push_back(slot);
        }
    }
    return members;
}

std::vector<battle::BattlerSlot> monstersStanding(const battle::BattleState& state) {
    std::vector<battle::BattlerSlot> monsters;
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::monster(position);
        if (standing(state.at(slot))) {
            monsters.push_back(slot);
        }
    }
    return monsters;
}

// Every attack a battler's script names, in either of its parts.
std::vector<AttackId> scriptAttacks(const battle::Battler& battler) {
    std::vector<AttackId> attacks;
    for (const std::span<const AiStep> part : {battler.turnScript, battler.counterScript}) {
        for (const AiStep& step : part) {
            if (const auto* one = step.as<ai::Attack>()) {
                attacks.push_back(one->attack);
            } else if (const auto* choice = step.as<ai::AttackOneOf>()) {
                for (const std::optional<AttackId>& attack : choice->choices) {
                    if (attack) {
                        attacks.push_back(*attack);
                    }
                }
            }
        }
    }
    return attacks;
}

template <std::size_t N>
bool among(const std::array<Id, N>& commands, Id command) {
    return std::find(commands.begin(), commands.end(), command) != commands.end();
}

bool isMonsterCommand(Id command) {
    return among(kMonsterAttackCommands, command) || among(kMonsterNamedCommands, command);
}

bool impMayUse(Id command) {
    return command != battle::kRouletteCommand &&
           battleCommandProperties(command).flags.has(BattleCommandFlags::IMP);
}

bool paysMp(Id command) {
    return command == Id::MAGIC || command == Id::X_MAGIC || command == Id::LORE || command == Id::SUMMON;
}

// --- the reach table's rows, and an aimed case's choices ---------------------------------------------

// One row per command, in id order, then the branches the bodies take.
constexpr std::array<std::string_view, 71> kCommandRows{{
    "Fight",
    "Item",
    "Magic",
    "Morph",
    "Revert",
    "Steal",
    "Capture",
    "Bushido",
    "Throw",
    "Tools",
    "Blitz",
    "Runic",
    "Lore",
    "Sketch",
    "Control",
    "Slot",
    "Rage",
    "Leap",
    "Mimic",
    "Dance",
    "Row",
    "Def",
    "Jump",
    "X-Magic",
    "GP Rain",
    "Summon",
    "Health",
    "Shock",
    "Possess",
    "Magitek",
    "the command $1E",
    "MP not met",
    "Terra's scene",
    "a Joker Doom",
    "a reel's esper",
    "Lagomorph",
    "another reel",
    "a dancer with no dance of its own",
    "a dance on its own field",
    "a dance of none with no last dance",
    "a Blitz not known",
    "Retort readied",
    "Retort answered",
    "another Bushido technique",
    "a jump with a spear",
    "a jump with a Dragon Horn",
    "a rage named",
    "a rage taken from the last rager",
    "a rage no one has chosen",
    "a monster held by Control",
    "Palidor's Sonic Dive",
    "a desperation attack",
    "a desperation attack's draw lost",
    "a desperation attack already used",
    "Umaro's plain hit",
    "Umaro's tackle",
    "Umaro's Storm",
    "Umaro's throw",
    "Revert while morphed",
    "Revert with no Morph",
    "targets aimed by the body",
    "an Imp actor",
    "a monster's Fight",
    "a monster's special attack",
    "a monster's Magic",
    "a monster's Lore",
    "a monster's Steal",
    "a monster's Capture",
    "a monster's GP Rain",
    "a monster's Jump",
    "a party member's command",
}};

std::string_view commandRow(Id command) {
    const auto id = static_cast<std::size_t>(command);
    return id < kCommandsWithABody.size() ? kCommandRows[id] : std::string_view{};
}

std::string_view monsterRow(Id command) {
    switch (command) {
        case Id::FIGHT: return "a monster's Fight";
        case Id::MAGIC: return "a monster's Magic";
        case Id::LORE: return "a monster's Lore";
        case Id::STEAL: return "a monster's Steal";
        case Id::CAPTURE: return "a monster's Capture";
        case Id::GP_RAIN: return "a monster's GP Rain";
        case Id::JUMP: return "a monster's Jump";
        default: return {};
    }
}

// Whether a case is aimed at the row `name`. A name that is no row of the table is a mistake in this file.
bool is(std::string_view aimed, std::string_view name) {
    if (std::find(kCommandRows.begin(), kCommandRows.end(), name) == kCommandRows.end()) {
        throw std::logic_error{"no reach row is named " + std::string{name}};
    }
    return aimed == name;
}

// A choice the unaimed case makes one case in `n`: an aimed case makes it when `yes` and refuses it when `no`.
bool chance(std::mt19937& rng, unsigned n, bool yes, bool no = false) {
    if (yes) {
        return true;
    }
    if (no) {
        return false;
    }
    return oneIn(rng, n);
}

// The command rows, one per id.
bool isCommandRow(std::string_view aimed) {
    return std::find(kCommandRows.begin(), kCommandRows.begin() + kCommandsWithABody.size(), aimed) !=
           kCommandRows.begin() + kCommandsWithABody.size();
}

bool isMonsterRow(std::string_view aimed) {
    constexpr std::array<Id, 7> kMonsterCommands{
        {Id::FIGHT, Id::MAGIC, Id::LORE, Id::STEAL, Id::CAPTURE, Id::GP_RAIN, Id::JUMP}};
    return is(aimed, "a monster's special attack") ||
           std::any_of(kMonsterCommands.begin(), kMonsterCommands.end(),
                       [&](Id command) { return !aimed.empty() && monsterRow(command) == aimed; });
}

bool isUmaroRow(std::string_view aimed) {
    return is(aimed, "Umaro's plain hit") || is(aimed, "Umaro's tackle") || is(aimed, "Umaro's Storm") ||
           is(aimed, "Umaro's throw");
}

bool isDesperationRow(std::string_view aimed) {
    return is(aimed, "a desperation attack") || is(aimed, "a desperation attack's draw lost") ||
           is(aimed, "a desperation attack already used");
}

// A row any command's case can reach, made by a party member or a monster alike.
bool isAnyCommandsRow(std::string_view aimed) {
    return aimed.empty() || isCommandRow(aimed) || is(aimed, "MP not met") || is(aimed, "targets aimed by the body");
}

// A row only a party member's case reaches.
bool isMemberRow(std::string_view aimed) {
    return !isAnyCommandsRow(aimed) && !isMonsterRow(aimed);
}

// The branch rows one command's body takes, with the command.
constexpr std::array<std::pair<std::string_view, Id>, 20> kBranchCommands{{
    {"a Joker Doom", Id::SLOT},
    {"a reel's esper", Id::SLOT},
    {"Lagomorph", Id::SLOT},
    {"another reel", Id::SLOT},
    {"a dancer with no dance of its own", Id::DANCE},
    {"a dance on its own field", Id::DANCE},
    {"a dance of none with no last dance", Id::DANCE},
    {"a Blitz not known", Id::BLITZ},
    {"Retort readied", Id::BUSHIDO},
    {"Retort answered", Id::BUSHIDO},
    {"another Bushido technique", Id::BUSHIDO},
    {"a jump with a spear", Id::JUMP},
    {"a jump with a Dragon Horn", Id::JUMP},
    {"a rage named", Id::RAGE},
    {"a rage taken from the last rager", Id::RAGE},
    {"a rage no one has chosen", Id::RAGE},
    {"a monster held by Control", Id::CONTROL},
    {"Palidor's Sonic Dive", Id::SUMMON},
    {"Revert while morphed", Id::REVERT},
    {"Revert with no Morph", Id::REVERT},
}};

// Whether a case aimed at `aimed` may hold `command`.
bool mayHold(std::string_view aimed, Id command) {
    if (aimed.empty() || is(aimed, "targets aimed by the body") || is(aimed, "a party member's command")) {
        return true;
    }
    if (isCommandRow(aimed)) {
        return commandRow(command) == aimed;
    }
    if (is(aimed, "MP not met")) {
        return paysMp(command);
    }
    if (is(aimed, "an Imp actor")) {
        return impMayUse(command);
    }
    if (is(aimed, "Terra's scene")) {
        return command == Id::MAGIC || command == Id::X_MAGIC;
    }
    if (is(aimed, "a monster's special attack")) {
        return command == Id::FIGHT;
    }
    if (isMonsterRow(aimed)) {
        return monsterRow(command) == aimed;
    }
    if (isUmaroRow(aimed)) {
        return command == Id::FIGHT || command == Id::CAPTURE;
    }
    if (isDesperationRow(aimed)) {
        return command == Id::FIGHT;
    }
    for (const auto& [row, holder] : kBranchCommands) {
        if (is(aimed, row)) {
            return command == holder;
        }
    }
    return false;
}

// The spells or lores in a member's list.
template <std::size_t N>
std::vector<AttackId> listed(const std::array<std::optional<battle::SpellListEntry>, N>& entries) {
    std::vector<AttackId> spells;
    for (const std::optional<battle::SpellListEntry>& entry : entries) {
        if (entry) {
            spells.push_back(entry->spell);
        }
    }
    return spells;
}

// A party member's command given what its body reads, or nothing when the step cannot hold it (no item the
// command may use); for a case aimed at `aimed`, the choices its row names made its way.
std::optional<AttackId> memberAttack(std::mt19937& rng, battle::BattleState& state, battle::BattlerSlot slot, Id command,
                                     std::string_view aimed) {
    battle::Battler& member = state.at(slot);
    switch (command) {
        case Id::MAGIC:
        case Id::X_MAGIC: {
            const std::vector<AttackId> spells = listed(member.spells.magic);
            return spells.empty() ? anyIn(rng, kFirstSpell, kLastSpell) : pick(rng, spells);
        }
        case Id::LORE:
        case battle::kRouletteCommand: {
            const std::vector<AttackId> lores = listed(member.spells.lores);
            return lores.empty() ? anyIn(rng, kFirstLore, kLastLore) : pick(rng, lores);
        }
        case Id::MAGITEK: return anyIn(rng, kFirstMagitek, kFirstMagitek + kEight - 1);
        case Id::SUMMON:
            // Palidor one case in eight: its Sonic Dive ends the caster's turn (AttackerEffect_13 :10763-10766).
            if (chance(rng, 8, is(aimed, "Palidor's Sonic Dive"))) {
                return AttackId::PALIDOR;
            }
            if (member.spells.esper) {
                return attackAt(kFirstEsper + static_cast<int>(*member.spells.esper) - static_cast<int>(EsperId::RAMUH));
            }
            return anyIn(rng, kFirstEsper, kLastEsper);
        case Id::SLOT: {
            const AttackId spell = kSlotOutcomes[static_cast<std::size_t>(upTo(rng, kEight - 1))].attack;
            return spell == AttackId::NONE ? anyIn(rng, kFirstEsper, kLastEsper) : spell;
        }
        case Id::ITEM:
        case Id::THROW:
        case Id::TOOLS: {
            std::vector<ItemId> items;
            for (const battle::BattleItem& item : state.inventory.items) {
                const auto id = static_cast<std::uint8_t>(item.item);
                const bool tool = id >= cartridge::cells::kFirstToolItem && id - cartridge::cells::kFirstToolItem < cartridge::cells::kToolCount;
                if (item.item != ItemId::EMPTY && (command == Id::TOOLS) == tool) {
                    items.push_back(item.item);
                }
            }
            if (items.empty()) {
                return std::nullopt;
            }
            const ItemId item = pick(rng, items);
            // The intake puts an Item's or a Throw's item in the member's hand (FixPlayerAttack :12705-12711).
            if (command != Id::TOOLS) {
                member.itemInHand = item;
            }
            return static_cast<AttackId>(item);
        }
        case Id::DANCE: {
            // A dance of none with no last dance one Dance in eight: a member who has never danced, mimicking
            // a Dance while the last dance is none, carries none into the body (Cmd_13 :3713-3716), with the
            // step attack of the record it copied.
            if (chance(rng, 8, is(aimed, "a dance of none with no last dance"), is(aimed, "a dance on its own field"))) {
                member.dance.reset();
                state.lastDance.reset();
                const auto copied = static_cast<DanceId>(upTo(rng, kEight - 1));
                return getDanceProperties(copied).attacks[static_cast<std::size_t>(upTo(rng, kDanceSteps - 1))];
            }
            if (chance(rng, 2, false, is(aimed, "a dancer with no dance of its own"))) {
                member.dance = static_cast<DanceId>(upTo(rng, kEight - 1));
            } else {
                // A dancer with no dance of its own dances the last one chosen (Cmd_13 :3713-3716).
                member.dance.reset();
                state.lastDance = static_cast<DanceId>(upTo(rng, kEight - 1));
            }
            const DanceId danced = member.dance ? *member.dance : *state.lastDance;
            return getDanceProperties(danced).attacks[static_cast<std::size_t>(upTo(rng, kDanceSteps - 1))];
        }
        case Id::BLITZ:
            return chance(rng, 4, is(aimed, "a Blitz not known")) ? kBlitzNotKnown
                                                                  : anyIn(rng, kFirstBlitz, kFirstBlitz + kEight - 1);
        case Id::BUSHIDO: {
            // Retort one case in four, readied or answered as the trigger stands (Cmd_07 :3908-3922).
            member.triggers.retort = chance(rng, 2, is(aimed, "Retort answered"), is(aimed, "Retort readied"));
            const bool retort = chance(rng, 4, is(aimed, "Retort readied") || is(aimed, "Retort answered"),
                                       is(aimed, "another Bushido technique"));
            return retort ? AttackId::RETORT : anyIn(rng, kFirstBushido, kFirstBushido + kEight - 1);
        }
        case Id::JUMP:
            if (chance(rng, 4, is(aimed, "a jump with a spear"))) {
                (oneIn(rng, 2) ? member.weaponHand : member.shieldHand).item = anySpear(rng);
            }
            if (chance(rng, 4, is(aimed, "a jump with a Dragon Horn"))) {
                member.relicEffects2.set(RelicEffect2::CONTINUOUS_JUMP);
            }
            return attackAt(upTo(rng, kLastAttackByte));
        case Id::RAGE: {
            const bool noOne = is(aimed, "a rage no one has chosen");
            if (chance(rng, 3, is(aimed, "a rage named"), is(aimed, "a rage taken from the last rager") || noOne)) {
                member.fightsAs = static_cast<MonsterId>(upTo(rng, kLastRage));
            } else if (chance(rng, 2, is(aimed, "a rage taken from the last rager"), noOne)) {
                // A rager with no monster of its own takes the last rager's byte (Cmd_10 :3335-3345).
                member.fightsAs.reset();
                const std::vector<battle::BattlerSlot> members = seatedAndStanding(state);
                const battle::BattlerSlot last = pick(rng, members);
                if (last == slot) {
                    return std::nullopt;
                }
                state.at(last).fightsAs = static_cast<MonsterId>(upTo(rng, kLastRage));
                state.lastRager = last;
            } else {
                // A rage no one has chosen: no last rager, so the copy is slot 0's byte, and slot 0 has none — $FF,
                // raged as monster 255 (Cmd_10 :3335-3345, SetRage :1001-1013).
                member.fightsAs.reset();
                state.lastRager.reset();
                state.at(battle::BattlerSlot::character(0)).fightsAs.reset();
            }
            // The monster whose attacks the action holds: the rager's byte, else the one it copies.
            const battle::Battler& copied = state.at(state.lastRager.value_or(battle::BattlerSlot::character(0)));
            const std::uint8_t own = battle::rageNumber(member.fightsAs);
            const MonsterId rage{own != battle::kNoRage ? own : battle::rageNumber(copied.fightsAs)};
            return getMonsterRage(rage).attacks[static_cast<std::size_t>(upTo(rng, 1))];
        }
        case Id::CONTROL: {
            const std::vector<battle::BattlerSlot> monsters = monstersStanding(state);
            if (monsters.empty() || chance(rng, 2, false, is(aimed, "a monster held by Control"))) {
                return attackAt(upTo(rng, kLastAttackByte));
            }
            // A party member holding a monster has it make one of the monster's control attacks (Cmd_0e
            // :4100-4106).
            const battle::BattlerSlot held = pick(rng, monsters);
            battle::Battler& monster = state.at(held);
            if (!monster.monster || monster.controlledBy) {
                return std::nullopt;
            }
            // As Control's hold leaves them (TargetEffect_53 :9489-9506): the link both ways, the control
            // menu used and filled, and the controller chanting.
            member.status.set(StatusId::CHANT);
            member.controlling = held;
            member.triggers.usesControlMenu = true;
            monster.controlledBy = slot;
            battle::controlMenu(state, slot, held);
            std::vector<AttackId> attacks;
            for (const AttackId attack : getMonsterControl(*monster.monster).attacks) {
                if (attack != AttackId::NONE) {
                    attacks.push_back(attack);
                }
            }
            return attacks.empty() ? attackAt(upTo(rng, kLastAttackByte)) : pick(rng, attacks);
        }
        default: return attackAt(upTo(rng, kLastAttackByte));
    }
}

// A command a monster present makes: with an attack its script names, or nothing when no monster's script
// names an attack made as `command`; or, for a command the scripts name outright, any monster standing with
// attack 0.
std::optional<battle::BattlerSlot> monsterFor(std::mt19937& rng, const battle::BattleState& state, Id command,
                                              AttackId& attack) {
    if (among(kMonsterNamedCommands, command)) {
        const std::vector<battle::BattlerSlot> monsters = monstersStanding(state);
        if (monsters.empty()) {
            return std::nullopt;
        }
        attack = AttackId{};
        return pick(rng, monsters);
    }
    std::vector<std::pair<battle::BattlerSlot, AttackId>> made;
    for (const battle::BattlerSlot slot : monstersStanding(state)) {
        for (const AttackId candidate : scriptAttacks(state.at(slot))) {
            if (battle::commandForAttack(candidate) == command) {
                made.emplace_back(slot, candidate);
            }
        }
    }
    if (made.empty()) {
        return std::nullopt;
    }
    const auto& chosen = made[rng() % made.size()];
    attack = chosen.second;
    return chosen.first;
}

battle::BattlerSet sketchTargets(std::mt19937& rng, const battle::BattleState& state, std::string_view aimed) {
    const std::vector<battle::BattlerSlot> monsters = monstersStanding(state);
    if (monsters.empty() || chance(rng, 8, is(aimed, "targets aimed by the body"))) {
        return {};
    }
    return battle::BattlerSet::of(pick(rng, monsters));
}

// What the next random draw returns from `position`.
std::uint8_t nextDraw(std::uint8_t position) {
    return battle::kRngTableEntries[static_cast<std::uint8_t>(position + 1)];
}

// The random numbers' position set, from one drawn and on, to the first whose next draw `wanted` accepts.
template <typename Wanted>
void aimTheDraw(std::mt19937& rng, battle::BattleState& state, Wanted wanted) {
    const auto first = static_cast<std::uint8_t>(byte(rng));
    for (int step = 0; step < 256; ++step) {
        const auto position = static_cast<std::uint8_t>(first + step);
        if (wanted(nextDraw(position))) {
            state.rng = battle::BattleRng{position};
            return;
        }
    }
}

bool desperationConditionsMet(const battle::BattleState& state, battle::BattlerSlot slot,
                              const battle::BattlerSet& targets) {
    const battle::Battler& member = state.at(slot);
    return slot.isCharacter() && state.turnCounter >= battle::kTimeUpdatesBeforeDesperation &&
           member.status.has(StatusId::NEAR_FATAL) &&
           std::none_of(kDesperationBars.begin(), kDesperationBars.end(),
                        [&](StatusId bar) { return member.status.has(bar); }) &&
           !targets.monstersOnly().empty();
}

// The desperation attack's conditions met for the member's Fight (Cmd_00 :3399-3413): late enough in the
// battle, Near Fatal with none of its bars, a monster among the targets; then the attack already used one
// case in three, or the draw aimed to succeed or to fail.
void meetTheDesperationConditions(std::mt19937& rng, CommandCase& c, std::string_view aimed) {
    battle::BattleState& state = c.step.state;
    battle::Battler& member = state.at(c.actor);
    state.turnCounter = static_cast<std::uint16_t>(battle::kTimeUpdatesBeforeDesperation + upTo(rng, 0xFF));
    member.status.set(StatusId::NEAR_FATAL);
    for (const StatusId bar : kDesperationBars) {
        member.status.clear(bar);
    }
    if (c.command.targets.monstersOnly().empty()) {
        c.command.targets = battle::BattlerSet::of(pick(rng, monstersStanding(state)));
    }
    if (chance(rng, 3, is(aimed, "a desperation attack already used"),
               is(aimed, "a desperation attack") || is(aimed, "a desperation attack's draw lost"))) {
        state.desperationUsed.add(c.actor);
        return;
    }
    state.desperationUsed.remove(c.actor);
    const bool succeeds = chance(rng, 2, is(aimed, "a desperation attack"), is(aimed, "a desperation attack's draw lost"));
    aimTheDraw(rng, state, [&](std::uint8_t draw) { return ((draw & kDesperationDrawBits) == 0) == succeeds; });
}

// The member in `slot` given what it wears: its relics written into its record, and its equipment worked
// out again from the record as the battle's start works it out (UpdateEquip :2289, UpdateEquipBattle
// :6733), so the relic effects the attack frame reads are those of the relics worn. A member with no
// record is passed over, as the equipment refresh passes it (UpdateCharProp :5597-5631 reads the record).
void wearWhatItHolds(battle::BattleState& state, battle::BattlerSlot slot) {
    battle::Battler& member = state.at(slot);
    if (!member.record) {
        return;
    }
    game::CharacterRecord& record = state.party.characters[*member.record];
    record.relic1 = member.relics[0];
    record.relic2 = member.relics[1];
    battle::applyDerivedStats(state, slot, battle::deriveEquipment(record));
}

// Umaro in the member's seat, taking an attack drawn among his four: the relic it needs worn — a Rage Ring
// for his throw, a Blizzard Orb for his Storm — and the other one case in two, in either relic slot, the
// member's equipment worked out again for them; then the random numbers' position set so that he takes it.
// A case aimed at one of Umaro's rows takes that attack when it is offered.
void seatUmaro(std::mt19937& rng, CommandCase& c, std::string_view aimed) {
    battle::BattleState& state = c.step.state;
    battle::Battler& umaro = state.at(c.actor);
    umaro.actor = CharacterPropId::UMARO;
    battle::BattlerSet others = state.alive.charactersOnly();
    others.remove(c.actor);
    std::vector<UmaroAttackTaken> offered{UmaroAttackTaken::Fight, UmaroAttackTaken::Tackle, UmaroAttackTaken::Storm};
    if (!others.empty()) {
        offered.push_back(UmaroAttackTaken::Throw);
    }
    std::optional<UmaroAttackTaken> aimedAt;
    if (is(aimed, "Umaro's plain hit")) {
        aimedAt = UmaroAttackTaken::Fight;
    } else if (is(aimed, "Umaro's tackle")) {
        aimedAt = UmaroAttackTaken::Tackle;
    } else if (is(aimed, "Umaro's Storm")) {
        aimedAt = UmaroAttackTaken::Storm;
    } else if (is(aimed, "Umaro's throw")) {
        aimedAt = UmaroAttackTaken::Throw;
    }
    const bool aimedAtOneOffered = aimedAt && std::find(offered.begin(), offered.end(), *aimedAt) != offered.end();
    const UmaroAttackTaken wanted = aimedAtOneOffered ? *aimedAt : pick(rng, offered);
    umaro.relics = {wanted == UmaroAttackTaken::Throw || oneIn(rng, 2) ? ItemId::RAGE_RING : ItemId::EMPTY,
                    wanted == UmaroAttackTaken::Storm || oneIn(rng, 2) ? ItemId::BLIZZARD_ORB : ItemId::EMPTY};
    if (oneIn(rng, 2)) {
        std::swap(umaro.relics[0], umaro.relics[1]);
    }
    wearWhatItHolds(state, c.actor);
    const auto first = static_cast<std::uint8_t>(byte(rng));
    for (int step = 0; step < 256; ++step) {
        state.rng = battle::BattleRng{static_cast<std::uint8_t>(first + step)};
        if (umaroAttackTaken(portCommand(c).script) == wanted) {
            return;
        }
    }
}

// The branches of the plain hit and the self commands, laid once the case's command is whole.
void layTheBranches(std::mt19937& rng, CommandCase& c, std::string_view aimed) {
    if (c.actor.isMonster()) {
        return;
    }
    battle::BattleState& state = c.step.state;
    battle::Battler& member = state.at(c.actor);
    switch (c.command.command) {
        case Id::FIGHT:
            if (chance(rng, 4, isUmaroRow(aimed), isDesperationRow(aimed))) {
                seatUmaro(rng, c, aimed);
            } else if (member.actor != CharacterPropId::UMARO && !chance(rng, 4, false, isDesperationRow(aimed)) &&
                       !monstersStanding(state).empty()) {
                meetTheDesperationConditions(rng, c, aimed);
            }
            break;
        case Id::CAPTURE:
            if (chance(rng, 2, isUmaroRow(aimed))) {
                seatUmaro(rng, c, aimed);
            }
            break;
        case Id::REVERT:
            // A morph under way, as UpdateMorph leaves a member it has morphed (:1679-1756).
            if (chance(rng, 2, is(aimed, "Revert while morphed"), is(aimed, "Revert with no Morph"))) {
                member.status.set(StatusId::MORPH);
                state.morphedBattler = c.actor;
                state.morphCounter = static_cast<std::uint16_t>(rng());
                state.morphCounterSpeed = static_cast<std::uint16_t>(rng());
            }
            break;
        default: break;
    }
}

// One case drawn over `step` as drawCommandCase() draws one: its command one of `commands` (when `aimed` is
// empty) or of `held`, the ones the row `aimed` can hold, with every choice the row names made its way; made by
// `memberActor` when given, else by a party member seated and standing or a monster. Nothing when the step
// offers no actor or nothing to make the command with.
std::optional<CommandCase> drawOver(std::mt19937& rng, LoopStep& step, std::span<const BattleCommandId> commands,
                                    const std::vector<Id>& held, std::string_view aimed,
                                    std::optional<battle::BattlerSlot> memberActor) {
    battle::BattleState& state = step.state;
    const Id command = aimed.empty() ? commands[rng() % commands.size()] : pick(rng, held);
    CommandCase c;
    c.command.command = command;
    std::optional<AttackId> attack;
    if (!memberActor && isMonsterCommand(command) && chance(rng, 3, isMonsterRow(aimed), isMemberRow(aimed))) {
        AttackId made{};
        if (const std::optional<battle::BattlerSlot> monster = monsterFor(rng, state, command, made)) {
            c.actor = *monster;
            attack = made;
        }
    }
    if (!attack) {
        if (memberActor) {
            c.actor = *memberActor;
        } else {
            const std::vector<battle::BattlerSlot> members = seatedAndStanding(state);
            if (members.empty()) {
                return std::nullopt;
            }
            c.actor = pick(rng, members);
        }
        battle::Battler& member = state.at(c.actor);
        if (command != battle::kRouletteCommand) {
            battle::MenuCommand& row = member.commands[static_cast<std::size_t>(upTo(rng, 3))];
            row = battle::MenuCommand{.command = command,
                                      .usable = true,
                                      .targeting = battleCommandProperties(command).targeting};
        }
        if (impMayUse(command) && chance(rng, 16, is(aimed, "an Imp actor"))) {
            member.status.set(StatusId::IMP);
        }
        // Terra's spell while the story asks for her scene (Cmd_02 :3660-3672): Terra's own, or one case
        // in eight the member made Terra, its equipment worked out again.
        if (command == Id::MAGIC || command == Id::X_MAGIC) {
            if (chance(rng, 8, is(aimed, "Terra's scene"))) {
                member.actor = CharacterPropId::TERRA;
                wearWhatItHolds(state, c.actor);
            }
            if (member.actor == CharacterPropId::TERRA && chance(rng, 2, is(aimed, "Terra's scene"))) {
                state.switches.set(game::kTerraMagicSceneSwitch);
            }
        }
        attack = memberAttack(rng, state, c.actor, command, aimed);
        if (!attack) {
            return std::nullopt;
        }
    }
    c.command.attack = *attack;
    if (command == Id::SKETCH) {
        c.command.targets = sketchTargets(rng, state, aimed);
    } else {
        c.command.targets = is(aimed, "targets aimed by the body") ? battle::BattlerSet{} : drawRecordTargets(rng, state);
    }
    c.command.mpCost = battle::commandMpCost(state, c.actor, c.command);
    if (paysMp(command)) {
        battle::Battler& actor = state.at(c.actor);
        if (c.command.mpCost > 0 && chance(rng, 8, is(aimed, "MP not met"))) {
            actor.mp = static_cast<std::uint16_t>(c.command.mpCost - 1);
        } else if (actor.mp < c.command.mpCost) {
            actor.mp = c.command.mpCost;
        }
    }
    c.step = std::move(step);
    layTheBranches(rng, c, aimed);
    return c;
}

// One case drawn as drawCommandCase() draws one; aimed at the row `aimed` (none when empty), its command one
// the row can hold and every choice the row names made its way.
CommandCase drawOnce(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                     BattleBackgroundId noDanceBackground,
                     const assets::HiRomImage& cartridge, std::span<const BattleCommandId> commands,
                     std::string_view aimed) {
    std::vector<Id> held;
    for (const Id command : commands) {
        if (mayHold(aimed, command)) {
            held.push_back(command);
        }
    }
    if (held.empty()) {
        throw std::logic_error{"no command offered can reach " + std::string{aimed}};
    }
    while (true) {
        LoopStep step = drawLoopStep(rng, text, sprites, noDanceBackground, cartridge);
        if (std::optional<CommandCase> c = drawOver(rng, step, commands, held, aimed, std::nullopt)) {
            return std::move(*c);
        }
    }
}

}  // namespace

UmaroAttackTaken umaroAttackTaken(const std::vector<battle::BattleScriptCommand>& script) {
    for (const battle::BattleScriptCommand& command : script) {
        const auto* animation = std::get_if<battle::AttackAnimation>(&command);
        if (animation == nullptr) {
            continue;
        }
        if (const auto* special = std::get_if<battle::SpecialAnimation>(&animation->what)) {
            if (*special == battle::SpecialAnimation::UmaroTackle) {
                return UmaroAttackTaken::Tackle;
            }
            if (*special == battle::SpecialAnimation::UmaroThrow) {
                return UmaroAttackTaken::Throw;
            }
        }
        return animation->attack == AttackId::STORM ? UmaroAttackTaken::Storm : UmaroAttackTaken::Fight;
    }
    return UmaroAttackTaken::Fight;
}

CommandCase drawCommandCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                            BattleBackgroundId noDanceBackground,
                            const assets::HiRomImage& cartridge, std::span<const BattleCommandId> commands) {
    return drawOnce(rng, text, sprites, noDanceBackground, cartridge, commands, {});
}

std::optional<CommandCase> drawMemberCommand(std::mt19937& rng, LoopStep step, battle::BattlerSlot actor,
                                             std::span<const BattleCommandId> commands) {
    const std::vector<Id> held(commands.begin(), commands.end());
    return drawOver(rng, step, commands, held, {}, actor);
}

AimedCommandCase drawAimedCommandCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                      BattleBackgroundId noDanceBackground,
                                      const assets::HiRomImage& cartridge, std::span<const BattleCommandId> commands,
                                      std::string_view row) {
    AimedCommandCase drawn;
    drawn.row = row;
    for (int tried = 0; tried < kAimTries; ++tried) {
        drawn.c = drawOnce(rng, text, sprites, noDanceBackground, cartridge, commands, row);
        const std::vector<std::string_view> reached = commandReached(drawn.c);
        if (std::find(reached.begin(), reached.end(), row) != reached.end()) {
            drawn.reached = true;
            return drawn;
        }
    }
    return drawn;
}

PortCommand portCommand(const CommandCase& c) {
    battle::BattleHooks hooks;
    const MonsterSprites sprites{};
    battle::CommandExecutor executor{hooks, noText(), sprites};
    PortCommand port{.state = c.step.state, .script = {}};
    // Every action starts with the cells of the one before cleared, as running it clears them.
    port.state.scratch = battle::ActionScratch{};
    // The body reads the targets being made as the command stored them, as the battle loop loads them.
    battle::loadTargetsBeingMade(port.state, c.command);
    port.script = executor.execute(port.state, c.actor, c.command);
    return port;
}

std::string describe(const CommandCase& c) {
    const battle::Battler& actor = c.step.state.at(c.actor);
    std::string text = slotText(c.actor) + " command " + std::to_string(static_cast<int>(c.command.command)) +
                       " attack " + std::to_string(static_cast<int>(c.command.attack)) + " targets " +
                       setText(c.command.targets) + " cost " + std::to_string(c.command.mpCost) + " mp " +
                       std::to_string(actor.mp);
    if (actor.status.has(StatusId::IMP)) {
        text += " imp";
    }
    return text;
}

std::span<const std::string_view> commandReachRows() { return kCommandRows; }

std::vector<std::string_view> commandReached(const CommandCase& c) {
    const battle::BattleState& state = c.step.state;
    const battle::Battler& actor = state.at(c.actor);
    const Id command = c.command.command;
    std::vector<std::string_view> reached;
    if (const std::string_view row = commandRow(command); !row.empty()) {
        reached.push_back(row);
    }
    if (c.actor.isMonster()) {
        if (const std::string_view row = monsterRow(command); !row.empty()) {
            reached.push_back(row);
        }
        if (command == Id::FIGHT && c.command.attack == kSpecialAttack) {
            reached.emplace_back("a monster's special attack");
        }
    } else {
        reached.emplace_back("a party member's command");
    }
    if (paysMp(command) && actor.mp < c.command.mpCost) {
        reached.emplace_back("MP not met");
    }
    if (actor.status.has(StatusId::IMP)) {
        reached.emplace_back("an Imp actor");
    }
    if (c.command.targets.empty()) {
        reached.emplace_back("targets aimed by the body");
    }
    if ((command == Id::SUMMON || command == Id::SLOT) && c.command.attack == AttackId::PALIDOR) {
        reached.emplace_back("Palidor's Sonic Dive");
    }
    switch (command) {
        case Id::FIGHT:
        case Id::CAPTURE:
            if (c.actor.isMonster()) {
                break;
            }
            if (actor.actor == CharacterPropId::UMARO) {
                switch (umaroAttackTaken(portCommand(c).script)) {
                    case UmaroAttackTaken::Fight: reached.emplace_back("Umaro's plain hit"); break;
                    case UmaroAttackTaken::Tackle: reached.emplace_back("Umaro's tackle"); break;
                    case UmaroAttackTaken::Storm: reached.emplace_back("Umaro's Storm"); break;
                    case UmaroAttackTaken::Throw: reached.emplace_back("Umaro's throw"); break;
                }
            }
            if (command == Id::FIGHT && desperationConditionsMet(state, c.actor, c.command.targets)) {
                const bool hasOne = actor.actor && (*actor.actor == CharacterPropId::GOGO || *actor.actor < CharacterPropId::GAU);
                if (state.desperationUsed.has(c.actor)) {
                    reached.emplace_back("a desperation attack already used");
                } else if ((nextDraw(state.rng.position()) & kDesperationDrawBits) != 0) {
                    reached.emplace_back("a desperation attack's draw lost");
                } else if (hasOne) {
                    reached.emplace_back("a desperation attack");
                }
            }
            break;
        case Id::REVERT:
            reached.emplace_back(actor.status.has(StatusId::MORPH) ? "Revert while morphed" : "Revert with no Morph");
            break;
        case Id::MAGIC:
        case Id::X_MAGIC:
            if (c.actor.isCharacter() && actor.actor == CharacterPropId::TERRA &&
                state.switches.isSet(game::kTerraMagicSceneSwitch)) {
                reached.emplace_back("Terra's scene");
            }
            break;
        case Id::SLOT:
            if (c.command.attack == AttackId::L5_DOOM) {
                reached.emplace_back("a Joker Doom");
            } else if (c.command.attack < AttackId::FIRE_SKEAN) {
                reached.emplace_back("a reel's esper");
            } else if (c.command.attack == AttackId::LAGOMORPH) {
                reached.emplace_back("Lagomorph");
            } else {
                reached.emplace_back("another reel");
            }
            break;
        case Id::DANCE: {
            if (!actor.dance) {
                reached.emplace_back("a dancer with no dance of its own");
            }
            if (!actor.dance && !state.lastDance) {
                reached.emplace_back("a dance of none with no last dance");
            }
            const std::optional<DanceId> danced = actor.dance ? actor.dance : state.lastDance;
            if (danced && backgroundDance(state.background) == *danced) {
                reached.emplace_back("a dance on its own field");
            }
            break;
        }
        case Id::BLITZ:
            if (c.command.attack == kBlitzNotKnown) {
                reached.emplace_back("a Blitz not known");
            }
            break;
        case Id::BUSHIDO:
            if (c.command.attack == AttackId::RETORT) {
                reached.emplace_back(actor.triggers.retort ? "Retort answered" : "Retort readied");
            } else {
                reached.emplace_back("another Bushido technique");
            }
            break;
        case Id::JUMP:
            if (battle::isSpear(actor.weaponHand.item) || battle::isSpear(actor.shieldHand.item)) {
                reached.emplace_back("a jump with a spear");
            }
            if (actor.relicEffects2.has(RelicEffect2::CONTINUOUS_JUMP)) {
                reached.emplace_back("a jump with a Dragon Horn");
            }
            break;
        case Id::RAGE: {
            const battle::Battler& copied = state.at(state.lastRager.value_or(battle::BattlerSlot::character(0)));
            if (battle::rageNumber(actor.fightsAs) != battle::kNoRage) {
                reached.emplace_back("a rage named");
            } else if (battle::rageNumber(copied.fightsAs) != battle::kNoRage) {
                reached.emplace_back("a rage taken from the last rager");
            } else {
                reached.emplace_back("a rage no one has chosen");
            }
            break;
        }
        case Id::CONTROL:
            if (c.actor.isCharacter() && actor.status.has(StatusId::CHANT)) {
                reached.emplace_back("a monster held by Control");
            }
            break;
        default: break;
    }
    return reached;
}

}  // namespace ostinato::trace
