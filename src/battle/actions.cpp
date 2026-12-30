#include "battle/actions.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "battle/attack.h"
#include "data/ai_script_bytes.h"
#include "data/ai_scripts.h"
#include "data/attack_properties.h"
#include "data/battle_commands.h"
#include "data/esper_properties.h"

namespace ostinato::battle {

namespace {

constexpr int kLongestAdvanceWait = 254;
constexpr int kUnsetAdvanceWait = 255;
// What an esper's summon costs a party member with no esper: every esper is read from the first
// entry of the member's list (GetMPCost :12987-13002), which the battle's start leaves filled for a
// member with no esper (ValidateSpellList :14217-14220, InitBattle :6061-6067).
constexpr std::uint8_t kSummonCostWithNoEsper = 255;

bool isEsperSummon(AttackId attack) {
    return attack >= AttackId::RAMUH && static_cast<std::size_t>(attack) - static_cast<std::size_t>(AttackId::RAMUH) <
                                            kEsperProperties.size();
}

bool costsMp(BattleCommandId command) {
    return command == BattleCommandId::MAGIC || command == BattleCommandId::X_MAGIC ||
           command == BattleCommandId::LORE || command == BattleCommandId::SUMMON;
}

// Every new action takes Mimic's free-of-charge mark, whether or not it is a spell.
void priceAction(BattleState& state, BattlerSlot slot, Action& action) {
    const bool mimicking = std::exchange(state.mimicking, false);
    if (auto* command = std::get_if<CommandAction>(&action)) {
        command->mpCost = mimicking ? 0 : commandMpCost(state, slot, *command);
    }
}

// The bytes of the script step that queued an action of a script's own.
std::vector<std::uint8_t> stepBytesOf(const FormationChange& a) {
    return aiStepBytes(AiStep::changeBattle(
        {.formation = a.formation, .exit = a.exit, .restoreMonsters = a.restoreMonsters,
         .scrollBackground = a.scrollBackground}));
}

std::vector<std::uint8_t> stepBytesOf(const BattleVariableAction& a) {
    switch (a.change) {
    case AiVariableChange::Set:
        return aiStepBytes(AiStep::setVariable({.variable = a.variable, .value = a.amount}));
    case AiVariableChange::Add:
        return aiStepBytes(AiStep::addToVariable({.variable = a.variable, .amount = a.amount}));
    default:
        return aiStepBytes(AiStep::subtractFromVariable({.variable = a.variable, .amount = a.amount}));
    }
}

std::vector<std::uint8_t> stepBytesOf(const BattleSwitchAction& a) {
    return aiStepBytes(AiStep{ai::ChangeSwitch{a.which, a.change}});
}

std::vector<std::uint8_t> stepBytesOf(const AiEffectAction& a) {
    return aiStepBytes(AiStep{ai::Effect{.effect = a.effect, .target = a.target, .status = a.status}});
}

// Where a script step's operands land as targets: its third byte the party's, its fourth the
// monsters'.
constexpr std::size_t kStepTargetsLow = 2;
constexpr std::size_t kStepTargetsHigh = 3;

// Damage over time's attack byte: the status bit that set it off (rigenetimer :15000-15015) — Poison
// in the first status byte, Regen in the third, Sap in the second or Phantasm's own bit.
constexpr std::uint8_t kPoisonBit = 0x04;
constexpr std::uint8_t kRegenBit = 0x02;
constexpr std::uint8_t kSapBit = 0x40;

// Where a script step's first operand sits, which its action stores as the attack.
constexpr std::size_t kStepFirstOperand = 1;

// A battler as the shipped game's tables index it: two bytes a battler.
std::uint8_t twiceTheIndex(BattlerSlot slot) {
    return static_cast<std::uint8_t>(slot.index() * 2);
}

std::uint8_t damageOverTimeBit(DamageOverTimeKind kind) {
    switch (kind) {
    case DamageOverTimeKind::Poison: return kPoisonBit;
    case DamageOverTimeKind::Regen: return kRegenBit;
    case DamageOverTimeKind::Sap: return kSapBit;
    }
    return 0;
}

StoredTargets both(BattlerSet targets) {
    return StoredTargets{.characters = targets.characters.bits, .monsters = targets.monsters.bits};
}

StoredTargets both(TargetsBeingMade targets) {
    return StoredTargets{.characters = targets.characters, .monsters = targets.monsters};
}

std::deque<Action>& listAt(BattleState& state, ActionList list, std::optional<BattlerSlot> battler) {
    switch (list) {
    case ActionList::Turn: return state.at(*battler).actions;
    case ActionList::Counterattack: return state.at(*battler).counterActions;
    case ActionList::Immediate: break;
    }
    return state.immediateActions;
}

// The action at `place` was written: when it holds the top place, the bytes it stores are written
// there, each byte on its own as the shipped game's byte-wide stores write it.
void storeTargets(BattleState& state, const ActionPlace& place) {
    TopActionSlot& top = state.topActionSlot;
    if (top.holder != place) {
        return;
    }
    const Action& action = listAt(state, place.list, place.battler)[place.position];
    const StoredTargets stored = storedTargets(action);
    top.targets.characters.bits = stored.characters;
    top.targets.monsters.bits = stored.monsters;
}

// An action was added at `place`: it takes the top place when no waiting action holds it.
void takeTopSlotIfFree(BattleState& state, const ActionPlace& place) {
    if (state.topActionSlot.holder) {
        return;
    }
    state.topActionSlot.holder = place;
    storeTargets(state, place);
}

// The first action of a list was taken off: the top place is freed if it held it, and moves up one
// if it is further down the same list.
void frontTakenOff(BattleState& state, ActionList list, std::optional<BattlerSlot> battler) {
    std::optional<ActionPlace>& holder = state.topActionSlot.holder;
    if (!holder || holder->list != list || holder->battler != battler) {
        return;
    }
    if (holder->position == 0) {
        holder.reset();
    } else {
        --holder->position;
    }
}

// An action was made. One that knows no targets of its own keeps the targets being made as they
// stand, since its maker stores them unwritten (CreateAction :12960-12961); then the battle's words
// being made hold its command, attack and targets, as the routine that made it wrote them before
// storing them in its place.
void noteMade(BattleState& state, Action& action) {
    std::visit(
        [&state](auto& a) {
            if constexpr (requires { a.targetsStored; }) {
                a.targetsStored = state.targetsBeingMade;
            } else if constexpr (requires { a.monstersByteStored; }) {
                a.monstersByteStored = state.targetsBeingMade.monsters;
            }
        },
        action);
    const StoredWord word = storedWord(action);
    state.commandBeingMade = word.command;
    state.attackBeingMade = word.attack;
    const StoredTargets targets = storedTargets(action);
    state.targetsBeingMade = TargetsBeingMade{.characters = targets.characters, .monsters = targets.monsters};
}

}  // namespace

StoredTargets storedTargets(const Action& action) {
    return std::visit(
        [](const auto& a) -> StoredTargets {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, CommandAction>) {
                return both(a.targets);
            } else if constexpr (std::is_same_v<T, AiTurn>) {
                return both(a.answering);
            } else if constexpr (std::is_same_v<T, SpellWithoutCaster>) {
                return StoredTargets{.characters = static_cast<std::uint8_t>(a.spell), .monsters = a.monstersByteStored};
            } else if constexpr (std::is_same_v<T, StatusTimersExpired>) {
                return StoredTargets{.characters = a.ranOut(), .monsters = a.monstersByteStored};
            } else if constexpr (std::is_same_v<T, SeizeDrain>) {
                return both(BattlerSet::of(a.seized));
            } else if constexpr (std::is_same_v<T, MonsterVisibilityAction>) {
                return StoredTargets{.characters = static_cast<std::uint8_t>(a.mode), .monsters = a.monsters.monsters.bits};
            } else if constexpr (std::is_same_v<T, MonsterAnimationAction>) {
                if (a.animation == MonsterAnimation::SoundEffect) {
                    return StoredTargets{.characters = a.pan, .monsters = a.soundEffect};
                }
                return StoredTargets{.characters = a.monsters.monsters.bits, .monsters = std::uint8_t{0}};
            } else if constexpr (std::is_same_v<T, FormationChange> || std::is_same_v<T, BattleSwitchAction>) {
                const std::vector<std::uint8_t> step = stepBytesOf(a);
                return StoredTargets{.characters = step[kStepTargetsLow], .monsters = step[kStepTargetsHigh]};
            } else if constexpr (std::is_same_v<T, MonsterDialogAction>) {
                return StoredTargets{.characters = static_cast<std::uint8_t>(a.dialog >> 8), .monsters = a.nextStepByte};
            } else if constexpr (std::is_same_v<T, BattleVariableAction> || std::is_same_v<T, AiEffectAction>) {
                return StoredTargets{.characters = stepBytesOf(a)[kStepTargetsLow], .monsters = a.nextStepByte};
            } else if constexpr (requires { a.targetsStored; }) {
                return both(a.targetsStored);
            } else {
                static_assert(std::is_same_v<T, NoAction>, "every kind of action stores its targets");
                return {};
            }
        },
        action);
}

