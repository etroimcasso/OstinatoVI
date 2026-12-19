// The cartridge's special effect on the attacker run over a scenario and read back as named cells.

#include "oracle/damage_oracle.h"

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
#include "oracle/status/attacker_effects_shared.h"
#include "cartridge/lay/bytes.h"
#include "scenarios/common/report_text.h"
#include "scenarios/status/attacker_effects_shared.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace detail;
using namespace cartridge::detail;

namespace detail {

battle::AttackAnimationParams paramsFromBytes(std::span<const std::uint8_t> block) {
    battle::AttackAnimationParams params;
    params.attackerIsMonster = (block[0] & kParamsMonsterBit) != 0;
    params.noCharacterTargets = (block[0] & kParamsNoCharacterTargetsBit) != 0;
    params.castingSwirl = (block[0] & kParamsSwirlBit) != 0;
    params.dragonHorn = (block[0] & kParamsDragonHornBit) != 0;
    params.attacker = battle::BattlerSlot::fromIndex(block[1] % battle::kBattlerSlots);
    params.targets = setOf(static_cast<std::uint16_t>(block[2] | block[3] << 8));
    params.targetsHit = setOf(static_cast<std::uint16_t>(block[4] | block[5] << 8));
    params.reflectedOff = setOf(static_cast<std::uint16_t>(block[6] | block[7] << 8));
    return params;
}

battle::AttackAnimationParams frameParamsFromBytes(std::span<const std::uint8_t> block) {
    constexpr std::uint8_t kCriticalFlashBit = 0x20;
    constexpr std::uint8_t kMonsterAttackBit = 0x01;
    constexpr std::size_t kCoveredAllyByte = 8;
    constexpr std::size_t kBlocksByte = 10;
    battle::AttackAnimationParams params = paramsFromBytes(block);
    params.criticalFlash = (block[0] & kCriticalFlashBit) != 0;
    params.monsterAttack = (block[0] & kMonsterAttackBit) != 0;
    if (block[kCoveredAllyByte] != 0) {
        params.coveredAlly = battle::BattlerSlot::fromIndex(block[kCoveredAllyByte] % battle::kBattlerSlots);
    }
    for (std::size_t i = 0; i < battle::kPartySlots; ++i) {
        params.blocks[i] = static_cast<battle::BlockShown>(block[kBlocksByte + i]);
    }
    return params;
}
}  // namespace detail

AttackerEffectResult DamageOracle::attackerEffect(const DamageScenario& scenario) {
    writeScenario(scenario);
    writeTargetCells(scenario);
    writeApplyCells(scenario);
    writeStatusCells(scenario);
    writeAimCells(scenario);
    writeEffectCells(scenario);
    // The frame calls the routine with the carry its facing step (UpdateFacingDirection) leaves: set
    // after a blow by a party member in a side attack or by a monster in a pincer or a side attack.
    const battle::BattleType layout = scenario.state.battleType;
    const bool blow = scenario.attack.record.traits.has(AttackTrait::PHYSICAL);
    const bool carry = blow && (scenario.attacker.isCharacter()
                                    ? layout == battle::BattleType::Side
                                    : layout == battle::BattleType::Pincer || layout == battle::BattleType::Side);
    const auto status = static_cast<std::uint8_t>(kByteWideStatus | (carry ? kCarryBit : 0));
    call([&] { routines_.doAttackerEffect(slotIndex(scenario.attacker), status, kBattleDataBank, kBattleDirectPage); });
    trace_->returnToFrame(kTracedRoutines[5]);
    return readAttackerEffectResult();
}

