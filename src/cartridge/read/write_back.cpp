#include "cartridge/read/write_back.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "retropp/memory_region.h"

#include "data/cartridge_color.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "game/configuration.h"
#include "ostinato/ability_learned_set.h"
#include "ostinato/item_id.h"

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/lay/item_records.h"
#include "cartridge/read/past_the_records.h"
#include "cartridge/read/reads.h"

namespace ostinato::cartridge {

using namespace cells;

namespace {

std::bitset<512> veldtBattlesOn(retropp::Vm& vm) {
    std::bitset<512> battles;
    for (std::size_t battle = 0; battle < battles.size(); ++battle) {
        battles.set(battle, (byteAt(vm, kVeldtBattles + static_cast<std::uint32_t>(battle / 8)) >> (battle % 8) & 1) != 0);
    }
    return battles;
}

// The ending as the field reads it from the switches, for a battle whose ending no decision named.
battle::BattleOutcome outcomeFromTheSwitches(const game::BattleSwitches& switches) {
    if (switches.isSet(game::kPartyDefeatedSwitch)) {
        return battle::BattleLost{};
    }
    if (switches.isSet(game::kRanOutOfTimeSwitch)) {
        return battle::BattleEnded{.reason = battle::BattleEndReason::RanOutOfTime};
    }
    if (switches.isSet(game::kTimerExpiredSwitch)) {
        return battle::BattleEnded{.reason = battle::BattleEndReason::TimerExpired};
    }
    if (switches.isSet(game::kEatenByZoneEaterSwitch)) {
        return battle::BattleEnded{.reason = battle::BattleEndReason::EatenByZoneEater};
    }
    return battle::BattleWon{};
}

}  // namespace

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
    result.veldtBattles = veldtBattlesOn(vm);
    return result;
}

battle::ItemsObtainedTail itemsObtainedTailOn(retropp::Vm& vm) {
    const std::vector<std::uint8_t> bytes = vm.read(retropp::MemoryRegion{
        .at = kItemsObtainedTailRecords,
        .size = static_cast<std::uint32_t>(battle::kItemsObtainedTailPlaces * kRecordBytes)});
    return detail::placesOf<battle::kItemsObtainedTailPlaces>(bytes);
}

RunBeginning beginningOn(retropp::Vm& vm) {
    RunBeginning beginning;
    beginning.veldtBattles = veldtBattlesOn(vm);
    beginning.availableCharacters = byteAt(vm, kAvailableCharacters);
    beginning.storyFlags = byteAt(vm, kStoryFlags);
    const std::vector<std::uint8_t> page =
        vm.read(retropp::MemoryRegion{.at = kFieldDirectPageCopy, .size = battle::kFieldDirectPageCells});
    std::copy(page.begin(), page.end(), beginning.fieldDirectPage.begin());
    return beginning;
}

battle::BattleResult resultOn(retropp::Vm& vm, const RunBeginning& beginning,
                              std::optional<battle::BattleOutcome> ending) {
    WriteBackResult kept = writeBackOn(vm);
    battle::BattleResult result{.outcome = ending ? std::move(*ending) : outcomeFromTheSwitches(kept.switches),
                                .party = std::move(kept.cells.party),
                                .switches = kept.switches,
                                .itemsObtainedTail = itemsObtainedTailOn(vm),
                                .pastTheRecords = kept.pastTheRecords,
                                .byteAfterTheBackground = kept.byteAfterTheBackground,
                                .fieldFlags = kept.fieldFlags,
                                .bytesAfterTheFieldFlags = kept.bytesAfterTheFieldFlags,
                                .fieldEquipmentEffects = FieldEffectSet{.bits = kept.fieldEquipmentEffects}};
    result.party.inventory = kept.inventory;
    result.party.currentParty = byteAt(vm, kPartyPlayed);
    for (std::size_t cell = 0; cell < battle::kFieldDirectPageCells; ++cell) {
        const std::uint8_t byte = (*kept.fieldDirectPage)[cell];
        if (byte != beginning.fieldDirectPage[cell]) {
            result.fieldDirectPage.cells[cell] = byte;
        }
    }
    // One battle sets one Veldt bit at most (UpdateSRAM :12172-12175).
    const std::bitset<512> newlyMet = kept.veldtBattles & ~beginning.veldtBattles;
    if (newlyMet.count() > 1) {
        throw std::logic_error("a battle's write-back set " + std::to_string(newlyMet.count()) +
                               " of the Veldt's battles, where one battle sets one at most");
    }
    for (std::size_t formation = 0; formation < newlyMet.size(); ++formation) {
        if (newlyMet.test(formation)) {
            result.veldtFormation = static_cast<FormationId>(formation);
        }
    }
    const std::uint8_t available = byteAt(vm, kAvailableCharacters);
    result.shadowLeftParty = (beginning.availableCharacters & kShadowAvailableBit) != 0 &&
                             (available & kShadowAvailableBit) == 0;
    const std::uint8_t story = byteAt(vm, kStoryFlags);
    result.gauLeftParty = (beginning.storyFlags & kGauRecruitedBit) != 0 && (story & kGauRecruitedBit) == 0;
    return result;
}