void loadTargetsBeingMade(BattleState& state, const Action& action) {
    const StoredTargets stored = storedTargets(action);
    state.targetsBeingMade = TargetsBeingMade{.characters = stored.characters, .monsters = stored.monsters};
}

void loadTargetsBeingMade(BattleState& state, BattlerSet targets) {
    state.targetsBeingMade = TargetsBeingMade{.characters = targets.characters.bits, .monsters = targets.monsters.bits};
}

StoredWord storedWord(const Action& action) {
    return std::visit(
        [](const auto& a) -> StoredWord {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, CommandAction>) {
                return {.command = a.command, .attack = static_cast<std::uint8_t>(a.attack)};
            } else if constexpr (std::is_same_v<T, AiTurn>) {
                return {.command = kAiTurnCommand, .attack = a.attack};
            } else if constexpr (std::is_same_v<T, ResetBattlePose>) {
                return {.command = kPoseResetCommand, .attack = twiceTheIndex(a.character)};
            } else if constexpr (std::is_same_v<T, BattleMessageAction>) {
                return {.command = kBattleMessageCommand, .attack = a.message};
            } else if constexpr (std::is_same_v<T, SpellWithoutCaster>) {
                return {.command = kSpellWithoutCasterCommand, .attack = twiceTheIndex(a.target)};
            } else if constexpr (std::is_same_v<T, MonsterVisibilityAction>) {
                return {.command = kMonsterVisibilityCommand, .attack = static_cast<std::uint8_t>(a.type)};
            } else if constexpr (std::is_same_v<T, ScanAction>) {
                return {.command = kScanCommand, .attack = twiceTheIndex(a.target)};
            } else if constexpr (std::is_same_v<T, DamageOverTime>) {
                return {.command = kDamageOverTimeCommand, .attack = damageOverTimeBit(a.kind)};
            } else if constexpr (std::is_same_v<T, SeizeDrain>) {
                return {.command = kSeizeDrainCommand, .attack = 0};
            } else if constexpr (std::is_same_v<T, StatusTimersExpired>) {
                return {.command = kStatusTimersCommand, .attack = twiceTheIndex(a.battler)};
            } else if constexpr (std::is_same_v<T, PartyEscape>) {
                return {.command = kPartyEscapeCommand,
                        .attack = a.member ? twiceTheIndex(*a.member) : kEscapeJobOffset};
            } else if constexpr (std::is_same_v<T, BattleEventAction>) {
                return {.command = kBattleEventCommand, .attack = a.event};
            } else if constexpr (std::is_same_v<T, MonsterAnimationAction>) {
                return {.command = kMonsterAnimationCommand, .attack = static_cast<std::uint8_t>(a.animation)};
            } else if constexpr (std::is_same_v<T, FormationChange>) {
                return {.command = kFormationChangeCommand, .attack = stepBytesOf(a)[kStepFirstOperand]};
            } else if constexpr (std::is_same_v<T, MonsterDialogAction>) {
                return {.command = kMonsterDialogCommand,
                        .attack = aiStepBytes(AiStep::dialog(a.dialog))[kStepFirstOperand]};
            } else if constexpr (std::is_same_v<T, BattleVariableAction>) {
                return {.command = kBattleVariableCommand, .attack = stepBytesOf(a)[kStepFirstOperand]};
            } else if constexpr (std::is_same_v<T, BattleSwitchAction>) {
                return {.command = kBattleSwitchCommand, .attack = stepBytesOf(a)[kStepFirstOperand]};
            } else if constexpr (std::is_same_v<T, AiEffectAction>) {
                return {.command = kAiEffectCommand, .attack = stepBytesOf(a)[kStepFirstOperand]};
            } else {
                static_assert(std::is_same_v<T, NoAction>, "every kind of action stores a word");
                return {};
            }
        },
        action);
}

