// The cells the statuses taking effect read, laid from a battle: the statuses, their timers and the counters.

#include "cartridge/lay/state_layer.h"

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

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

void StateLayer::writeStatusCells(const DamageScenario& scenario) {
    const battle::BattleState& state = scenario.state;
    writeByte(kMonstersStanding, state.monstersStanding.monsters.bits);
    writeByte(kMonstersFallen, state.monstersFallen.monsters.bits);
    writeWord(kDiedThisAction, maskOf(state.diedAwaitingCounter));
    writeWord(kStatusChangedSet, maskOf(state.statusChanged));
    writeInFlightWord(kMissed, maskOf(scenario.attack.scratch.missed));
    writeInFlightWord(kMissedByEffect, 0);
    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(static_cast<int>(i));
        writeWord(kBattlerBit + at, maskOf(battle::BattlerSet::of(slot)));
        writeByte(kInflictable12 + at, battler.inflictableStatuses.bytes[0]);
        writeByte(kInflictable12 + at + 1, battler.inflictableStatuses.bytes[1]);
        writeByte(kInflictable34 + at, battler.inflictableStatuses.bytes[2]);
        writeByte(kInflictable34 + at + 1, battler.inflictableStatuses.bytes[3]);
        std::uint8_t flags = battler.present ? kPresentBit : 0;
        flags |= battler.menuMayOpen ? kMenuMayOpenBit : 0;
        writeByte(kOnTheField + at, flags);
        std::uint8_t stance = 0;
        stance |= battler.defending ? kDefendingBit : 0;
        stance |= battler.backRow ? kBackRowBit : 0;
        stance |= battler.instantDeathProtected ? kInstantDeathProtectedBit : 0;
        stance |= battler.emptyGaugeAfterAction ? kEmptyGaugeBit : 0;
        writeByte(kStance + at, stance);
        writeByte(kToUpdate + at, pendingByte(battler.pendingUpdates));
        writeByte(kTriggers + at, battler.triggers.retort ? kRetortBit : 0);
        writeByte(kMoreTriggers + at, triggersByte(battler.triggers));
        writeByte(kSleepTimer + at, battler.sleepTimer);
        writeByte(kStopTimer + at, battler.stopTimer);
        writeByte(kReflectTimer + at, battler.reflectTimer);
        writeByte(kFreezeTimer + at, battler.freezeTimer);
        writeByte(kForCounter12 + at, battler.statusForCounter.bytes[0]);
        writeByte(kForCounter12 + at + 1, battler.statusForCounter.bytes[1]);
        writeByte(kForCounter34 + at, battler.statusForCounter.bytes[2]);
        writeByte(kForCounter34 + at + 1, battler.statusForCounter.bytes[3]);
    }
    for (std::size_t position = 0; position < battle::kPartySlots; ++position) {
        writeByte(kEquipmentChanged + static_cast<std::uint32_t>(position), state.equipmentChangeFlags[position]);
    }
    writeByte(kMenuWindowDesign, state.menuWindowDesign);
}

}  // namespace ostinato::cartridge
