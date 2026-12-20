// A params block and a bounce's queue command read back from the cartridge's bytes.

#include "cartridge/read/params.h"

#include <cstddef>
#include <cstdint>
#include <span>

#include "battle/battle_script.h"
#include "battle/battler_set.h"
#include "ostinato/attack_id.h"

#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using detail::setOf;

namespace {

// The bounce's block: a battler per slot, then a block per party slot, then a battler set.
constexpr std::size_t kBlockBlocks = 10;

}  // namespace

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

battle::ReflectedAttackShown reflectedShown(std::span<const std::uint8_t> command, std::span<const std::uint8_t> block) {
    battle::ReflectedAttackShown shown{.attack = static_cast<AttackId>(command[2])};
    for (std::size_t i = 0; i < battle::kBattlerSlots; ++i) {
        if (block[i] != kNoOne) {
            shown.bouncedTo[i] = battle::BattlerSlot::fromIndex(block[i]);
        }
    }
    shown.bouncesThatHit = setOf(static_cast<std::uint16_t>(block[kBlockSet] | block[kBlockSet + 1] << 8));
    for (std::size_t i = 0; i < battle::kPartySlots; ++i) {
        shown.blocks[i] = static_cast<battle::BlockShown>(block[kBlockBlocks + i]);
    }
    return shown;
}

battle::ScatteredHitsShown scatteredShown(std::span<const std::uint8_t> command, std::span<const std::uint8_t> block) {
    battle::ScatteredHitsShown shown{.attack = static_cast<AttackId>(command[2])};
    for (int i = battle::kBattlerSlots - 1; i >= 0; --i) {
        if (block[static_cast<std::size_t>(i)] != kNoOne) {
            shown.targets.push_back(battle::BattlerSlot::fromIndex(block[static_cast<std::size_t>(i)]));
        }
    }
    const battle::BattlerSet set = setOf(static_cast<std::uint16_t>(block[kBlockSet] | block[kBlockSet + 1] << 8));
    for (int index = 0; index < battle::kBattlerSlots; ++index) {
        if (set.has(battle::BattlerSlot::fromIndex(index))) {
            shown.attacker = battle::BattlerSlot::fromIndex(index);
        }
    }
    return shown;
}

}  // namespace ostinato::cartridge
