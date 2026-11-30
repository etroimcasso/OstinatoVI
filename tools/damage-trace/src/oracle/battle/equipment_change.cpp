// The equipment refresh and the command after it, and a party member's command rows and spells enabled or
// grayed, each run on the cartridge over a laid loop step and checked against the port.

#include "oracle/damage_oracle.h"

#include <cstdint>
#include <string>

#include "battle/battle_state.h"
#include "battle/battler_set.h"

#include "cells/battle/state.h"
#include "oracle/routines.h"
#include "scenarios/common/bytes.h"
#include "scenarios/common/report_text.h"

namespace ostinato::trace {

using namespace cells;
using namespace routines;
using namespace detail;

namespace {

std::string named(const std::string& what, const std::string& lines) {
    return lines.empty() ? std::string{} : what + ":\n" + lines;
}

}  // namespace

DamageOracle::EquipmentChangeRun DamageOracle::equipmentChange(const EquipmentChangeCase& c) {
    EquipmentChangeRun run;
    run.refresh = runOnALaidStep(c.step, [] {}, [&] {
        updateCharProp_(0, kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    });
    // The command after it reads the cells as the refresh left them: what the laying wrote is held as the
    // command check holds it, and a read of a cell the refresh wrote is carried from the refresh, for the
    // carried-read gate to hold against the state the port's refresh left.
    gateFresh_ = false;
    for (const std::uint32_t cell : run.refresh.writes) {
        gateWritten_.erase(cell);
    }
    // Magic's read of $11A4 after its battle event reaches nothing, as in a whole battle
    // (magicEventUndodgeableNext()).
    commandAfterARefresh_ = true;
    magicEventUndodgeablePending_ = false;
    machine_.escapes()[kMagicEventUndodgeableKey].armed(true);
    run.command = commandAsItStands(c.actor, c.command);
    machine_.escapes()[kMagicEventUndodgeableKey].armed(false);
    magicEventUndodgeablePending_ = false;
    commandAfterARefresh_ = false;
    return run;
}

std::string DamageOracle::checkEquipmentChange(const EquipmentChangeCase& c) {
    const EquipmentChangeRun cartridge = equipmentChange(c);
    const PortEquipmentChange port = portEquipmentChange(c);
    // An empty slot's refresh taken last leaves the level and the physical bit as it worked them out, until
    // something writes the level again: the whole battle's window (checkBattle()).
    const bool fromAnEmptySlot = theRefreshEndsOnAnEmptySlot(c.step.state);
    lastAttackFromAnEmptySlot_ = fromAnEmptySlot;
    std::string lines = named("the refresh", stepRoutineDifferences(c.step, port.refreshed, cartridge.refresh));
    lastAttackFromAnEmptySlot_ = fromAnEmptySlot && !cartridge.command.cells.writes.contains(kLastAttackLevel);
    const LoopStep refreshed{.state = port.refreshed,
                             .boosts = c.step.boosts,
                             .byteAboveRngPosition = c.step.byteAboveRngPosition};
    lines += named("the command after it", commandDifferences(refreshed, cartridge.command, port.command));
    lastAttackFromAnEmptySlot_ = false;
    return lines;
}

RoutineOnAStep DamageOracle::commandList(const CommandListsCase& c, battle::BattlerSlot member) {
    return runOnALaidStep(c.step, [] {}, [&] {
        updateCmdList_(slotIndex(member), kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    });
}

RoutineOnAStep DamageOracle::enabledMagic(const CommandListsCase& c, battle::BattlerSlot member) {
    return runOnALaidStep(c.step, [] {}, [&] {
        updateEnabledMagic_(slotIndex(member), kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    });
}

std::string DamageOracle::checkCommandLists(const CommandListsCase& c) {
    std::string lines;
    for (const battle::BattlerSlot member : listedMembers(c)) {
        const RoutineOnAStep rows = commandList(c, member);
        lines += named("the command rows of " + slotText(member),
                       stepRoutineDifferences(c.step, portCommandList(c, member), rows));
        const RoutineOnAStep spells = enabledMagic(c, member);
        lines += named("the spells of " + slotText(member),
                       stepRoutineDifferences(c.step, portEnabledMagic(c, member), spells));
    }
    return lines;
}

}  // namespace ostinato::trace
