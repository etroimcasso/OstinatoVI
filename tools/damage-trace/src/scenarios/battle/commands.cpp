// The command cases, their port side and their reach table.

#include "scenarios/battle/commands.h"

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
#include "data/ai_scripts.h"
#include "data/battle_commands.h"
#include "data/battle_tables.h"
#include "data/dance_properties.h"
#include "data/monster_attacks.h"
#include "data/monster_sprites.h"
#include "game/battle_switches.h"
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

#include "cells/battle/state.h"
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
// command may use).
std::optional<AttackId> memberAttack(std::mt19937& rng, battle::BattleState& state, battle::BattlerSlot slot, Id command) {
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
            if (oneIn(rng, 8)) {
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
                const bool tool = id >= cells::kFirstToolItem && id - cells::kFirstToolItem < cells::kToolCount;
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
            if (oneIn(rng, 2)) {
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
            return oneIn(rng, 4) ? kBlitzNotKnown : anyIn(rng, kFirstBlitz, kFirstBlitz + kEight - 1);
        case Id::BUSHIDO:
            // Retort one case in four, readied or answered as the trigger stands (Cmd_07 :3908-3922).
            member.triggers.retort = oneIn(rng, 2);
            return oneIn(rng, 4) ? AttackId::RETORT : anyIn(rng, kFirstBushido, kFirstBushido + kEight - 1);
        case Id::JUMP:
            if (oneIn(rng, 4)) {
                (oneIn(rng, 2) ? member.weaponHand : member.shieldHand).item = anySpear(rng);
            }
            if (oneIn(rng, 4)) {
                member.relicEffects2.set(RelicEffect2::CONTINUOUS_JUMP);
            }
            return attackAt(upTo(rng, kLastAttackByte));
        case Id::RAGE: {
            if (oneIn(rng, 2)) {
                member.rage = static_cast<MonsterId>(upTo(rng, kLastRage));
            } else {
                // A rager with no monster of its own takes the last rager's (Cmd_10 :3335-3345).
                member.rage.reset();
                const std::vector<battle::BattlerSlot> members = seatedAndStanding(state);
                const battle::BattlerSlot last = pick(rng, members);
                if (last == slot) {
                    return std::nullopt;
                }
                state.at(last).rage = static_cast<MonsterId>(upTo(rng, kLastRage));
                state.lastRager = last;
            }
            const MonsterId rage = member.rage ? *member.rage : *state.at(*state.lastRager).rage;
            return getMonsterRage(rage).attacks[static_cast<std::size_t>(upTo(rng, 1))];
        }
        case Id::CONTROL: {
            const std::vector<battle::BattlerSlot> monsters = monstersStanding(state);
            if (monsters.empty() || oneIn(rng, 2)) {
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

battle::BattlerSet sketchTargets(std::mt19937& rng, const battle::BattleState& state) {
    const std::vector<battle::BattlerSlot> monsters = monstersStanding(state);
    if (monsters.empty() || oneIn(rng, 8)) {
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
void meetTheDesperationConditions(std::mt19937& rng, CommandCase& c) {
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
    if (oneIn(rng, 3)) {
        state.desperationUsed.add(c.actor);
        return;
    }
    state.desperationUsed.remove(c.actor);
    const bool succeeds = oneIn(rng, 2);
    aimTheDraw(rng, state, [&](std::uint8_t draw) { return ((draw & kDesperationDrawBits) == 0) == succeeds; });
}

// Umaro in the member's seat, taking an attack drawn among his four: the relic it needs worn — a Rage Ring
// for his throw, a Blizzard Orb for his Storm — and the other one case in two, in either relic slot; then
// the random numbers' position set so that he takes it.
void seatUmaro(std::mt19937& rng, CommandCase& c) {
    battle::BattleState& state = c.step.state;
    battle::Battler& umaro = state.at(c.actor);
    umaro.actor = CharacterPropId::UMARO;
    battle::BattlerSet others = state.alive.charactersOnly();
    others.remove(c.actor);
    std::vector<UmaroAttackTaken> offered{UmaroAttackTaken::Fight, UmaroAttackTaken::Tackle, UmaroAttackTaken::Storm};
    if (!others.empty()) {
        offered.push_back(UmaroAttackTaken::Throw);
    }
    const UmaroAttackTaken wanted = pick(rng, offered);
    umaro.relics = {wanted == UmaroAttackTaken::Throw || oneIn(rng, 2) ? ItemId::RAGE_RING : ItemId::EMPTY,
                    wanted == UmaroAttackTaken::Storm || oneIn(rng, 2) ? ItemId::BLIZZARD_ORB : ItemId::EMPTY};
    if (oneIn(rng, 2)) {
        std::swap(umaro.relics[0], umaro.relics[1]);
    }
    const auto first = static_cast<std::uint8_t>(byte(rng));
    for (int step = 0; step < 256; ++step) {
        state.rng = battle::BattleRng{static_cast<std::uint8_t>(first + step)};
        if (umaroAttackTaken(portCommand(c).script) == wanted) {
            return;
        }
    }
}

// The branches of the plain hit and the self commands, laid once the case's command is whole.
void layTheBranches(std::mt19937& rng, CommandCase& c) {
    if (c.actor.isMonster()) {
        return;
    }
    battle::BattleState& state = c.step.state;
    battle::Battler& member = state.at(c.actor);
    switch (c.command.command) {
        case Id::FIGHT:
            if (oneIn(rng, 4)) {
                seatUmaro(rng, c);
            } else if (member.actor != CharacterPropId::UMARO && !oneIn(rng, 4) && !monstersStanding(state).empty()) {
                meetTheDesperationConditions(rng, c);
            }
            break;
        case Id::CAPTURE:
            if (oneIn(rng, 2)) {
                seatUmaro(rng, c);
            }
            break;
        case Id::REVERT:
            // A morph under way, as UpdateMorph leaves a member it has morphed (:1679-1756).
            if (oneIn(rng, 2)) {
                member.status.set(StatusId::MORPH);
                state.morphedBattler = c.actor;
                state.morphCounter = static_cast<std::uint16_t>(rng());
                state.morphCounterSpeed = static_cast<std::uint16_t>(rng());
            }
            break;
        default: break;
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
                            const assets::HiRomImage& cartridge, std::span<const BattleCommandId> commands) {
    while (true) {
        LoopStep step = drawLoopStep(rng, text, sprites, cartridge);
        battle::BattleState& state = step.state;
        const Id command = commands[rng() % commands.size()];
        CommandCase c;
        c.command.command = command;
        std::optional<AttackId> attack;
        if (isMonsterCommand(command) && oneIn(rng, 3)) {
            AttackId made{};
            if (const std::optional<battle::BattlerSlot> monster = monsterFor(rng, state, command, made)) {
                c.actor = *monster;
                attack = made;
            }
        }
        if (!attack) {
            const std::vector<battle::BattlerSlot> members = seatedAndStanding(state);
            if (members.empty()) {
                continue;
            }
            c.actor = pick(rng, members);
            battle::Battler& member = state.at(c.actor);
            if (command != battle::kRouletteCommand) {
                battle::MenuCommand& row = member.commands[static_cast<std::size_t>(upTo(rng, 3))];
                row = battle::MenuCommand{.command = command,
                                          .usable = true,
                                          .targeting = battleCommandProperties(command).targeting};
            }
            if (impMayUse(command) && oneIn(rng, 16)) {
                member.status.set(StatusId::IMP);
            }
            // Terra's spell while the story asks for her scene (Cmd_02 :3660-3672): Terra's own, or one case
            // in eight the member made Terra.
            if (command == Id::MAGIC || command == Id::X_MAGIC) {
                if (oneIn(rng, 8)) {
                    member.actor = CharacterPropId::TERRA;
                }
                if (member.actor == CharacterPropId::TERRA && oneIn(rng, 2)) {
                    state.switches.set(game::kTerraMagicSceneSwitch);
                }
            }
            attack = memberAttack(rng, state, c.actor, command);
            if (!attack) {
                continue;
            }
        }
        c.command.attack = *attack;
        c.command.targets = command == Id::SKETCH ? sketchTargets(rng, state) : drawRecordTargets(rng, state);
        c.command.mpCost = battle::commandMpCost(state, c.actor, c.command);
        if (paysMp(command)) {
            battle::Battler& actor = state.at(c.actor);
            if (c.command.mpCost > 0 && oneIn(rng, 8)) {
                actor.mp = static_cast<std::uint16_t>(c.command.mpCost - 1);
            } else if (actor.mp < c.command.mpCost) {
                actor.mp = c.command.mpCost;
            }
        }
        c.step = std::move(step);
        layTheBranches(rng, c);
        return c;
    }
}

PortCommand portCommand(const CommandCase& c) {
    battle::BattleHooks hooks;
    const MonsterSprites sprites{};
    battle::CommandExecutor executor{hooks, noText(), sprites};
    PortCommand port{.state = c.step.state, .script = {}};
    // Every action starts with the cells of the one before cleared, as running it clears them.
    port.state.scratch = battle::ActionScratch{};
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

namespace {

// One row per command, in id order, then the branches the bodies take.
constexpr std::array<std::string_view, 69> kCommandRows{{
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
    "a Blitz not known",
    "Retort readied",
    "Retort answered",
    "another Bushido technique",
    "a jump with a spear",
    "a jump with a Dragon Horn",
    "a rage named",
    "a rage taken from the last rager",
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

}  // namespace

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
        case Id::RAGE:
            reached.emplace_back(actor.rage ? "a rage named" : "a rage taken from the last rager");
            break;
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
