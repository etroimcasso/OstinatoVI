// The cartridge's whole attack, and an attack on the attacker itself, run over a scenario and read
// back as named cells.

#include "oracle/damage_oracle.h"

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/attack.h"
#include "battle/battle_inventory.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "data/ai_scripts.h"
#include "game/character_record.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/monster_id.h"

#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/routines.h"
#include "oracle/status/attacker_effects_shared.h"
#include "cartridge/lay/bytes.h"
#include "scenarios/common/report_text.h"
#include "scenarios/damage/attack_shared.h"
#include "scenarios/status/attacker_effects_shared.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace detail;
using namespace cartridge::detail;

namespace {

// The frame's own cells (ExecAttack, battle/battle_main.asm:8015-8139, and the routines it calls):
// the targeting byte and the command's extra steps in direct page; the targets of the attack being
// made, the MP it costs, the name it is shown under, the command whose hands each attack loads, the
// attack re-aimed at random (negative: it is not), the battler Interceptor guards, and the attack as
// it was chosen; the battlers facing right (party members in the low byte, monsters in the high);
// Strago's slot times two; the lores the party knows and the lores seen this battle, three bytes each.

// The script's commands as the frame writes them into the queue (_c2629e, battle_main.asm:16132-16149):
// four bytes each, the command first.
constexpr std::uint8_t kNameCommand = 0x01;
constexpr std::uint8_t kMonsterNameCommand = 0x11;
constexpr std::uint8_t kPoseResetCommand = 0x0E;

}  // namespace

AttackResult DamageOracle::attack(const DamageScenario& scenario) {
    writeAttackCells(scenario);
    call([&] { routines_.execAttack(slotIndex(scenario.attacker), kByteWideStatus, kBattleDataBank, kBattleDirectPage); });
    return readAttackResult(true);
}

AttackResult DamageOracle::selfAttack(const DamageScenario& scenario) {
    writeAttackCells(scenario);
    call([&] { routines_.execSelfAttack(slotIndex(scenario.attacker), kByteWideStatus, kBattleDataBank, kBattleDirectPage); });
    return readAttackResult(true);
}

AttackResult DamageOracle::readAttackResult(bool attackCells) {
    EffectCells out;
    putApplied(out, readApplyCells());
    putStatusChanges(out, readStatusChangesResult());
    putEffectCells(out, readTargetEffectResult().cells);
    out.put("sketched", slotText(slotTimesTwo(readByte(kSketched))));
    out.put("flipped", std::to_string(readWord(kFlippedSet)));

    // The whole queue, each animation, bounce and Launcher's hits with the next params block.
    std::string script;
    const std::uint8_t end = readByte(kQueueEnd);
    const std::vector<std::uint8_t> queue = machine_.read(retropp::MemoryRegion{.at = kQueue, .size = end});
    const int blockCount = readByte(kNextParamsBlock) / kParamsBlockSize;
    int nextBlock = 0;
    const auto takeBlock = [&]() -> std::optional<std::vector<std::uint8_t>> {
        if (nextBlock >= blockCount) {
            return std::nullopt;
        }
        return machine_.read(retropp::MemoryRegion{
            .at = kParamsBlocks + kParamsBlockSize * static_cast<std::uint32_t>(nextBlock++), .size = kParamsBlockSize});
    };
    std::uint32_t buffers = 0;
    for (std::size_t at = 0; at + kQueueCommandSize <= queue.size(); at += kQueueCommandSize) {
        const std::span<const std::uint8_t> entry{queue.data() + at, kQueueCommandSize};
        const auto word = static_cast<std::uint16_t>(entry[2] | entry[3] << 8);
        const auto numeral = [](battle::BattlerSlot slot, std::uint16_t value) {
            return battle::DamageNumber{.target = slot,
                                        .amount = static_cast<std::uint16_t>(value & kAmountBits),
                                        .miss = (value & kMissMark) != 0,
                                        .heals = (value & kHealMark) != 0};
        };
        switch (entry[0]) {
        case kShowAnimationCommand: {
            script += "animation " + std::to_string(entry[1]);
            if (animationReadsItsAttack(entry[1])) {
                script += " " + std::to_string(entry[2]) + " " + std::to_string(entry[3]);
            }
            const auto block = takeBlock();
            script += block ? " | " + frameParamsText(frameParamsFromBytes(*block)) : std::string{" | no params"};
            break;
        }
        case kReflectedCommand:
        case kScatteredCommand: {
            const auto block = takeBlock();
            script += block ? bounceText(entry, *block) : "bounce " + std::to_string(entry[0]) + " | no params";
            break;
        }
        case kNameCommand:
            script += "name " + std::to_string(entry[1]) + " " + std::to_string(entry[2]);
            break;
        case kMonsterNameCommand:
            script += "monster name " + std::to_string(entry[1] | entry[2] << 8);
            break;
        case kMessageCommand:
            script += "message " + std::to_string(entry[1]);
            break;
        case kPoseResetCommand:
            script += "pose reset " + std::to_string(entry[1]);
            break;
        case kOneNumeral:
            script += "numeral " + numeralText(numeral(battle::BattlerSlot::fromIndex(entry[1] % battle::kBattlerSlots), word));
            break;
        case kEveryNumeral: {
            script += "numerals together";
            const std::uint32_t buffer = kNumeralBuffer + kNumeralBufferSize * buffers++;
            for (int index = battle::kBattlerSlots - 1; index >= 0; --index) {
                const std::uint16_t value = readWord(buffer + static_cast<std::uint32_t>(index * 2));
                if (value != kNoDamage) {
                    script += " " + numeralText(numeral(battle::BattlerSlot::fromIndex(index), value));
                }
            }
            break;
        }
        default:
            script += "command " + std::to_string(entry[0]) + " " + std::to_string(entry[1]) + " " +
                      std::to_string(entry[2]) + " " + std::to_string(entry[3]);
            break;
        }
        script += "; ";
    }
    while (const auto block = takeBlock()) {
        script += "params with no animation | " + frameParamsText(frameParamsFromBytes(*block)) + "; ";
    }
    out.put("script", script);

    putNextAttack(out, readByte(kFirstAttackFlags), readByte(kAttackFlags));
    out.put("attacks left", readByte(kAttacksLeft));
    out.put("damage modification", readByte(kDamageModification) != 0);
    out.put("re-aimed at random", (readByte(kRandomizeTargets) & kTopBit) == 0);
    out.put("quiet misses", readByte(kQuietMisses) == 0);
    out.put("away from the field unreachable", (readByte(kReachKeepsAway) & kTopBit) != 0);
    out.put("Interceptor guarding", slotText(slotTimesTwo(readByte(kInterceptorGuard))));
    if (!attackCells) {
        std::erase_if(out.cells, [](const auto& cell) { return attackOwnCell(cell.first); });
    }
    return AttackResult{.cells = std::move(out.cells)};
}

}  // namespace ostinato::trace
