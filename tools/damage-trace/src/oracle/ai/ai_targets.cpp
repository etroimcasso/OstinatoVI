// The cartridge's script targets and conditions run over a battle.

#include "oracle/damage_oracle.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "retropp/memory_region.h"

#include "data/ai_script_bytes.h"
#include "battle/ai_conditions.h"
#include "battle/ai_targets.h"
#include "battle/attack.h"
#include "battle/battle_inventory.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "data/ai_scripts.h"
#include "game/battle_switches.h"

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace cartridge::detail;

namespace {

// The script reader's cells: the four bytes of the step it is at (the step's command, then a
// condition's number and two operands), whether the run is restricted (one byte, 0 when it is not),
// the run's targets and the targets it started with.
constexpr std::uint32_t kAiStep = kWorkRam + 0x3A2C;
// The step command a condition goes out as.
constexpr std::uint8_t kAiConditionStep = 0xFC;

std::optional<battle::BattlerSlot> slotAt(std::uint8_t value) {
    if (value >= kTopBit) {
        return std::nullopt;
    }
    return battle::BattlerSlot::fromIndex(value / 2);
}
}  // namespace

std::optional<battle::BattlerSlot> DamageOracle::readTargetingTarget(battle::BattlerSlot actor) {
    return slotAt(readByte(kTargetingTarget + slotIndex(actor)));
}

AiTargetsResult DamageOracle::aiTargets(const AiScenario& scenario, AiTarget target, bool reachableOnly) {
    writeAiCells(scenario);
    std::uint8_t status = 0;
    const std::uint8_t entry = reachableOnly ? kByteWideStatus : static_cast<std::uint8_t>(kByteWideStatus | kCarryBit);
    call([&] {
        status = routines_.checkAiTarget(ai_bytes::target(target), slotIndex(scenario.actor), entry, kBattleDataBank,
                                kBattleDirectPage);
    });
    return AiTargetsResult{.targets = setOf(readWord(kTargets)),
                           .any = (status & kCarryBit) != 0,
                           .targetingTarget = readTargetingTarget(scenario.actor),
                           .rngPosition = readByte(kRngPosition)};
}

AiConditionResult DamageOracle::aiCondition(const AiScenario& scenario, const AiCondition& condition) {
    writeAiCells(scenario);
    const ai_bytes::ConditionBytes bytes = ai_bytes::condition(condition);
    const std::array<std::uint8_t, 4> step{kAiConditionStep, bytes.number, bytes.first, bytes.second};
    writeBytes(retropp::MemoryRegion{.at = kAiStep, .size = static_cast<std::uint32_t>(step.size())}, step);
    std::uint8_t status = 0;
    call([&] {
        status = routines_.aiConditions.at(bytes.number)(slotIndex(scenario.actor), kByteWideStatus, kBattleDataBank,
                                                kBattleDirectPage);
    });
    return AiConditionResult{.holds = (status & kCarryBit) != 0,
                             .targets = setOf(readWord(kAiTargets)),
                             .restricted = readByte(kAiRestricted) != 0,
                             .targetingTarget = readTargetingTarget(scenario.actor),
                             .rngPosition = readByte(kRngPosition)};
}

}  // namespace ostinato::trace
