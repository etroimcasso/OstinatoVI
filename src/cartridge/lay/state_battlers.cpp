// Each battler's clocks, counters and own cells, laid into the cells as the cartridge holds them: the
// ATB gauge and its rate, the advance wait and its counter, the status timers, the damage-over-time
// beat and multiplier, the Morph gauge and the condemned count, the speed, the equipment's statuses
// and relics, the run's progress, the experience, the dance and the name it is listed under.

#include "cartridge/lay/state_layer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "game/configuration.h"
#include "ostinato/item_id.h"
#include "ostinato/status_id.h"

#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/shown_party.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace detail;

namespace {
// A word naming no monster.
constexpr std::uint16_t kNoName = 0xFFFF;
// A dance not chosen.
constexpr std::uint8_t kNoDance = 0xFF;
// The equipment's statuses the cells hold: statuses 2 and 3 (StatusSet's second and third bytes).
constexpr std::size_t kStatus2Byte = 1;
constexpr std::size_t kStatus3Byte = 2;
// The equipment's third status byte holds Float in its first bit.
constexpr std::uint8_t kFloatAsStatus3Bit = 0x01;
}  // namespace

void StateLayer::layBattlersAsTheCartridgeHoldsIt(const battle::BattleState& state) {
    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);

        layWordAsTheCartridgeHoldsIt(kGauge + at, battler.gauge.counter);
        layByteAsTheCartridgeHoldsIt(kAdvanceWaitDuration + at, battler.advanceWait.value_or(kNoAdvanceWait));
        layWordAsTheCartridgeHoldsIt(kAdvanceWaitCounter + at, battler.advanceWaitCounter);
        layWordAsTheCartridgeHoldsIt(kAtbRateCell + at, battler.atbRate);
        layByteAsTheCartridgeHoldsIt(kStatusTimer + at, battler.statusTimer);
        layByteAsTheCartridgeHoldsIt(kStatusTimerStep + at, battler.statusTimerStep);
        layByteAsTheCartridgeHoldsIt(kDamageOverTimePhase + at, battler.damageOverTimePhase);
        layByteAsTheCartridgeHoldsIt(kMorphGauge + at, battler.morphGauge);
        layByteAsTheCartridgeHoldsIt(kCondemnedNumber + at, battler.condemnedNumber);
        layByteAsTheCartridgeHoldsIt(kSpeed + at, battler.speed);
        layByteAsTheCartridgeHoldsIt(kSpeedAgain + at,
                                     battle::BattlerSlot::fromIndex(static_cast<int>(i)).isMonster() ? 0 : battler.speed);
        layByteAsTheCartridgeHoldsIt(kRunProgress + at, static_cast<std::uint8_t>(battler.runProgress));
        layByteAsTheCartridgeHoldsIt(kRunFactor + at, battler.runFactor);
        layWordAsTheCartridgeHoldsIt(kExperience + at, battler.experience);
        layByteAsTheCartridgeHoldsIt(kPoisonMultiplier + at, static_cast<std::uint8_t>(battler.poisonMultiplier));
        layByteAsTheCartridgeHoldsIt(kDanceDanced + at, battler.dance ? static_cast<std::uint8_t>(*battler.dance) : kNoDance);
        layWordAsTheCartridgeHoldsIt(kNameShownAs + at,
                                     battler.nameGroup ? static_cast<std::uint16_t>(*battler.nameGroup) : kNoName);

        // The statuses a battler's equipment word keeps on it: a party member's equipment's (UpdateEquipBattle
        // :6774-6776); a monster's second and third innate status bytes, ORed in as it is loaded (LoadRageProp
        // :7536-7538) and kept by its slot through a formation change, the next monster's ORed over them; an
        // empty slot's the start's zero fill (InitBattle :6056-6060). Float, which an item grants and a
        // monster's flying flag stands for as the third status byte's first bit, stays in that bit of the
        // cell (UpdateEquipBattle :6775-6776), where the immunities read it as Float (UpdateImmuneStatus
        // :6390-6394).
        const std::uint8_t status3 =
            static_cast<std::uint8_t>((battler.equipmentStatuses.bytes[kStatus3Byte] & ~kFloatAsStatus3Bit) |
                                      (battler.equipmentStatuses.has(StatusId::FLOAT) ? kFloatAsStatus3Bit : 0));
        layByteAsTheCartridgeHoldsIt(kEquipmentStatus23 + at, battler.equipmentStatuses.bytes[kStatus2Byte]);
        layByteAsTheCartridgeHoldsIt(kEquipmentStatus23 + at + 1, status3);
        // A battler with no party member in it wears no relic: its relic cells hold the start's zero fill,
        // which no field determines.
        if (battler.actor) {
            layByteAsTheCartridgeHoldsIt(kRelics + at, static_cast<std::uint8_t>(battler.relics[0]));
            layByteAsTheCartridgeHoldsIt(kRelics + at + 1, static_cast<std::uint8_t>(battler.relics[1]));
        } else {
            leaveOut(kRelics + at, 2);
        }
    }

    // The party block's parts the battle program writes: the graphics index (none, the fill, for a slot no record
    // match reached and no Moogle Suit refreshed), and the name and the actor of the record a match found, the fill
    // where none did. And two the graphics program keeps: the row the picture shows the member in
    // (Battler::backRowShown), 1 for the back row as the sheets' load leaves it, toggled by the Row command's animation
    // and by R. Polarity's for each party member it was aimed at, both toggled as the script plays; and the place flag, 1 where the scene stands the slot on a cast place (BattleState::castPlaces). The two,
    // with the slots with graphics and the slot shown as an enemy, are compared with the port's state at the start and at
    // a step, and with themselves across a routine (layByteTheGraphicsProgramKeeps()).
    std::uint8_t withGraphics = 0;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& member = state.at(battle::BattlerSlot::character(position));
        const std::uint32_t block = kPartyBlock + static_cast<std::uint32_t>(position) * kPartyBlockBytes;
        layByteAsTheCartridgeHoldsIt(block, member.graphics ? static_cast<std::uint8_t>(*member.graphics) : kPartyBlockFill);
        if (member.graphics) {
            withGraphics = static_cast<std::uint8_t>(withGraphics | 1u << position);
        }
        layByteTheGraphicsProgramKeeps(block + kPartyBlockRow, member.backRowShown ? kPartyBlockBackRow : 0);
        layByteTheGraphicsProgramKeeps(block + kPartyBlockPlaced,
                                       state.castPlaces[static_cast<std::size_t>(position)] ? 1 : 0);
        std::array<std::uint8_t, kPartyBlockNameBytes> name{};
        name.fill(kPartyBlockFill);
        if (member.record) {
            const auto& recorded = state.party.characters[*member.record].name;
            std::copy(recorded.begin(), recorded.end(), name.begin());
        }
        layAsTheCartridgeHoldsIt(block + kPartyBlockName, name);
        layByteAsTheCartridgeHoldsIt(block + kPartyBlockActor,
                                     member.record && member.actor ? static_cast<std::uint8_t>(*member.actor)
                                                                   : kPartyBlockFill);
    }
    layByteTheGraphicsProgramKeeps(kSlotsWithGraphics, withGraphics);
    layByteAsTheCartridgeHoldsIt(kCommandWindowSetting,
                                 state.party.config.commandSet == game::CommandSet::Window ? 0 : kPartyBlockFill);
}

}  // namespace ostinato::cartridge