std::uint8_t commandMpCost(const BattleState& state, BattlerSlot slot, const CommandAction& command) {
    if (!costsMp(command.command)) {
        return 0;
    }
    if (slot.isMonster()) {
        return getAttackProperties(command.attack).mpCost;
    }
    // A party member pays what the spell costs them; a summon costs what their esper's does. A
    // spell not in their list costs nothing.
    const SpellList& spells = state.at(slot).spells;
    if (isEsperSummon(command.attack)) {
        return spells.esper ? spells.summon.mpCost : kSummonCostWithNoEsper;
    }
    const SpellListEntry* known = spells.find(command.attack);
    return known == nullptr ? 0 : known->mpCost;
}

void addAction(BattleState& state, BattlerSlot slot, Action action) {
    priceAction(state, slot, action);
    noteMade(state, action);
    auto& actions = state.at(slot).actions;
    actions.push_back(std::move(action));
    takeTopSlotIfFree(state, ActionPlace{.list = ActionList::Turn, .battler = slot, .position = actions.size() - 1});
}

void addActionAtFront(BattleState& state, BattlerSlot slot, Action action) {
    state.at(slot).actions.push_front(std::move(action));
    std::optional<ActionPlace>& holder = state.topActionSlot.holder;
    if (holder && holder->list == ActionList::Turn && holder->battler == slot) {
        ++holder->position;
    }
    takeTopSlotIfFree(state, ActionPlace{.list = ActionList::Turn, .battler = slot, .position = 0});
}

