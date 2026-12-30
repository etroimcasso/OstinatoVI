// The cells a battle's end reads, laid from a battle: the party, each battler's cells the win, the loss and the
// write-back read, the inventory and the items obtained; and the formation's four bytes as the battle keeps them.

#include "cartridge/lay/state_layer.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_inventory.h"
#include "battle/battle_script.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "data/ai_scripts.h"
#include "data/formations.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/game_version.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"
#include "ostinato/status_set.h"
#include "ostinato/targeting.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/lay/item_records.h"
#include "cartridge/lay/party.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

std::array<std::uint8_t, 4> formationBytesAsTheBattleKeepsThem(const battle::BattleState& state) {
    const FormationAux& aux = getFormationAux(state.formation);
    const auto flags = static_cast<std::uint8_t>((aux.flags & ~kScriptedSetupOnBit) |
                                                 (state.noVictoryFanfare ? kFanfareOffBit : 0) |
                                                 (state.scriptedSetup ? kScriptedSetupOnBit : 0));
    const std::uint8_t setup = state.scriptedSetup ? static_cast<std::uint8_t>(*state.scriptedSetup) : aux.characterAi;
    return {aux.entranceAndTypes, flags, setup, aux.audioFlags};
}

void StateLayer::writeItemsObtained(const battle::ItemsObtained& list) {
    const std::vector<std::uint8_t> bytes = recordsOf(list.entries);
    writeBytes(retropp::MemoryRegion{.at = kItemsObtainedRecords, .size = static_cast<std::uint32_t>(bytes.size())},
               bytes);
    writeByte(kItemsAdded, list.added);
    writeByte(kItemsMerged, list.merged);
}

void StateLayer::writeInventory(const std::array<battle::BattleItem, game::kInventorySlots>& inventory) {
    const std::vector<std::uint8_t> bytes = recordsOf(inventory);
    writeBytes(retropp::MemoryRegion{.at = kInventoryRecords, .size = static_cast<std::uint32_t>(bytes.size())}, bytes);
}

void StateLayer::writeInventory(const std::array<battle::ItemRecord, game::kInventorySlots>& records) {
    const std::vector<std::uint8_t> bytes = recordsOf(records);
    writeBytes(retropp::MemoryRegion{.at = kInventoryRecords, .size = static_cast<std::uint32_t>(bytes.size())}, bytes);
}

void StateLayer::writeHands(int position, const battle::ItemRecord& weaponHand, const battle::ItemRecord& shieldHand) {
    const auto place = static_cast<std::uint32_t>(position) * kHandItemSize;
    for (const auto& [at, hand] : {std::pair{kWeaponHands, &weaponHand}, std::pair{kShieldHands, &shieldHand}}) {
        writeBytes(retropp::MemoryRegion{.at = at + place, .size = static_cast<std::uint32_t>(hand->size())}, *hand);
    }
}

void StateLayer::writeWeaponHand(int position, const battle::ItemRecord& weaponHand) {
    const auto place = static_cast<std::uint32_t>(position) * kHandItemSize;
    writeBytes(retropp::MemoryRegion{.at = kWeaponHands + place, .size = static_cast<std::uint32_t>(weaponHand.size())},
               weaponHand);
}

void StateLayer::writeItemsObtainedTail(const battle::ItemsObtainedTail& tail) {
    const std::vector<std::uint8_t> bytes = recordsOf(tail);
    writeBytes(retropp::MemoryRegion{.at = kItemsObtainedTailRecords, .size = static_cast<std::uint32_t>(bytes.size())},
               bytes);
}

