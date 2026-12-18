// The cells the damage routines read, laid from a battle and the attack being worked out: the attack's record and
// its context, the per-target pass's cells, the damage to take and show, and the aim.

#include "cartridge/lay/state_layer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/attack.h"
#include "battle/battle_hooks.h"
#include "battle/battle_inventory.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/damage.h"
#include "battle/items_obtained.h"
#include "data/attack_properties.h"
#include "game/character_record.h"
#include "ostinato/status_set.h"

#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

namespace {

constexpr std::uint8_t kNotQuiet = 0xFF;

// Damage modification on and off; a link or block that names no one; a ledger entry with nothing in it.
constexpr std::uint8_t kOn = 0xFF;
}  // namespace

void StateLayer::writeApplyCells(const DamageScenario& scenario) {
    const battle::BattleState& state = scenario.state;
    const battle::AttackInFlight& attack = scenario.attack;
    writeInFlightWord(kMissed, maskOf(attack.scratch.missed));
    writeWord(kInvincible, maskOf(state.invincible));
    writeWord(kGolemHp, state.golemHp);
    writeInFlightByte(kWeaponSpellcast, attack.scratch.weaponSpellcast.raw);
    writeByte(kBlackBeltTargets, static_cast<std::uint8_t>(~state.scratch.blackBeltEligible.characters.bits));
    writeInFlightByte(kQueueEnd, 0);
    writeInFlightByte(kNumeralBufferCount, 0);
    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(static_cast<int>(i));
        writeWord(kBattlerBit + at, maskOf(battle::BattlerSet::of(slot)));
        writeWord(kToUpdate + at, battler.pendingUpdates.enabledMagic ? kEnabledMagicBit : 0);
        writeByte(kLastDamagedBy + at,
                  battler.lastDamagedBy ? static_cast<std::uint8_t>(slotIndex(*battler.lastDamagedBy)) : kNoOne);
    }
}

void StateLayer::writeAimCells(const DamageScenario& scenario) {
    const battle::BattleState& state = scenario.state;
    const battle::AttackInFlight& attack = scenario.attack;
    const battle::AimingRules& rules = attack.rules;
    std::uint8_t aiming = 0;
    aiming |= rules.noCharacterTargets ? 0x80 : 0;
    aiming |= rules.randomTarget ? 0x40 : 0;
    aiming |= rules.fallBackToEarlierTargets ? 0x20 : 0;
    aiming |= rules.reflected ? 0x10 : 0;
    aiming |= rules.mayTargetTheFallen ? 0x08 : 0;
    aiming |= rules.keepTargetsThatAreGone ? 0x04 : 0;
    aiming |= rules.opposingSideOnly ? 0x02 : 0;
    aiming |= rules.excludeAttacker ? 0x01 : 0;
    writeInFlightByte(kAimingRules, aiming);
    writeInFlightWord(kTargets, maskOf(attack.targets));
    writeInFlightByte(kAimFlags, attack.scratch.aimExactly ? kAimExactlyBit : 0);
    writeInFlightWord(kEarlierTargets, maskOf(attack.scratch.earlierTargets));
    battle::BattlerSet enemies;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        if (state.at(battle::BattlerSlot::character(position)).actsAsEnemy) {
            enemies.add(battle::BattlerSlot::character(position));
        }
    }
    writeWord(kEnemyCharacters, maskOf(enemies));
    writeByte(kBattleType, static_cast<std::uint8_t>(state.battleType));
    writeByte(kPincerFirstSide, state.pincerSides[0].bits);
    writeByte(kPincerSecondSide, state.pincerSides[1].bits);

    // The reach check's four cells, written so that what they leave between them is the port's own
    // reachable set: on the field and counted in the battle, not hidden from aiming by its AI, and
    // for a party member not seized.
    battle::BattlerSet seized;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        if (state.at(battle::BattlerSlot::character(position)).seizedBy) {
            seized.add(battle::BattlerSlot::character(position));
        }
    }
    writeByte(kReachMonsters, 0xFF);
    writeByte(kReachCharacters, static_cast<std::uint8_t>(~seized.characters.bits));
    writeWord(kReachFirst, maskOf(state.targetableOrPresent & state.countedInBattle));
    writeWord(kReachSecond, static_cast<std::uint16_t>(~maskOf(state.aiUntargetable)));
    writeByte(kCountersEnabled, state.scratch.countersEnabled ? kCountersOn : 0);
    writeInFlightByte(kReachKeepsAway, attack.scratch.awayFromTheFieldUnreachable ? kAwayUnreachable : 0);
    writeWord(kAwayFromTheField, maskOf(state.awayFromTheField));

    writeInFlightByte(kTargetCount, static_cast<std::uint8_t>(attack.scratch.targetCount));
    writeInFlightByte(kQuietMisses, attack.scratch.quietMisses ? 0 : kNotQuiet);
    writeInFlightWord(kHitInTheBack, maskOf(attack.scratch.hitInTheBack));
    writeInFlightByte(kQueuedCommand, static_cast<std::uint8_t>(attack.queuedCommand));
    writeInFlightByte(kLastSpell, attack.scratch.lastSpell ? static_cast<std::uint8_t>(*attack.scratch.lastSpell) : kNoOne);
    writeInFlightByte(kLastItem, attack.scratch.lastItem ? static_cast<std::uint8_t>(*attack.scratch.lastItem) : kNoOne);
    writeByte(kExtraHits, state.extraHits ? static_cast<std::uint8_t>(*state.extraHits - 1) : kNoHitsToCome);
    // The block before the bounce's: the frame's own, whose attacker is the caster.
    writeInFlightByte(kNextParamsBlock, kParamsBlockSize);
    writeInFlightByte(kParamsBlocks + 1, static_cast<std::uint8_t>(scenario.attacker.index()));

    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        writeByte(kOnTheField + at, battler.present ? 1 : 0);
        writeByte(kCharmedBy + at, battler.charmedBy ? static_cast<std::uint8_t>(slotIndex(*battler.charmedBy)) : kNoOne);
        writeByte(kStamina + at, battler.stamina);
        writeByte(kEvadeAndMagicBlock + at, battler.evadeFactor);
        writeByte(kEvadeAndMagicBlock + at + 1, battler.magicBlockFactor);
        writeByte(kBlockGraphics + at, battler.physicalBlockGraphics.bits);
        writeByte(kBlockGraphics + at + 1, battler.magicBlockGraphics.bits);
        writeByte(kRetort + at, battler.triggers.retort ? 1 : 0);
        const battle::LastHits& last = battler.lastHit;
        const auto by = [](const auto& hit) {
            return hit ? static_cast<std::uint8_t>(slotIndex(hit->by)) : kNoOne;
        };
        writeByte(kLastHitCommandBy + at, by(last.command));
        writeByte(kLastHitCommand + at, last.command ? static_cast<std::uint8_t>(last.command->with) : kNoOne);
        writeByte(kLastHitSpellBy + at, by(last.spell));
        writeByte(kLastHitSpell + at, last.spell ? static_cast<std::uint8_t>(last.spell->with) : kNoOne);
        writeByte(kLastHitItemBy + at, by(last.item));
        writeByte(kLastHitItem + at, last.item ? static_cast<std::uint8_t>(last.item->with) : kNoOne);
        writeByte(kLastHitElementBy + at, by(last.element));
        writeByte(kLastHitElement + at, last.element ? last.element->with.bits : 0);
    }
}