void addCounterAction(BattleState& state, BattlerSlot slot, Action action) {
    priceAction(state, slot, action);
    noteMade(state, action);
    Battler& battler = state.at(slot);
    if (battler.counterActions.empty()) {
        state.counterQueue.push(slot);
    }
    battler.counterActions.push_back(std::move(action));
    takeTopSlotIfFree(state, ActionPlace{.list = ActionList::Counterattack,
                                         .battler = slot,
                                         .position = battler.counterActions.size() - 1});
}

void addActionOrCounter(BattleState& state, BattlerSlot slot, Action action) {
    if (state.counterattackRunning) {
        addCounterAction(state, slot, std::move(action));
    } else {
        addAction(state, slot, std::move(action));
    }
}

void addImmediateAction(BattleState& state, Action action) {
    state.mimicking = false;
    noteMade(state, action);
    state.immediateActions.push_back(std::move(action));
    takeTopSlotIfFree(state, ActionPlace{.list = ActionList::Immediate, .position = state.immediateActions.size() - 1});
}

Action takeImmediateAction(BattleState& state) {
    Action action = std::move(state.immediateActions.front());
    state.immediateActions.pop_front();
    frontTakenOff(state, ActionList::Immediate, std::nullopt);
    return action;
}

void addAdvanceWait(BattleState& state, ActionExecutor& executor, BattlerSlot slot, CommandAction& command) {
    // The command and attack are written before anything else, then a command past the menu's takes
    // no wait and no aim (CalcCmdDelay :617-622). Either way the command's targets, as aimed, are left
    // as the targets being made (:640-644).
    state.commandBeingMade = command.command;
    state.attackBeingMade = static_cast<std::uint8_t>(command.attack);
    if (isMenuCommand(command.command)) {
        Battler& battler = state.at(slot);
        const int wait = battler.advanceWait.value_or(kUnsetAdvanceWait) + commandAdvanceWait(command.command);
        battler.advanceWait = static_cast<std::uint8_t>(std::min(wait, kLongestAdvanceWait));
        executor.aim(state, slot, command);
    }
    state.targetsBeingMade = TargetsBeingMade{.characters = command.targets.characters.bits,
                                              .monsters = command.targets.monsters.bits};
}

