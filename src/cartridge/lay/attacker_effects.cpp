// The cells a special effect on the attacker reads, laid from a battle and the attack: the params block and the
// battle's running flags.

#include "cartridge/lay/state_layer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/attack.h"
#include "battle/attacker_effects.h"
#include "battle/battle_hooks.h"
#include "battle/battle_inventory.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "data/ai_scripts.h"
#include "data/attack_properties.h"
#include "ostinato/attack_flags.h"
#include "ostinato/status_set.h"

#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

void StateLayer::writeEffectCells(const DamageScenario& scenario) {
    const battle::BattleState& state = scenario.state;
    const battle::AttackInFlight& attack = scenario.attack;
    const battle::AttackAnimationParams& params = attack.params;
    std::uint8_t paramsFlags = 0;
    paramsFlags |= params.attackerIsMonster ? kParamsMonsterBit : 0;
    paramsFlags |= params.noCharacterTargets ? kParamsNoCharacterTargetsBit : 0;
    paramsFlags |= params.castingSwirl ? kParamsSwirlBit : 0;
    paramsFlags |= params.dragonHorn ? kParamsDragonHornBit : 0;
    writeInFlightByte(kParamsFlags, paramsFlags);
    writeInFlightByte(kParamsAttacker, static_cast<std::uint8_t>(params.attacker.index()));
    writeInFlightWord(kParamsTargets, maskOf(params.targets));
    writeInFlightWord(kParamsHit, maskOf(params.targetsHit));
    writeInFlightWord(kParamsReflectedOff, maskOf(params.reflectedOff));
    writeInFlightByte(kSwirlCell, attack.castingSwirlSuppressed ? kSwirlSuppressedBit : 0);
    std::uint8_t running = state.counterattackRunning ? kCounterattackBit : 0;
    running |= state.cannotRun ? kCannotRunBit : 0;
    running |= state.escapeBlockedByMonster ? kEscapeBlockedBit : 0;
    writeByte(kRunningCell, running);
    std::uint8_t second = readByte(kAttackFlags);
    if (attack.automaticCritical) {
        second &= static_cast<std::uint8_t>(~kAutomaticCriticalClearBit);
    }
    writeInFlightByte(kAttackFlags, second);
    std::uint8_t aimFlags = attack.scratch.aimExactly ? kAimExactlyBit : 0;
    aimFlags |= state.endTurnAfterAction ? kEndTurnBit : 0;
    writeByte(kAimFlags, aimFlags);

    writeInFlightByte(kFollowUpSpell, attack.scratch.followUpSpell ? static_cast<std::uint8_t>(*attack.scratch.followUpSpell) : kNoOne);
    writeInFlightByte(kMessage, attack.scratch.message.value_or(kNoOne));
    writeInFlightByte(kAttacksLeft, static_cast<std::uint8_t>(attack.scratch.attacksLeft));
    writeInFlightByte(kDragonHorn, attack.scratch.dragonHorn ? kDragonHornOn : 0);
    for (std::size_t position = 0; position < battle::kPartySlots; ++position) {
        const auto& pick = attack.scratch.mindBlastPicks[position];
        writeInFlightWord(kMindBlastPicks + static_cast<std::uint32_t>(position * 2), pick ? maskOf(battle::BattlerSet::of(*pick)) : 0);
    }
    writeByte(kQuickTurns, state.quickTurnsLeft.value_or(kNoQuick));
    writeByte(kQuickTarget, state.quickTarget ? static_cast<std::uint8_t>(slotIndex(*state.quickTarget)) : kNoOne);
    writeByte(kEndOfBattleEvent,
              state.endOfBattleEvent ? static_cast<std::uint8_t>(static_cast<std::uint8_t>(*state.endOfBattleEvent) * 2) : 0);
    writeWord(kLeaving, maskOf(state.leavingAfterAction));
    writeByte(kAllyCount, static_cast<std::uint8_t>(state.allyCount));
    writeWord(kGolemHp, state.golemHp);
    writeInFlightWord(kMissed, maskOf(attack.scratch.missed));
    // The script's queue starts empty, and the params blocks after the frame's own.
    writeInFlightByte(kQueueEnd, 0);
    writeInFlightByte(kAnimationPlace, 0);

    std::array<std::uint8_t, 3> three{};
    writeThreeBytes(three, state.party.gil);
    writeBytes(retropp::MemoryRegion{.at = kGil, .size = 3}, three);
    writeThreeBytes(three, state.party.steps);
    writeBytes(retropp::MemoryRegion{.at = kSteps, .size = 3}, three);
    writeByte(kPlayClockFrames, state.playClockFrames);

    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(static_cast<int>(i));
        std::uint8_t field = battler.present ? kPresentBit : 0;
        field |= battler.inBattleMenu ? kInBattleMenuBit : 0;
        field |= battler.menuMayOpen ? kMenuMayOpenBit : 0;
        writeByte(kOnTheField + at, field);
        writeByte(kSeizing + at, battler.seizing ? static_cast<std::uint8_t>(slotIndex(*battler.seizing)) : kNoOne);
        writeByte(kMonsterBattleFlags + at, battler.monsterFlags.bits);
        writeWord(kGold + at, battler.gold);
        if (slot.isCharacter()) {
            writeByte(kHandPower + at, battler.weaponHand.battlePower);
            writeByte(kHandPower + at + 1, battler.shieldHand.battlePower);
            const auto place = static_cast<std::uint32_t>(slot.position()) * kHandItemSize;
            const battle::BattleItem& weapon = state.inventory.weaponHands[static_cast<std::size_t>(slot.position())];
            const battle::BattleItem& shield = state.inventory.shieldHands[static_cast<std::size_t>(slot.position())];
            writeByte(kWeaponHands + place, static_cast<std::uint8_t>(weapon.item));
            writeByte(kWeaponHands + place + kHandQuantity, weapon.quantity);
            writeByte(kShieldHands + place, static_cast<std::uint8_t>(shield.item));
            writeByte(kShieldHands + place + kHandQuantity, shield.quantity);
            writeByte(kEquipmentChanged + static_cast<std::uint32_t>(slot.position()),
                      state.equipmentChangeFlags[static_cast<std::size_t>(slot.position())]);
        }
    }
}

}  // namespace ostinato::cartridge
