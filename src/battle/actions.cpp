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

// Status timers running out store which ran out as the party's byte (_c25b06 :14933-14963).
constexpr std::uint8_t kStopRanOutBit = 0x01;
constexpr std::uint8_t kReflectRanOutBit = 0x02;
constexpr std::uint8_t kFreezeRanOutBit = 0x04;
constexpr std::uint8_t kSleepRanOutBit = 0x08;

// Where a script step's operands land as targets: its third byte the party's, its fourth the
// monsters'.
constexpr std::size_t kStepTargetsLow = 2;
constexpr std::size_t kStepTargetsHigh = 3;

StoredTargets both(BattlerSet targets) {
    return StoredTargets{.characters = targets.characters.bits, .monsters = targets.monsters.bits};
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
    const StoredTargets stored = storedTargets(action, place.list == ActionList::Counterattack);
    if (stored.characters) {
        top.targets.characters.bits = *stored.characters;
    }
    if (stored.monsters) {
        top.targets.monsters.bits = *stored.monsters;
    }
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

}  // namespace

StoredTargets storedTargets(const Action& action, bool counterattack) {
    return std::visit(
        [counterattack](const auto& a) -> StoredTargets {
            using T = std::decay_t<decltype(a)>;
            if constexpr (std::is_same_v<T, CommandAction>) {
                if (counterattack && a.command == BattleCommandId::REVERT) {
                    return {};
                }
                return both(a.targets);
            } else if constexpr (std::is_same_v<T, AiTurn>) {
                return both(a.answering);
            } else if constexpr (std::is_same_v<T, SpellWithoutCaster>) {
                return StoredTargets{.characters = static_cast<std::uint8_t>(a.spell)};
            } else if constexpr (std::is_same_v<T, StatusTimersExpired>) {
                return StoredTargets{.characters = static_cast<std::uint8_t>(
                                         (a.stop ? kStopRanOutBit : 0) | (a.reflect ? kReflectRanOutBit : 0) |
                                         (a.freeze ? kFreezeRanOutBit : 0) | (a.sleep ? kSleepRanOutBit : 0))};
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
            } else {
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
    // A command past the menu's takes no wait and no aim (CalcCmdDelay :621-622).
    if (static_cast<std::size_t>(command.command) >= kCommandAdvanceWait.size()) {
        return;
    }
    Battler& battler = state.at(slot);
    const int wait = battler.advanceWait.value_or(kUnsetAdvanceWait) + commandAdvanceWait(command.command);
    battler.advanceWait = static_cast<std::uint8_t>(std::min(wait, kLongestAdvanceWait));
    executor.aim(state, slot, command);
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

void openMenuOrJoinLine(BattleState& state, BattlerSlot slot) {
    if (slot.isMonster()) {
        joinAdvanceWaitLine(state, slot);
        return;
    }
    Battler& battler = state.at(slot);
    if (!battler.mayActAfterJump || state.menusDisabled) {
        return;
    }
    battler.inBattleMenu = true;
    const bool controlling = language(state.version) == Language::EN ? battler.triggers.usesControlMenu
                                                                      : battler.status.has(StatusId::CHANT);
    state.requests.push_back(OpenBattleMenu{.character = slot, .controllingMonster = controlling});
}

void startPartyEscape(BattleState& state) {
    if (!state.partyRunning || state.partyJustEscaped.empty() || state.colosseum) {
        return;
    }
    queuePartyEscape(state);
}

void queuePartyEscape(BattleState& state) {
    if (std::exchange(state.runActionQueued, true)) {
        return;
    }
    addImmediateAction(state, PartyEscape{});
}

void condemnedCountRunsOut(BattleState& state, BattlerSlot slot) {
    addImmediateAction(state, SpellWithoutCaster{.spell = AttackId::DOOM, .target = slot});
}

}  // namespace ostinato::battle