void addAutomaticAction(BattleState& state, ActionExecutor& executor, BattlerSlot slot, CommandAction command) {
    addAdvanceWait(state, executor, slot, command);
    addAction(state, slot, command);
}

void retimeChosenActions(BattleState& state, ActionExecutor& executor, BattlerSlot slot) {
    auto& actions = state.at(slot).actions;
    for (std::size_t position = 0; position < actions.size(); ++position) {
        if (auto* command = std::get_if<CommandAction>(&actions[position])) {
            addAdvanceWait(state, executor, slot, *command);
            storeTargets(state, ActionPlace{.list = ActionList::Turn, .battler = slot, .position = position});
        }
        // Each action's targets are loaded as the ones being made, aimed and stored back (QueueAction
        // :517-526), so the last action's are left.
        const StoredTargets stored = storedTargets(actions[position]);
        state.targetsBeingMade = TargetsBeingMade{.characters = stored.characters, .monsters = stored.monsters};
    }
}

void storeFirstActionsTargets(BattleState& state, BattlerSlot slot) {
    storeTargets(state, ActionPlace{.list = ActionList::Turn, .battler = slot, .position = 0});
}

void removeAction(BattleState& state, BattlerSlot slot) {
    auto& actions = state.at(slot).actions;
    if (!actions.empty()) {
        actions.pop_front();
        frontTakenOff(state, ActionList::Turn, slot);
    }
}

void removeCounterAction(BattleState& state, BattlerSlot slot) {
    auto& actions = state.at(slot).counterActions;
    if (!actions.empty()) {
        actions.pop_front();
        frontTakenOff(state, ActionList::Counterattack, slot);
    }
}

void removeAllActions(BattleState& state, BattlerSlot slot) {
    Battler& battler = state.at(slot);
    battler.actions.clear();
    std::optional<ActionPlace>& holder = state.topActionSlot.holder;
    if (holder && holder->list == ActionList::Turn && holder->battler == slot) {
        holder.reset();
    }
    state.advanceWaitQueue.erase(slot);
    if (battler.gauge.isFull()) {
        battler.gauge.setNearlyFull();
        battler.inBattleMenu = false;
        battler.atbStopped = false;
        battler.actionQueued = false;
    }
    if (slot.isCharacter()) {
        addImmediateAction(state, ResetBattlePose{.character = slot});
    }
}

void joinAdvanceWaitLine(BattleState& state, BattlerSlot slot) {
    state.advanceWaitQueue.push(slot);
    state.at(slot).skipAdvanceWait = false;
}

bool openMenuOrJoinLine(BattleState& state, BattlerSlot slot) {
    if (slot.isMonster()) {
        joinAdvanceWaitLine(state, slot);
        return false;
    }
    Battler& battler = state.at(slot);
    if (!battler.mayActAfterJump || state.menusDisabled) {
        return false;
    }
    battler.inBattleMenu = true;
    state.menuWindowOpen = true;
    const bool controlling = language(state.version) == Language::EN ? battler.triggers.usesControlMenu
                                                                      : battler.status.has(StatusId::CHANT);
    state.requests.push_back(OpenBattleMenu{.character = slot, .controllingMonster = controlling});
    return true;
}

void closeBattleMenu(BattleState& state, BattlerSlot slot) {
    state.requests.push_back(CloseBattleMenu{.character = slot});
    state.menuWindowOpen = false;
    state.monsterNamesDrawn = state.monsterNameData;
}

void startPartyEscape(BattleState& state, std::optional<BattlerSlot> member) {
    if (!state.partyRunning || state.partyJustEscaped.empty() || state.colosseum) {
        return;
    }
    queuePartyEscape(state, member);
}

void queuePartyEscape(BattleState& state, std::optional<BattlerSlot> member) {
    if (std::exchange(state.runActionQueued, true)) {
        return;
    }
    addImmediateAction(state, PartyEscape{.member = member});
}

void condemnedCountRunsOut(BattleState& state, BattlerSlot slot) {
    addImmediateAction(state, SpellWithoutCaster{.spell = AttackId::DOOM, .target = slot});
}

}  // namespace ostinato::battle