void StateLayer::writeTargetCells(const DamageScenario& scenario) {
    const battle::AttackInFlight& attack = scenario.attack;
    const battle::BattleState& state = scenario.state;
    writeInFlightByte(kEffect, static_cast<std::uint8_t>(attack.effect.index() * 2));
    std::uint8_t first = kAttackFlagsAtStart;
    if (!attack.drainCapped) {
        first &= static_cast<std::uint8_t>(~kDrainCappedBit);
    }
    if (attack.canBeCritical) {
        first &= static_cast<std::uint8_t>(~kCannotBeCriticalBit);
    }
    writeInFlightByte(kFirstAttackFlags, first);
    writeInFlightByte(kAnimationCommand, kShowAnimationCommand);
    writeInFlightByte(kCommand, static_cast<std::uint8_t>(attack.command));
    writeInFlightByte(kAttackIndex, static_cast<std::uint8_t>(attack.attack));
    writeInFlightByte(kSecondary, attack.secondary);
    writeByte(kRngPosition, state.rng.position());
    writeInFlightByte(kDamageModification, attack.scratch.damageModification ? kOn : 0);
    const auto blockByte = [](const std::optional<battle::BattlerSlot>& slot) {
        return slot ? static_cast<std::uint8_t>(slotIndex(*slot)) : kNoOne;
    };
    writeInFlightByte(kGolemBlock, blockByte(attack.scratch.golemBlocked));
    writeInFlightByte(kInterceptorBlock, blockByte(attack.scratch.interceptorBlocked));
    writeByte(kForcefield, state.elementsNullifiedByForcefield.bits);
    writeInFlightByte(kAnimationPlace, 0);
    writeInFlightByte(kQueueEnd, kQueueCommandSize);
    const std::array<std::uint8_t, kQueueCommandSize> unwritten{kUnwritten, kUnwritten, kUnwritten, kUnwritten};
    writeInFlightBytes(retropp::MemoryRegion{.at = kQueue, .size = kQueueCommandSize}, unwritten);

    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        writeByte(kLevel + at, battler.level);
        writeByte(kDefenses + at, battler.defense);
        writeByte(kDefenses + at + 1, battler.magicDefense);
        writeWord(kHp + at, battler.hp);
        writeWord(kMp + at, battler.mp);
        writeWord(kMaxHp + at, battler.maxHp);
        writeWord(kMaxMp + at, battler.maxMp);
        writeByte(kAbsorbedNullified + at, battler.elementsAbsorbed.bits);
        writeByte(kAbsorbedNullified + at + 1, battler.elementsNullified.bits);
        writeByte(kWeakHalved + at, battler.elementsWeak.bits);
        writeByte(kWeakHalved + at + 1, battler.elementsHalved.bits);
        std::uint8_t flags = 0;
        flags |= battler.undead ? kUndeadBit : 0;
        flags |= battler.impCritical ? kImpCriticalBit : 0;
        flags |= battler.human ? kHumanBit : 0;
        flags |= battler.nameHidden ? kNameHiddenBit : 0;
        flags |= battler.diesAtZeroMp ? kDiesAtZeroMpBit : 0;
        writeByte(kMonsterFlags + at, flags);
        std::uint8_t stance = 0;
        stance |= battler.defending ? kDefendingBit : 0;
        stance |= battler.backRow ? kBackRowBit : 0;
        stance |= battler.instantDeathProtected ? kInstantDeathProtectedBit : 0;
        writeByte(kStance + at, stance);
        const auto writeStatuses = [&](std::uint32_t first12, std::uint32_t first34, const StatusSet& set) {
            writeByte(first12 + at, set.bytes[0]);
            writeByte(first12 + at + 1, set.bytes[1]);
            writeByte(first34 + at, set.bytes[2]);
            writeByte(first34 + at + 1, set.bytes[3]);
        };
        writeStatuses(kStatus12, kStatus34, battler.status);
        writeStatuses(kToSet12, kToSet34, battler.statusesToSet);
        writeStatuses(kToClear12, kToClear34, battler.statusesToClear);
        // The controller's slot times two, with the top bit set while the link is ending.
        writeByte(kController + at, battler.controlledBy ? static_cast<std::uint8_t>(slotIndex(*battler.controlledBy) |
                                                                                    (battler.controlEnding ? kTopBit : 0))
                                                         : kNoOne);
        const std::uint8_t mark = markByte(battler);
        writeByte(kLastAttacker + at, mark);
        writeInFlightWord(kTaken + at, attack.scratch.ledger.taken[i].value_or(kNoDamage));
        writeInFlightWord(kHealed + at, attack.scratch.ledger.healed[i].value_or(kNoDamage));
    }
}

