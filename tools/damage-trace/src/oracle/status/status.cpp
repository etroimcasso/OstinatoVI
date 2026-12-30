// The cartridge's statuses run over a scenario, and a traced status call replayed.

#include "oracle/damage_oracle.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

#include "battle/battle_hooks.h"
#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "battle/status.h"
#include "data/ai_scripts.h"
#include "game/character_record.h"
#include "ostinato/status_set.h"

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"
#include "scenarios/status/status_shared.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace detail;
using namespace cartridge::detail;

StatusChangesResult DamageOracle::statusChanges(const DamageScenario& scenario) {
    writeScenario(scenario);
    writeTargetCells(scenario);
    writeStatusCells(scenario);
    call([&] { routines_.updateStatus(kByteWideStatus, kBattleDataBank, kBattleDirectPage); });
    trace_->returnToFrame(kTracedRoutines[3]);
    return readStatusChangesResult();
}

StatusChangesResult DamageOracle::readStatusChangesResult() {
    StatusChangesResult result;
    for (std::size_t i = 0; i < battle::kBattlerSlots; ++i) {
        const auto at = static_cast<std::uint32_t>(i * 2);
        const auto readStatuses = [&](std::uint32_t first12, std::uint32_t first34) {
            return StatusSet{{readByte(first12 + at), readByte(first12 + at + 1), readByte(first34 + at),
                              readByte(first34 + at + 1)}};
        };
        result.status[i] = readStatuses(kStatus12, kStatus34);
        result.statusesToSet[i] = readStatuses(kToSet12, kToSet34);
        result.statusesToClear[i] = readStatuses(kToClear12, kToClear34);
        result.statusForCounter[i] = readStatuses(kForCounter12, kForCounter34);
        result.pendingUpdates[i] = readByte(kToUpdate + at);
        result.menuMayOpen[i] = (readByte(kOnTheField + at) & kMenuMayOpenBit) != 0;
        result.emptyGaugeAfterAction[i] = (readByte(kStance + at) & kEmptyGaugeBit) != 0;
        result.phantasm[i] = (readByte(kMoreTriggers + at) & kPhantasmBit) != 0;
        result.sleepTimer[i] = readByte(kSleepTimer + at);
        result.stopTimer[i] = readByte(kStopTimer + at);
        result.reflectTimer[i] = readByte(kReflectTimer + at);
        result.freezeTimer[i] = readByte(kFreezeTimer + at);
    }
    for (std::size_t position = 0; position < battle::kPartySlots; ++position) {
        result.equipmentChangeFlags[position] = readByte(kEquipmentChanged + static_cast<std::uint32_t>(position));
    }
    result.menuWindowDesign = readByte(kMenuWindowDesign);
    result.diedAwaitingCounter = setOf(readWord(kDiedThisAction));
    result.statusChanged = setOf(readWord(kStatusChangedSet));
    result.monstersStanding.monsters = BattleSlotMask(readByte(kMonstersStanding));
    result.monstersFallen.monsters = BattleSlotMask(readByte(kMonstersFallen));
    return result;
}

StatusEffectResult DamageOracle::statusEffect(const DamageScenario& scenario, battle::BattlerSlot target) {
    writeScenario(scenario);
    writeTargetCells(scenario);
    writeStatusCells(scenario);
    call([&] {
        routines_.magicStatusEffect(slotIndex(scenario.attacker), slotIndex(target), kWideAccumulatorStatus, kBattleDataBank,
                           kBattleDirectPage);
    });
    trace_->returnToFrame(kTracedRoutines[4]);
    return readStatusEffectResult(target);
}

StatusEffectResult DamageOracle::readStatusEffectResult(battle::BattlerSlot target) {
    const auto at = static_cast<std::uint32_t>(slotIndex(target));
    return StatusEffectResult{
        .statusesToSet = StatusSet{{readByte(kToSet12 + at), readByte(kToSet12 + at + 1), readByte(kToSet34 + at),
                                    readByte(kToSet34 + at + 1)}},
        .statusesToClear = StatusSet{{readByte(kToClear12 + at), readByte(kToClear12 + at + 1),
                                      readByte(kToClear34 + at), readByte(kToClear34 + at + 1)}},
        .missedByEffect = setOf(readWord(kMissedByEffect)),
        .missed = setOf(readWord(kMissed)),
    };
}