void StateLayer::writeEndingScenario(const EndingScenario& scenario) {
    const battle::BattleState& state = scenario.state;
    writeParty(scenario.cells);
    // What lies past the party's records is the machine's, never a compared cell of the battle's.
    if (!cells_.laysNothing()) {
        writePastTheRecords(state.pastTheRecords);
    }
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        const battle::Battler& member = state.at(slot);
        const std::uint32_t at = slotIndex(slot);
        writeWord(kBattlerBit + at, maskOf(battle::BattlerSet::of(slot)));
        writeWord(kPartyMemberBit + at, member.equipsAs.bits());
        writeByte(kItemInHand + at, member.itemInHand ? static_cast<std::uint8_t>(*member.itemInHand) : kNoOne);
        writeByte(kMorphMeterShown + at, member.morphGauge);
        // Whether the member's equipment is to be worked out again (the Item menu, Imp on or off, a Rage
        // come off, an Ogre Nix broken), and above the fourth slot's flag the windows' wallpaper.
        writeByte(kEquipmentChanged + static_cast<std::uint32_t>(position),
                  state.equipmentChangeFlags[static_cast<std::size_t>(position)]);
    }
    writeByte(kHoldingItem, state.holdingItem.characters.bits);
    writeByte(kMorphedPartyMember, state.morphedBattler ? static_cast<std::uint8_t>(slotIndex(*state.morphedBattler)) : kNoOne);
    writeWord(kMorphMeter, state.morphCounter);
    writeByte(kEndingFlags, state.menusDisabled ? kMenusClosedBit : 0);
    writeInventory(state.inventory.items);
    writeItemsObtained(state.itemsObtained);
    writeByte(kLastRecordTargeting,
              state.inventory.lastRecordTargeting ? state.inventory.lastRecordTargeting->bits : kNoRecordMadeYet);

    // The rest of the battle as the win, the loss and the write-back read it.
    std::array<std::uint8_t, kActorsWithABattler> actorsBattler{};
    actorsBattler.fill(kNoOne);
    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(static_cast<int>(i));
        const std::uint32_t at = slotIndex(slot);
        writeWord(kBattlerBit + at, maskOf(battle::BattlerSet::of(slot)));
        writeByte(kStatus12 + at, battler.status.bytes[0]);
        writeByte(kStatus12 + at + 1, battler.status.bytes[1]);
        writeByte(kStatus34 + at, battler.status.bytes[2]);
        writeByte(kStatus34 + at + 1, battler.status.bytes[3]);
        writeByte(kRelicEffects4And5 + at, battler.relicEffects4.bits);
        writeByte(kRelicEffects4And5 + at + 1, battler.relicEffects5.bits);
        writeWord(kHp + at, battler.hp);
        writeWord(kMp + at, battler.mp);
        writeWord(kMaxMp + at, battler.maxMp);
        if (slot.isCharacter()) {
            writeByte(kPartyActor + at, battler.actor ? static_cast<std::uint8_t>(*battler.actor) : kNoOne);
            writeByte(kPartyRecord + at, battler.recordIndex.byte());
            writeWord(kRecordOffset + at, battler.record ? static_cast<std::uint16_t>(recordAt(*battler.record) - kCharacterRecords)
                                                         : kNoRecordOffset);
            if (battler.actor && static_cast<std::size_t>(*battler.actor) < kActorsWithABattler) {
                actorsBattler[static_cast<std::size_t>(*battler.actor)] = static_cast<std::uint8_t>(at);
            }
        } else {
            const auto monster = static_cast<std::uint32_t>(slot.position() * 2);
            writeWord(kMonsterIndex + at, battle::monsterIndexWord(battler.monster));
            writeWord(kMonsterExperience + monster, battler.experience);
            writeWord(kMonsterGold + monster, battler.gold);
        }
    }
    writeBytes(retropp::MemoryRegion{.at = kActorsBattler, .size = kActorsWithABattler}, actorsBattler);
    writeWord(kBattlersAlive, maskOf(state.alive));
    writeByte(kAllyCount, static_cast<std::uint8_t>(state.allyCount));
    writeByte(kEnemiesAlive, static_cast<std::uint8_t>(state.enemyCount));
    std::array<std::uint8_t, 3> lores{};
    for (std::size_t lore = 0; lore < state.loresLearned.size(); ++lore) {
        if (state.loresLearned.test(lore)) {
            lores[lore / 8] = static_cast<std::uint8_t>(lores[lore / 8] | (1u << (lore % 8)));
        }
    }
    writeBytes(retropp::MemoryRegion{.at = kLoresLearned, .size = 3}, lores);
    writeByte(kColosseumCell, state.colosseum ? kInTheColosseum : 0);
    writeByte(kWagerCell, static_cast<std::uint8_t>(state.colosseumWager.value_or(ItemId::EMPTY)));
    writeByte(kPrizeCell, static_cast<std::uint8_t>(state.colosseumPrize.value_or(ItemId::EMPTY)));
    writeWord(kBattleNumber, static_cast<std::uint16_t>(state.startingFormation));
    writeWord(kFormationCell, static_cast<std::uint16_t>(state.formation));
    writeByte(kFieldFlags, state.fieldFlags.bits);
    writeBytes(retropp::MemoryRegion{.at = kBytesAfterTheFieldFlagsCell, .size = battle::kBytesAfterTheFieldFlags},
               state.bytesAfterTheFieldFlags);
    writeByte(kBackgroundCell, static_cast<std::uint8_t>(state.background));
    writeByte(kByteAfterTheBackgroundCell, state.byteAfterTheBackground);
    writeByte(kFieldEquipmentEffectsCell, state.fieldEquipmentEffects.bits);
    const std::array<std::uint8_t, 4> formation = formationBytesAsTheBattleKeepsThem(state);
    writeBytes(retropp::MemoryRegion{.at = kFormationBytes, .size = 4}, formation);
    writeByte(kTakenFromTheParty, state.takenFromTheParty.characters.bits);
    writeByte(kDoomGazeBattler, state.doomGaze ? static_cast<std::uint8_t>(slotIndex(*state.doomGaze)) : kNoOne);
    writeBytes(retropp::MemoryRegion{.at = kSwitchVariables, .size = game::kBattleVariables}, state.switches.variables);
    writeByte(kRngPosition, state.rng.position());
    const std::array<std::uint8_t, kMessageVariableBytes> variables{};
    writeInFlightBytes(retropp::MemoryRegion{.at = kEndingMessageVariables, .size = kMessageVariableBytes}, variables);
    // The field's own record of the battles Gau can find, which no BattleState field holds: the
    // ending's scenario starts it empty.
    const std::array<std::uint8_t, kVeldtBattleBytes> veldt{};
    writeInFlightBytes(retropp::MemoryRegion{.at = kVeldtBattles, .size = kVeldtBattleBytes}, veldt);
}

}  // namespace ostinato::cartridge
