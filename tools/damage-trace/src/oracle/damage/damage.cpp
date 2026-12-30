// The cartridge's damage routines run over a scenario: the base damage, the relic bonus, the
// multiplier, the per-target pass, the damage taken and shown, and the reflected attack.

#include "oracle/damage_oracle.h"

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

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"
#include "scenarios/common/report_text.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace detail;
using namespace cartridge::detail;

std::uint16_t DamageOracle::magicDamage(std::uint8_t power, std::uint8_t magicStat, std::uint8_t level) {
    writeByte(kPower, power);
    writeByte(kAttackerStat, magicStat);
    writeByte(kAttackerLevel, level);
    writeWord(kDamage, 0);
    call([&] { routines_.calcMagicDmg(0, kByteWideStatus, kBattleDataBank, kBattleDirectPage); });
    return readWord(kDamage);
}

std::uint16_t DamageOracle::calcDamage(const DamageScenario& scenario) {
    writeScenario(scenario);
    writeContext(scenario);
    call([&] { routines_.calcDmg(slotIndex(scenario.attacker), kByteWideStatus, kBattleDataBank, kBattleDirectPage); });
    trace_->returnToFrame(kTracedRoutines[0]);
    return readWord(kDamage);
}

std::uint16_t DamageOracle::relicBonus(const DamageScenario& scenario, std::uint16_t damage) {
    writeScenario(scenario);
    writeWord(kDamage, damage);
    call([&] {
        routines_.relicDmgEffect(slotIndex(scenario.attacker), kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    });
    return readWord(kDamage);
}

MultiplierResult DamageOracle::applyMultiplier(const DamageScenario& scenario) {
    writeScenario(scenario);
    std::uint16_t damage = 0;
    call([&] {
        damage = routines_.applyDmgMult(static_cast<std::uint16_t>(scenario.attack.damage), kWideAccumulatorStatus,
                               kBattleDataBank, kBattleDirectPage);
    });
    return MultiplierResult{.damage = damage, .stepsLeft = readByte(kMultiplier)};
}

TargetDamageResult DamageOracle::targetDamage(const DamageScenario& scenario, battle::BattlerSlot target) {
    writeScenario(scenario);
    writeTargetCells(scenario);
    writeContext(scenario);
    call([&] {
        routines_.calcTargetDmg(slotIndex(scenario.attacker), slotIndex(target), kWideAccumulatorStatus, kBattleDataBank,
                       kBattleDirectPage);
    });
    trace_->returnToFrame(kTracedRoutines[1]);
    return readTargetResult();
}

ApplyDamageResult DamageOracle::applyDamage(const DamageScenario& scenario) {
    writeScenario(scenario);
    writeTargetCells(scenario);
    writeApplyCells(scenario);
    writeContext(scenario);
    call([&] {
        routines_.applyAndShowDmg(slotIndex(scenario.attacker), kWideAccumulatorStatus, kBattleDataBank, kBattleDirectPage);
    });
    trace_->returnToFrame(kTracedRoutines[2]);
    return readApplyResult();
}

ApplyDamageResult DamageOracle::readApplyResult(std::size_t firstNumeralCommand, std::uint32_t firstNumeralBuffer) {
    ApplyDamageResult result = readApplyCells();
    result.shown = readNumerals(firstNumeralCommand, firstNumeralBuffer);
    return result;
}

ApplyDamageResult DamageOracle::readApplyCells() {
    ApplyDamageResult result;
    const auto entry = [](std::uint16_t word) -> std::optional<std::uint16_t> {
        if (word == kNoDamage) {
            return std::nullopt;
        }
        return word;
    };
    for (std::size_t i = 0; i < battle::kBattlerSlots; ++i) {
        const auto at = static_cast<std::uint32_t>(i * 2);
        result.hp[i] = readWord(kHp + at);
        result.mp[i] = readWord(kMp + at);
        result.statusesToSet[i] = StatusSet{{readByte(kToSet12 + at), readByte(kToSet12 + at + 1),
                                             readByte(kToSet34 + at), readByte(kToSet34 + at + 1)}};
        result.lastAttackerMark[i] = readByte(kLastAttacker + at);
        const std::uint8_t damager = readByte(kLastDamagedBy + at);
        if (damager != kNoOne) {
            result.lastDamagedBy[i] = battle::BattlerSlot::fromIndex(damager / 2);
        }
        result.enabledMagic[i] = (readByte(kToUpdate + at) & kEnabledMagicBit) != 0;
        result.ledger.taken[i] = entry(readWord(kTaken + at));
        result.ledger.healed[i] = entry(readWord(kHealed + at));
    }
    result.blackBeltEligible.characters =
        BattleSlotMask(static_cast<std::uint8_t>(~readByte(kBlackBeltTargets) & kPartyBits));
    result.missed = setOf(readWord(kMissed));
    result.golemHp = readWord(kGolemHp);
    result.weaponSpellcast = readByte(kWeaponSpellcast);
    return result;
}

std::vector<battle::DamageNumbersShown> DamageOracle::readNumerals(std::size_t firstCommand,
                                                                   std::uint32_t firstBuffer) {
    const auto numeral = [](battle::BattlerSlot slot, std::uint16_t word) {
        return battle::DamageNumber{.target = slot,
                                    .amount = static_cast<std::uint16_t>(word & kAmountBits),
                                    .miss = (word & kMissMark) != 0,
                                    .heals = (word & kHealMark) != 0};
    };
    std::vector<battle::DamageNumbersShown> shown;
    const std::uint8_t end = readByte(kQueueEnd);
    if (end == 0) {
        return shown;
    }
    const std::vector<std::uint8_t> queue = machine_.read(retropp::MemoryRegion{.at = kQueue, .size = end});
    std::uint32_t buffers = firstBuffer;
    for (std::size_t at = firstCommand * kQueueCommandSize; at + kQueueCommandSize <= queue.size();
         at += kQueueCommandSize) {
        const std::uint8_t id = queue[at];
        if (id == kEveryNumeral) {
            battle::DamageNumbersShown together{.wait = battle::DamageNumberWait::UntilGone};
            const std::uint32_t buffer = kNumeralBuffer + kNumeralBufferSize * buffers++;
            for (int index = battle::kBattlerSlots - 1; index >= 0; --index) {
                const std::uint16_t word = readWord(buffer + static_cast<std::uint32_t>(index * 2));
                if (word != kNoDamage) {
                    together.numbers.push_back(numeral(battle::BattlerSlot::fromIndex(index), word));
                }
            }
            shown.push_back(std::move(together));
            continue;
        }
        if (id != kOneNumeral) {
            throw std::runtime_error("the apply-and-show routine wrote a command that is not a numeral: " +
                                     std::to_string(id));
        }
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(queue[at + 1]);
        const auto word = static_cast<std::uint16_t>(queue[at + 2] | queue[at + 3] << 8);
        // One pass shows its battlers last slot first, so a slot no lower than the one before begins
        // the second pass.
        const bool continues = !shown.empty() && shown.back().wait == battle::DamageNumberWait::CarryOn &&
                               !shown.back().numbers.empty() &&
                               shown.back().numbers.back().target.index() > slot.index();
        if (!continues) {
            shown.push_back(battle::DamageNumbersShown{.wait = battle::DamageNumberWait::CarryOn});
        }
        shown.back().numbers.push_back(numeral(slot, word));
    }
    return shown;
}

ReflectedAttackResult DamageOracle::reflectedAttack(const DamageScenario& scenario) {
    writeScenario(scenario);
    writeTargetCells(scenario);
    writeApplyCells(scenario);
    writeAimCells(scenario);
    call([&] {
        routines_.calcReflectDmg(maskOf(scenario.attack.params.reflectedOff), slotIndex(scenario.attacker),
                        kWideAccumulatorStatus, kBattleDataBank, kBattleDirectPage);
    });
    return readReflectResult();
}

ReflectedAttackResult DamageOracle::readReflectResult() {
    ReflectedAttackResult result;
    result.applied = readApplyResult(1, 0);
    const auto slotByte = [](std::uint8_t value) -> std::optional<battle::BattlerSlot> {
        if (value == kNoOne) {
            return std::nullopt;
        }
        return battle::BattlerSlot::fromIndex(value / 2);
    };
    for (std::size_t i = 0; i < battle::kBattlerSlots; ++i) {
        const auto at = static_cast<std::uint32_t>(i * 2);
        result.statusesToClear[i] = StatusSet{{readByte(kToClear12 + at), readByte(kToClear12 + at + 1),
                                               readByte(kToClear34 + at), readByte(kToClear34 + at + 1)}};
        result.lastHitBy[i] = slotByte(readByte(kLastHitCommandBy + at));
    }
    const std::vector<std::uint8_t> command = machine_.read(retropp::MemoryRegion{.at = kQueue, .size = kQueueCommandSize});
    const std::vector<std::uint8_t> block =
        machine_.read(retropp::MemoryRegion{.at = kParamsBlocks + kParamsBlockSize, .size = kParamsBlockSize});
    result.shownAs = bounceText(command, block);
    result.damage = readWord(kDamage);
    result.canBeCritical = (readByte(kFirstAttackFlags) & kCannotBeCriticalBit) == 0;
    const std::uint8_t hits = readByte(kExtraHits);
    if (hits != kNoHitsToCome) {
        result.extraHits = hits + 1;
    }
    result.golemBlocked = slotByte(readByte(kGolemBlock));
    result.interceptorBlocked = slotByte(readByte(kInterceptorBlock));
    result.rngPosition = readByte(kRngPosition);
    return result;
}

TargetDamageResult DamageOracle::readTargetResult() {
    TargetDamageResult result;
    const auto entry = [](std::uint16_t word) -> std::optional<std::uint16_t> {
        if (word == kNoDamage) {
            return std::nullopt;
        }
        return word;
    };
    for (std::size_t i = 0; i < battle::kBattlerSlots; ++i) {
        const auto at = static_cast<std::uint32_t>(i * 2);
        result.ledger.taken[i] = entry(readWord(kTaken + at));
        result.ledger.healed[i] = entry(readWord(kHealed + at));
        const auto readStatuses = [&](std::uint32_t first12, std::uint32_t first34) {
            return StatusSet{{readByte(first12 + at), readByte(first12 + at + 1), readByte(first34 + at),
                              readByte(first34 + at + 1)}};
        };
        result.statusesToSet[i] = readStatuses(kToSet12, kToSet34);
        result.statusesToClear[i] = readStatuses(kToClear12, kToClear34);
        result.controlled[i] = (readByte(kController + at) & kWaitingBit) == 0;
        result.lastAttackerMark[i] = readByte(kLastAttacker + at);
    }
    result.stepsLeft = readByte(kMultiplier);
    result.secondary = readByte(kSecondary);
    const std::vector<std::uint8_t> place = machine_.read(retropp::MemoryRegion{.at = kQueue, .size = kQueueCommandSize});
    if (std::any_of(place.begin(), place.end(), [](std::uint8_t b) { return b != kUnwritten; })) {
        result.animationRewrittenWith = place[kQueueCommandSize - 1];
    }
    result.rngPosition = readByte(kRngPosition);
    return result;
}

}  // namespace ostinato::trace