AttackerEffectResult DamageOracle::readAttackerEffectResult() {
    EffectCells out;
    std::array<std::uint8_t, sizeof(AttackProperties)> bytes{};
    const std::vector<std::uint8_t> read =
        machine_.read(retropp::MemoryRegion{.at = kRecord, .size = static_cast<std::uint32_t>(bytes.size())});
    std::copy(read.begin(), read.end(), bytes.begin());
    AttackProperties record{};
    std::memcpy(&record, bytes.data(), bytes.size());
    putRecord(out, record);
    out.put("effect", readByte(kEffect) / 2);
    out.put("damage", readWord(kDamage));
    out.put("command", readByte(kCommand));
    out.put("attack", readByte(kAttackIndex));
    out.put("second value", readByte(kSecondary));
    out.put("can be critical", (readByte(kFirstAttackFlags) & kCannotBeCriticalBit) == 0);
    out.put("automatic critical", (readByte(kAttackFlags) & kAutomaticCriticalClearBit) == 0);
    out.put("swirl suppressed", (readByte(kSwirlCell) & kSwirlSuppressedBit) != 0);
    out.put("multiplier", readByte(kMultiplier));
    const std::vector<std::uint8_t> params = machine_.read(retropp::MemoryRegion{.at = kParamsFlags, .size = 8});
    out.put("params", paramsText(paramsFromBytes(params)));
    out.put("targets", std::to_string(readWord(kTargets)));
    out.put("random target", (readByte(kAimingRules) & kRandomTargetBit) != 0);
    out.put("fall back to earlier targets", (readByte(kAimingRules) & kFallBackToEarlierTargetsBit) != 0);
    out.put("other side only", (readByte(kAimingRules) & kOpposingSideBit) != 0);
    const std::uint8_t spell = readByte(kFollowUpSpell);
    out.put("spell next", spell == kNoOne ? std::string{"none"} : std::to_string(spell));
    const std::uint8_t message = readByte(kMessage);
    out.put("message", message == kNoOne ? std::string{"none"} : std::to_string(message));
    out.put("damage modification", readByte(kDamageModification) != 0);
    out.put("attacks left", readByte(kAttacksLeft));
    for (std::size_t position = 0; position < battle::kPartySlots; ++position) {
        out.put("Mind Blast pick " + std::to_string(position),
                std::to_string(readWord(kMindBlastPicks + static_cast<std::uint32_t>(position * 2))));
    }
    out.put("shown Miss", std::to_string(readWord(kMissed)));
    const std::uint8_t hits = readByte(kExtraHits);
    out.put("hits to come", hits == kNoHitsToCome ? std::string{"none"} : std::to_string(hits + 1));
    out.put("the Golem's HP", readWord(kGolemHp));
    out.put("Forcefield", readByte(kForcefield));
    out.put("end of battle", readByte(kEndOfBattleEvent) / 2);
    const std::uint8_t quickTurns = readByte(kQuickTurns);
    out.put("Quick's turns", quickTurns == kNoQuick ? std::string{"none"} : std::to_string(quickTurns));
    out.put("Quick's target", slotText(slotTimesTwo(readByte(kQuickTarget))));
    out.put("leaving", std::to_string(readWord(kLeaving)));
    out.put("turn ends", (readByte(kAimFlags) & kEndTurnBit) != 0);
    const std::vector<std::uint8_t> gil = machine_.read(retropp::MemoryRegion{.at = kGil, .size = 3});
    out.put("gil", gil[0] | gil[1] << 8 | gil[2] << 16);
    for (std::size_t i = 0; i < battle::kBattlerSlots; ++i) {
        const auto at = static_cast<std::uint32_t>(i * 2);
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(static_cast<int>(i));
        const std::string of = " of battler " + std::to_string(i);
        out.put("HP" + of, readWord(kHp + at));
        out.put("MP" + of, readWord(kMp + at));
        out.put("statuses to set" + of,
                statusesText(StatusSet{{readByte(kToSet12 + at), readByte(kToSet12 + at + 1), readByte(kToSet34 + at),
                                        readByte(kToSet34 + at + 1)}}));
        out.put("last attacker" + of, readByte(kLastAttacker + at));
        out.put("gold" + of, readWord(kGold + at));
        if (slot.isCharacter()) {
            const auto place = static_cast<std::uint32_t>(slot.position()) * kHandItemSize;
            out.put("hands' power" + of,
                    std::to_string(readByte(kHandPower + at)) + "/" + std::to_string(readByte(kHandPower + at + 1)));
            out.put("hands" + of, std::to_string(readByte(kWeaponHands + place)) + "x" +
                                      std::to_string(readByte(kWeaponHands + place + kHandQuantity)) + "/" +
                                      std::to_string(readByte(kShieldHands + place)) + "x" +
                                      std::to_string(readByte(kShieldHands + place + kHandQuantity)));
            out.put("equipment to work out" + of, readByte(kEquipmentChanged + static_cast<std::uint32_t>(slot.position())));
        }
    }
    // What the effect added to the script: the animations queued, and the params blocks after the
    // frame's own.
    out.put("script animations", readByte(kQueueEnd) / kQueueCommandSize);
    const int blocks = (readByte(kNextParamsBlock) - kParamsBlockSize) / kParamsBlockSize;
    out.put("script params blocks", blocks);
    for (int block = 0; block < blocks; ++block) {
        const std::vector<std::uint8_t> bytes = machine_.read(retropp::MemoryRegion{
            .at = kParamsBlocks + kParamsBlockSize * static_cast<std::uint32_t>(block + 1), .size = kParamsBlockSize});
        out.put("script params " + std::to_string(block), paramsText(paramsFromBytes(bytes)));
    }
    out.put("random-number position", readByte(kRngPosition));
    return AttackerEffectResult{.cells = std::move(out.cells)};
}

}  // namespace ostinato::trace