DamageScenario DamageOracle::readStatusScenario() {
    DamageScenario s = readScenario();
    battle::BattleState& state = s.state;
    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        const auto statuses = [&](std::uint32_t first12, std::uint32_t first34) {
            return StatusSet{{readByte(first12 + at), readByte(first12 + at + 1), readByte(first34 + at),
                              readByte(first34 + at + 1)}};
        };
        battler.inflictableStatuses = statuses(kInflictable12, kInflictable34);
        battler.statusForCounter = statuses(kForCounter12, kForCounter34);
        const std::uint8_t flags = readByte(kOnTheField + at);
        battler.present = (flags & kPresentBit) != 0;
        battler.menuMayOpen = (flags & kMenuMayOpenBit) != 0;
        battler.emptyGaugeAfterAction = (readByte(kStance + at) & kEmptyGaugeBit) != 0;
        const std::uint8_t pending = readByte(kToUpdate + at);
        battler.pendingUpdates = battle::PendingUpdates{
            .leaveTheField = (pending & 0x01) != 0,
            .enabledMagic = (pending & 0x80) != 0,
            .removeAllActions = (pending & 0x40) != 0,
            .startCondemned = (pending & 0x20) != 0,
            .stopCondemned = (pending & 0x10) != 0,
            .commandList = (pending & 0x08) != 0,
            .speed = (pending & 0x04) != 0,
            .morph = (pending & 0x02) != 0,
        };
        battler.triggers.retort = (readByte(kTriggers + at) & kRetortBit) != 0;
        const std::uint8_t triggers = readByte(kMoreTriggers + at);
        battler.triggers.overcast = (triggers & kOvercastBit) != 0;
        battler.triggers.phantasm = (triggers & kPhantasmBit) != 0;
        battler.sleepTimer = readByte(kSleepTimer + at);
        battler.stopTimer = readByte(kStopTimer + at);
        battler.reflectTimer = readByte(kReflectTimer + at);
        battler.freezeTimer = readByte(kFreezeTimer + at);
    }
    for (std::size_t position = 0; position < battle::kPartySlots; ++position) {
        state.equipmentChangeFlags[position] = readByte(kEquipmentChanged + static_cast<std::uint32_t>(position));
    }
    state.menuWindowDesign = readByte(kMenuWindowDesign);
    state.diedAwaitingCounter = setOf(readWord(kDiedThisAction));
    state.statusChanged = setOf(readWord(kStatusChangedSet));
    state.monstersStanding.monsters = BattleSlotMask(readByte(kMonstersStanding));
    state.monstersFallen.monsters = BattleSlotMask(readByte(kMonstersFallen));
    return s;
}

std::string DamageOracle::replayStatusCall(const TracedCall& call, const TracedRoutine& routine) {
    // The battle as the oracle writes a default scenario, then every cell the routine read as it read it.
    const DamageScenario plain;
    writeScenario(plain);
    writeTargetCells(plain);
    writeApplyCells(plain);
    writeStatusCells(plain);
    for (const auto& [cell, value] : call.inputs) {
        writeByte(cell, value);
    }
    const DamageScenario s = readStatusScenario();
    // The cartridge's answer: the scenario's cells as the oracle writes them, then the routine's writes.
    const auto guestCells = [&] {
        writeScenario(s);
        writeTargetCells(s);
        writeStatusCells(s);
        for (const auto& [cell, value] : call.writes) {
            writeByte(cell, value);
        }
    };

    if (routine.entry == kUpdateStatus) {
        const StatusChangesResult port = portStatusChanges(s);
        guestCells();
        return differences(port, readStatusChangesResult());
    }

    const std::optional<battle::BattlerSlot> found = statusCallTarget(call);
    if (!found) {
        throw std::runtime_error("MagicStatusEffect touched more than one battler's cells, or none; its target is the "
                                 "one it touches");
    }
    const battle::BattlerSlot target = *found;
    const StatusEffectResult port = portStatusEffect(s, target);
    guestCells();
    return differences(port, readStatusEffectResult(target));
}

}  // namespace ostinato::trace