void StateLayer::writeScenario(const DamageScenario& scenario) {
    const battle::AttackInFlight& attack = scenario.attack;
    std::array<std::uint8_t, sizeof(AttackProperties)> record{};
    std::memcpy(record.data(), &attack.record, record.size());
    writeInFlightBytes(retropp::MemoryRegion{.at = kRecord, .size = static_cast<std::uint32_t>(record.size())}, record);
    writeInFlightByte(kAttackerStat, attack.attackerStat);
    writeInFlightByte(kAttackerLevel, attack.attackerLevel);
    writeInFlightWord(kDamage, static_cast<std::uint16_t>(attack.damage));
    std::uint8_t flags = kAttackFlagsAtStart;
    if (attack.twoHanded) {
        flags &= static_cast<std::uint8_t>(~kNotTwoHanded);
    }
    if (!attack.ignoreDefenseStopsMultiplier) {
        flags &= static_cast<std::uint8_t>(~kIgnoreDefenseStopsMultiplier);
    }
    if (!attack.vanishApplies) {
        flags &= static_cast<std::uint8_t>(~kVanishAppliesBit);
    }
    writeInFlightByte(kAttackFlags, flags);
    writeInFlightByte(kMultiplier, static_cast<std::uint8_t>(attack.multiplier));

    for (std::size_t i = 0; i < scenario.state.battlers.size(); ++i) {
        const battle::Battler& battler = scenario.state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        const auto first = static_cast<std::uint8_t>((battler.relicEffects1.bits & kLowSevenBits) |
                                                     (battler.relicEffects2.bits & kTopBit));
        writeByte(kRelicEffects1And3 + at, first);
        writeByte(kRelicEffects1And3 + at + 1, battler.relicEffects3.bits);
        writeByte(kRelicEffects4And5 + at, battler.relicEffects4.bits);
        writeByte(kRelicEffects4And5 + at + 1, battler.relicEffects5.bits);
    }
}

}  // namespace ostinato::cartridge
