// The field's cells a battle's start reads, laid from what the field hands the battle.

#include "cartridge/lay/state_layer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_inventory.h"
#include "battle/battle_layout.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "data/battle_tables.h"
#include "data/formations.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/game_version.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"
#include "ostinato/wallpaper_id.h"

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/battle/menu_queue.h"
#include "cartridge/cells/battle/shown_party.h"
#include "cartridge/cells/battle/field.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

namespace {

}  // namespace

void StateLayer::writeStartScenario(const StartScenario& scenario) {
    const battle::BattleStart& start = scenario.start;
    const game::Party& party = scenario.cells.party;
    cells_.forgetWhatWasLaidPastTheBattlesCells();
    writeParty(scenario.cells);
    // What the field leaves the battle besides the party: the z-level ExecBattle loads, the byte below the first
    // record, the monsters' byte of the targets being made, and what lies past the party's records.
    writeByte(kPartyZLevel, start.partyZLevel);
    writeByte(kBelowTheRecordsActor, start.actorBelowTheRecords);
    writeByte(kTargets + 1, start.targetsMonstersByteAtEntry);
    writeByte(kActionTargets + 2 * (kActionSlots - 1), start.topSlotTargetsAtEntry.characters.bits);
    writeByte(kActionTargets + 2 * (kActionSlots - 1) + 1, start.topSlotTargetsAtEntry.monsters.bits);
    writePastTheRecords(start.pastTheRecords);
    writeByte(kPartyPlayed, party.currentParty);
    for (std::size_t slot = 0; slot < game::kInventorySlots; ++slot) {
        writeByte(kFieldItems + static_cast<std::uint32_t>(slot), static_cast<std::uint8_t>(party.inventory[slot].item));
        writeByte(kFieldQuantities + static_cast<std::uint32_t>(slot), party.inventory[slot].quantity);
    }
    std::array<std::uint8_t, 3> steps{};
    writeThreeBytes(steps, party.steps);
    writeBytes(retropp::MemoryRegion{.at = kSteps, .size = 3}, steps);
    writeByte(kSaveHours, party.playTimeAtLastSave.hours);
    writeByte(kSaveMinutes, party.playTimeAtLastSave.minutes);
    writeByte(kSaveSeconds, party.playTimeAtLastSave.seconds);
    writeBytes(retropp::MemoryRegion{.at = kFieldSwitches, .size = game::kBattleVariables}, scenario.switches.variables);

    writeWord(kFieldFormation, start.formation.raw);
    writeByte(kFieldBackground, static_cast<std::uint8_t>(start.background));
    writeByte(kByteAfterTheBackgroundCell, start.byteAfterTheBackground);
    writeByte(kFieldFlags, start.fieldFlags.bits);
    writeBytes(retropp::MemoryRegion{.at = kBytesAfterTheFieldFlagsCell, .size = battle::kBytesAfterTheFieldFlags},
               start.bytesAfterTheFieldFlags);
    writeByte(kFieldEquipmentEffectsCell, start.fieldEquipmentEffects.bits);
    const std::uint8_t story = readByte(kStoryFlags);
    writeByte(kStoryFlags, static_cast<std::uint8_t>(start.gauRecruited ? story | kGauRecruitedBit
                                                                        : story & ~kGauRecruitedBit));
    const std::uint8_t available = readByte(kAvailableCharacters);
    writeByte(kAvailableCharacters, static_cast<std::uint8_t>(start.shadowAvailable ? available | kShadowAvailableBit
                                                                                    : available & ~kShadowAvailableBit));
    writeByte(kPlayClockFrames, start.playTimeFrames);
    writeByte(kFrameCounter, start.frameCount);
    writeByte(kAboveRngPosition, scenario.byteAboveRngPosition);
    writeItemsObtainedTail(start.itemsObtainedTail);

    if (start.colosseum) {
        writeByte(kColosseumWager, static_cast<std::uint8_t>(start.colosseum->wager));
        writeByte(kColosseumOpponent, static_cast<std::uint8_t>(start.colosseum->opponent));
        writeByte(kColosseumPrize, static_cast<std::uint8_t>(start.colosseum->prize));
        writeByte(kColosseumFighter, static_cast<std::uint8_t>(start.colosseum->fighter));
    } else {
        std::array<std::uint8_t, kFinalBattleLineSize> line{};
        line.fill(kEndOfLine);
        for (std::size_t i = 0; i < start.finalBattleOrder.size() && i < line.size(); ++i) {
            line[i] = static_cast<std::uint8_t>(start.finalBattleOrder[i]);
        }
        writeBytes(retropp::MemoryRegion{.at = kFinalBattleLine, .size = kFinalBattleLineSize}, line);
    }
}

}  // namespace ostinato::cartridge
