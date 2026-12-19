#include "cartridge/read/write_back.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "retropp/memory_region.h"

#include "data/cartridge_color.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "game/configuration.h"
#include "ostinato/ability_learned_set.h"
#include "ostinato/item_id.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/read/past_the_records.h"
#include "cartridge/read/reads.h"

namespace ostinato::cartridge {

using namespace cells;

PartyCells partyOn(retropp::Vm& vm) {
    PartyCells cells;
    game::Party& party = cells.party;
    const std::vector<std::uint8_t> records = vm.read(
        retropp::MemoryRegion{.at = kCharacterRecords, .size = kRecordSize * static_cast<std::uint32_t>(game::kCharacterRecords)});
    for (std::size_t record = 0; record < game::kCharacterRecords; ++record) {
        party.characters[record] = game::recordFromBytes(std::span<const std::uint8_t>(records).subspan(record * kRecordSize, kRecordSize));
        party.membership[record] =
            game::PartyMembership::fromByte(byteAt(vm, kRecordPartyBytes + static_cast<std::uint32_t>(record)));
    }
    party.gil = 0;
    for (std::uint32_t i = 0; i < kGilSize; ++i) {
        party.gil |= static_cast<std::uint32_t>(byteAt(vm, kGil + i)) << (8 * i);
    }
    party.playTimeAtLastSave = game::PlayTime{
        .hours = byteAt(vm, kSaveHours), .minutes = byteAt(vm, kSaveMinutes), .seconds = byteAt(vm, kSaveSeconds)};
    party.steps = 0;
    for (std::uint32_t i = 0; i < kStepBytes; ++i) {
        party.steps |= static_cast<std::uint32_t>(byteAt(vm, kSteps + i)) << (8 * i);
    }
    const std::vector<std::uint8_t> spells =
        vm.read(retropp::MemoryRegion{.at = kSpellsKnown, .size = kSpellsKnownSize});
    for (std::size_t actor = 0; actor < game::kSpellLearners; ++actor) {
        std::copy_n(spells.begin() + static_cast<std::ptrdiff_t>(actor * game::kLearnableSpells), game::kLearnableSpells,
                    party.spells[actor].progress.begin());
    }
    party.morphSupply = byteAt(vm, kMorphSupply);
    party.swdtechsKnown = AbilityLearnedSet{byteAt(vm, kSwdtechsKnown)};
    party.blitzesKnown = AbilityLearnedSet{byteAt(vm, kBlitzesKnown)};
    const auto readBits = [&](auto& bits, std::uint32_t at) {
        for (std::size_t n = 0; n < bits.size(); ++n) {
            bits.set(n, (byteAt(vm, at + static_cast<std::uint32_t>(n / 8)) >> (n % 8) & 1) != 0);
        }
    };
    readBits(party.loresKnown, kLoresKnown);
    readBits(party.ragesKnown, kRagesKnown);
    party.dancesKnown = std::bitset<8>(byteAt(vm, kDancesKnown));
    for (std::uint32_t i = 0; i < kSwdTechNameBytes; ++i) {
        party.swdTechNames[i / game::kNameBytes][i % game::kNameBytes] = byteAt(vm, kSwdTechNames + i);
    }
    for (std::uint32_t at = 0; at < kConfigurationSettingsBytes; ++at) {
        game::setByte(party.config, static_cast<game::ConfigurationByte>(at), byteAt(vm, kConfiguration + at));
    }
    for (std::uint32_t color = 0; color < kWindowPaletteBytes / 2; ++color) {
        party.config.windowPalettes[color / game::kWindowPaletteColors][color % game::kWindowPaletteColors] =
            CartridgeColor{wordAt(vm, kWindowPalettes + 2 * color)};
    }
    return cells;
}

WriteBackResult writeBackOn(retropp::Vm& vm) {
    WriteBackResult result;
    result.cells = partyOn(vm);
    for (std::size_t slot = 0; slot < game::kInventorySlots; ++slot) {
        const auto at = static_cast<std::uint32_t>(slot);
        result.inventory[slot] = game::InventorySlot{.item = static_cast<ItemId>(byteAt(vm, kSavedItems + at)),
                                                     .quantity = byteAt(vm, kSavedQuantities + at)};
    }
    result.pastTheRecords = pastTheRecordsOn(vm);
    result.byteAfterTheBackground = byteAt(vm, kByteAfterTheBackgroundCell);
    result.fieldFlags = battle::FieldBattleFlags{.bits = byteAt(vm, kFieldFlags)};
    const std::vector<std::uint8_t> afterTheFlags = vm.read(
        retropp::MemoryRegion{.at = kBytesAfterTheFieldFlagsCell, .size = battle::kBytesAfterTheFieldFlags});
    std::copy(afterTheFlags.begin(), afterTheFlags.end(), result.bytesAfterTheFieldFlags.begin());
    result.fieldEquipmentEffects = byteAt(vm, kFieldEquipmentEffectsCell);
    const std::vector<std::uint8_t> page =
        vm.read(retropp::MemoryRegion{.at = kFieldDirectPageCopy, .size = battle::kFieldDirectPageCells});
    result.fieldDirectPage.emplace();
    std::copy(page.begin(), page.end(), result.fieldDirectPage->begin());
    const std::vector<std::uint8_t> variables =
        vm.read(retropp::MemoryRegion{.at = kSavedVariables, .size = game::kBattleVariables});
    std::copy(variables.begin(), variables.end(), result.switches.variables.begin());
    for (std::size_t battle = 0; battle < result.veldtBattles.size(); ++battle) {
        result.veldtBattles.set(battle, (byteAt(vm, kVeldtBattles + static_cast<std::uint32_t>(battle / 8)) >> (battle % 8) & 1) != 0);
    }
    return result;
}

}  // namespace ostinato::cartridge