namespace {

std::string outcomeNamed(const battle::BattleOutcome& outcome) {
    if (std::holds_alternative<battle::BattleWon>(outcome)) {
        return "won";
    }
    if (const auto* lost = std::get_if<battle::BattleLost>(&outcome)) {
        return lost->message ? "lost, message " + std::to_string(*lost->message) : "lost, no message";
    }
    const auto& ended = std::get<battle::BattleEnded>(outcome);
    std::string named = "ended, reason " + std::to_string(static_cast<int>(ended.reason));
    if (ended.nextFormation) {
        named += ", next formation " + std::to_string(static_cast<int>(*ended.nextFormation));
    }
    return named;
}

template <typename T>
void differ(std::string& lines, const char* what, const T& port, const T& run) {
    if (!(port == run)) {
        lines += std::string{what} + " differs\n";
    }
}

}  // namespace

std::string resultDifferences(const battle::BattleResult& port, const battle::BattleResult& run,
                              const std::array<std::uint8_t, battle::kFieldDirectPageCells>& pageBefore) {
    std::string lines;
    if (outcomeNamed(port.outcome) != outcomeNamed(run.outcome)) {
        lines += "the outcome: port " + outcomeNamed(port.outcome) + " / run " + outcomeNamed(run.outcome) + "\n";
    }
    const game::Party& ours = port.party;
    const game::Party& theirs = run.party;
    for (std::size_t record = 0; record < game::kCharacterRecords; ++record) {
        if (!(ours.characters[record] == theirs.characters[record])) {
            lines += "record " + std::to_string(record) + " differs\n";
        }
        if (!(ours.membership[record] == theirs.membership[record])) {
            lines += "record " + std::to_string(record) + "'s party byte: port " +
                     std::to_string(ours.membership[record].byte()) + " / run " +
                     std::to_string(theirs.membership[record].byte()) + "\n";
        }
    }
    differ(lines, "the party played", ours.currentParty, theirs.currentParty);
    differ(lines, "the gil", ours.gil, theirs.gil);
    differ(lines, "the steps", ours.steps, theirs.steps);
    differ(lines, "the play time at the last save",
           std::array{ours.playTimeAtLastSave.hours, ours.playTimeAtLastSave.minutes, ours.playTimeAtLastSave.seconds},
           std::array{theirs.playTimeAtLastSave.hours, theirs.playTimeAtLastSave.minutes,
                      theirs.playTimeAtLastSave.seconds});
    for (std::size_t actor = 0; actor < game::kSpellLearners; ++actor) {
        if (ours.spells[actor].progress != theirs.spells[actor].progress) {
            lines += "the spells of learner " + std::to_string(actor) + " differ\n";
        }
    }
    differ(lines, "the lores known", ours.loresKnown, theirs.loresKnown);
    differ(lines, "the techniques known", ours.swdtechsKnown.bits, theirs.swdtechsKnown.bits);
    differ(lines, "the blitzes known", ours.blitzesKnown.bits, theirs.blitzesKnown.bits);
    differ(lines, "the dances known", ours.dancesKnown, theirs.dancesKnown);
    differ(lines, "the rages known", ours.ragesKnown, theirs.ragesKnown);
    differ(lines, "the techniques' names", ours.swdTechNames, theirs.swdTechNames);
    differ(lines, "the Morph supply", ours.morphSupply, theirs.morphSupply);
    differ(lines, "the configuration", ours.config, theirs.config);
    for (std::size_t slot = 0; slot < game::kInventorySlots; ++slot) {
        const game::InventorySlot& a = ours.inventory[slot];
        const game::InventorySlot& b = theirs.inventory[slot];
        if (a.item != b.item || a.quantity != b.quantity) {
            lines += "inventory slot " + std::to_string(slot) + ": port " + std::to_string(static_cast<int>(a.item)) +
                     " x" + std::to_string(a.quantity) + " / run " + std::to_string(static_cast<int>(b.item)) + " x" +
                     std::to_string(b.quantity) + "\n";
        }
    }
    differ(lines, "the switches", port.switches, run.switches);
    differ(lines, "the Veldt formation", port.veldtFormation, run.veldtFormation);
    differ(lines, "Shadow leaving", port.shadowLeftParty, run.shadowLeftParty);
    differ(lines, "Gau leaving", port.gauLeftParty, run.gauLeftParty);
    differ(lines, "the items obtained's last three places", port.itemsObtainedTail, run.itemsObtainedTail);
    differ(lines, "what lies past the records", port.pastTheRecords, run.pastTheRecords);
    differ(lines, "the byte after the background", port.byteAfterTheBackground, run.byteAfterTheBackground);
    differ(lines, "the field's flags", port.fieldFlags, run.fieldFlags);
    differ(lines, "the bytes after the field's flags", port.bytesAfterTheFieldFlags, run.bytesAfterTheFieldFlags);
    differ(lines, "the field's equipment effects", port.fieldEquipmentEffects.bits, run.fieldEquipmentEffects.bits);
    for (std::size_t cell = 0; cell < battle::kFieldDirectPageCells; ++cell) {
        const std::uint8_t a = port.fieldDirectPage.cells[cell].value_or(pageBefore[cell]);
        const std::uint8_t b = run.fieldDirectPage.cells[cell].value_or(pageBefore[cell]);
        if (a != b) {
            lines += "the field's direct page at " + std::to_string(cell) + ": port " + std::to_string(a) + " / run " +
                     std::to_string(b) + "\n";
        }
    }
    return lines;
}

}  // namespace ostinato::cartridge
