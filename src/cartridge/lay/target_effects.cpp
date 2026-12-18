// The cells a special effect on one target reads, laid from a battle and the attack.

#include "cartridge/lay/state_layer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/attack.h"
#include "battle/battle_hooks.h"
#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "battle/target_effects.h"
#include "data/ai_scripts.h"
#include "data/attack_properties.h"
#include "data/formations.h"
#include "ostinato/attack_id.h"
#include "ostinato/monster_id.h"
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

void StateLayer::writeTargetEffectCells(const DamageScenario& scenario) {
    const battle::BattleState& state = scenario.state;
    const battle::AttackInFlight& attack = scenario.attack;
    constexpr std::size_t kFormationFlagsByte = 1;
    writeByte(kFormationFlags, formationBytesAsTheBattleKeepsThem(state)[kFormationFlagsByte]);
    writeByte(kHoldingItem, state.holdingItem.characters.bits);
    writeByte(kEngulfed, state.engulfed.characters.bits);
    writeByte(kTakenFromTheParty, state.takenFromTheParty.characters.bits);
    writeByte(kPartyLeft, state.partyLeft.characters.bits);
    writeByte(kMonstersFallen, state.monstersFallen.monsters.bits);
    writeWord(kFlippedSet, maskOf(state.flippedByControl));
    writeByte(kZingerMonster, slotByte(state.heldByZinger));
    writeByte(kZingerSwallowed, slotByte(state.swallowedByZinger));
    writeInFlightByte(kSketched, attack.scratch.sketch ? static_cast<std::uint8_t>(slotIndex(attack.scratch.sketch->monster)) : kNoOne);
    writeInFlightByte(kMessageItem, attack.scratch.messageItem ? static_cast<std::uint8_t>(*attack.scratch.messageItem) : kNoOne);
    std::array<std::uint8_t, 3> amount{};
    writeThreeBytes(amount, attack.scratch.messageAmount.value_or(0));
    writeInFlightBytes(retropp::MemoryRegion{.at = kMessageAmount, .size = 3}, amount);
    writeInFlightByte(kShownWithoutTargets, attack.scratch.hideWithoutTargets ? 0 : kShownBit);

    // The script's queue holds the attack's own animation, put there by the frame; a rewrite of it
    // shows on either side.
    writeInFlightByte(kAnimationPlace, 0);
    writeInFlightByte(kQueueEnd, kQueueCommandSize);
    const std::array<std::uint8_t, kQueueCommandSize> unwritten{kUnwritten, kUnwritten, kUnwritten, kUnwritten};
    writeInFlightBytes(retropp::MemoryRegion{.at = kQueue, .size = kQueueCommandSize}, unwritten);

    // Every list empty; then each battler's waiting commands, handed slots from the top down as the
    // battle hands them out.
    std::array<std::uint8_t, kActionSlots> free{};
    free.fill(kFreeSlot);
    writeBytes(retropp::MemoryRegion{.at = kActionNext, .size = kActionSlots}, free);
    writeByte(kFirstImmediateAction, kFreeSlot);
    std::uint8_t next = kActionSlots - 1;
    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        std::uint8_t head = kFreeSlot;
        std::optional<std::uint8_t> previous;
        for (const battle::Action& action : battler.actions) {
            const auto* command = std::get_if<battle::CommandAction>(&action);
            if (command == nullptr) {
                continue;
            }
            const std::uint8_t slot = next--;
            const auto word = static_cast<std::uint32_t>(slot) * 2;
            writeWord(kActionCommand + word, static_cast<std::uint16_t>(static_cast<std::uint8_t>(command->command) |
                                                                        static_cast<std::uint8_t>(command->attack) << 8));
            writeWord(kActionTargets + word, maskOf(command->targets));
            writeWord(kActionMp + word, command->mpCost);
            writeByte(kActionNext + slot, slot);
            if (previous) {
                writeByte(kActionNext + *previous, slot);
            } else {
                head = slot;
            }
            previous = slot;
        }
        writeByte(kFirstAction + at, head);
    }

    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(static_cast<int>(i));
        writeByte(kControlling + at, linkByte(battler.controlling, battler.controlEnding));
        writeByte(kController + at, linkByte(battler.controlledBy, battler.controlEnding));
        writeByte(kSeizedBy + at, slotByte(battler.seizedBy));
        writeByte(kCharming + at, slotByte(battler.charming));
        writeByte(kBodyguard + at, slotByte(battler.bodyguard));
        writeByte(kGuarding + at, slotByte(battler.guarding));
        writeByte(kItemInHand + at, battler.itemInHand ? static_cast<std::uint8_t>(*battler.itemInHand) : kNoOne);
        writeByte(kTargetingTarget + at, slotByte(battler.targetingTarget));
        writeByte(kAiVariable + at, battler.aiVariable);
        writeByte(kRareSteal + at, static_cast<std::uint8_t>(battler.rareSteal));
        writeByte(kCommonSteal + at, static_cast<std::uint8_t>(battler.commonSteal));
        writeByte(kMetamorph + at, battler.metamorph.packed);
        writeWord(kMonsterIndex + at, static_cast<std::uint16_t>(battler.monster.value_or(MonsterId{})));
        writeByte(kAnchorCell + at, battler.airAnchored ? 0 : kNotAnchoredBit);
        writeByte(kMoreTriggers + at, triggersByte(battler.triggers));
        if (slot.isCharacter()) {
            const auto place = kControlMenus + static_cast<std::uint32_t>(slot.position()) * kControlMenuSize;
            for (std::size_t row = 0; row < battler.controlMenu.size(); ++row) {
                const battle::ControlMenuEntry& entry = battler.controlMenu[row];
                const auto first = place + static_cast<std::uint32_t>(row) * kControlRowSize;
                writeByte(first, static_cast<std::uint8_t>(entry.attack));
                writeByte(first + 1, entry.castable ? 0 : kUncastableBit);
                writeByte(first + 2, entry.targeting.bits);
            }
        }
    }
}

}  // namespace ostinato::cartridge
