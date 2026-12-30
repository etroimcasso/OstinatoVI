// The port's side of a recording replayed: the cells rebuilt, a tool's write and the graphics side's cells taken into
// the state, and the bytes past the records read.

#include "scenarios/battle/recording.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "game/character_record.h"
#include "ostinato/battle_slot_mask.h"
#include "ostinato/item_id.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"

namespace ostinato::trace {

namespace {

using namespace cartridge::cells;

constexpr std::uint32_t kBattleCellsSize = 0x4000;
constexpr std::uint32_t kMultiplyScratch = kWorkRam + 0x00EB;
constexpr std::uint32_t kPlayClockFramesCell = kWorkRam + 0x021E;
constexpr std::uint32_t kStackPage = kWorkRam + 0x1500;
constexpr std::uint32_t kStackPageSize = 0x100;
constexpr std::uint32_t kMonstersStanding = kWorkRam + 0x2F2F;
constexpr std::uint32_t kMonstersAimable = kWorkRam + 0x2F46;
constexpr std::uint32_t kFacings = kWorkRam + 0x2F50;
constexpr std::uint32_t kTopActionSlotTargets = kActionTargets + 2 * (kActionSlots - 1);
constexpr std::size_t kHpSlots = static_cast<std::size_t>(battle::kBattlerSlots);

std::string address(std::uint32_t at) {
    char text[16];
    std::snprintf(text, sizeof text, "$%02X:%04X", (at >> 16) & 0xFF, at & 0xFFFF);
    return text;
}

bool within(std::uint32_t cell, std::uint32_t first, std::uint32_t count) { return cell >= first && cell < first + count; }

}  // namespace

RecordedCells::RecordedCells(std::span<const CellRun> start) {
    const auto battle = std::find_if(start.begin(), start.end(), [](const CellRun& run) { return run.at == kWorkRam; });
    if (battle == start.end() || battle->bytes.size() != kBattleCellsSize) {
        throw std::invalid_argument("the recording's start holds no run of the battle's cells, $7E:0000-$3FFF");
    }
    std::copy(battle->bytes.begin(), battle->bytes.end(), cells_.begin());
}

void RecordedCells::apply(std::span<const CellRun> runs) {
    for (const CellRun& run : runs) {
        if (run.at + run.bytes.size() > cells_.size()) {
            throw std::invalid_argument("a step's run reaches past the battle's cells: " + address(kWorkRam + run.at));
        }
        std::copy(run.bytes.begin(), run.bytes.end(), cells_.begin() + static_cast<std::ptrdiff_t>(run.at));
    }
}

void RecordedCells::apply(const CellWrite& write) {
    for (std::size_t i = 0; i < write.bytes.size(); ++i) {
        const std::uint32_t at = write.at + static_cast<std::uint32_t>(i);
        if (within(at, kWorkRam, kBattleCellsSize)) {
            cells_[at - kWorkRam] = write.bytes[i];
        }
    }
}

void applyToolWrite(battle::BattleState& state, const CellWrite& write) {
    // A battler's HP word, one or more battlers from the first cell on: whole words only.
    if (within(write.at, kHp, 2 * kHpSlots) && (write.at - kHp) % 2 == 0 && write.bytes.size() % 2 == 0 &&
        within(write.at + static_cast<std::uint32_t>(write.bytes.size()) - 1, kHp, 2 * kHpSlots)) {
        for (std::size_t i = 0; i < write.bytes.size(); i += 2) {
            const auto index = static_cast<int>((write.at - kHp) / 2 + i / 2);
            state.at(battle::BattlerSlot::fromIndex(index)).hp =
                static_cast<std::uint16_t>(write.bytes[i] | write.bytes[i + 1] << 8);
        }
        return;
    }
    if (write.at == kTopActionSlotTargets && write.bytes.size() == 2) {
        // The slot's cells are the free slot's targets, or the targets stored on the action holding the slot, which
        // the layer lays there while it holds it.
        state.topActionSlot.targets = battle::BattlerSet{BattleSlotMask(write.bytes[0]), BattleSlotMask(write.bytes[1])};
        if (const std::optional<battle::ActionPlace>& holder = state.topActionSlot.holder) {
            std::deque<battle::Action>& list =
                holder->list == battle::ActionList::Immediate        ? state.immediateActions
                : holder->list == battle::ActionList::Counterattack ? state.at(*holder->battler).counterActions
                                                                    : state.at(*holder->battler).actions;
            if (holder->position >= list.size()) {
                throw std::runtime_error("the top action slot's holder names no action of its list");
            }
            const battle::TargetsBeingMade stored{.characters = write.bytes[0], .monsters = write.bytes[1]};
            std::visit(
                [&](auto& action) {
                    using T = std::decay_t<decltype(action)>;
                    if constexpr (std::is_same_v<T, battle::CommandAction>) {
                        action.targets = state.topActionSlot.targets;
                    } else if constexpr (requires { action.targetsStored; }) {
                        action.targetsStored = stored;
                    } else {
                        throw std::runtime_error("a write to the top action slot's targets reaches an action whose "
                                                 "targets the replay cannot set");
                    }
                },
                list[holder->position]);
        }
        return;
    }
    throw std::runtime_error("a write at " + address(write.at) + " of " + std::to_string(write.bytes.size()) +
                             " bytes maps to no field of the battle's state the replay knows");
}

battle::PastTheRecords pastTheRecordsOf(std::span<const std::uint8_t, 44> bytes) {
    battle::PastTheRecords past;
    past.maxHpHighByteBelowTheFirst = bytes[0];
    past.maxMpHighByteBelowTheFirst = bytes[1];
    past.weaponBelowTheFirst = static_cast<ItemId>(bytes[2]);
    past.recordForNoRecord = game::recordFromBytes(bytes.subspan(3, game::kRecordBytes));
    std::copy(bytes.begin() + 3 + static_cast<std::ptrdiff_t>(game::kRecordBytes), bytes.end(),
              past.upperPlanesOfTheEquipmentRows.begin());
    return past;
}

bool graphicsSideCellModeled(std::uint32_t cell) {
    return cell == kFrameCounter || cell == kPlayClockFramesCell || cell == kMultiplyScratch ||
           within(cell, kStackPage, kStackPageSize) || cell == kFieldTimerFlags ||
           within(cell, kInventoryRecords, static_cast<std::uint32_t>(game::kInventorySlots) * kRecordBytes) ||
           within(cell, kWeaponHands, static_cast<std::uint32_t>(battle::kPartySlots) * kHandItemSize) ||
           within(cell, kShieldHands, static_cast<std::uint32_t>(battle::kPartySlots) * kHandItemSize) ||
           within(cell, kPlayerRecords, kPlayerRecordSize * kPlayerRecordCount) ||
           within(cell, kPincerFirstSide, 2) || cell == kMonstersStanding || cell == kMonstersAimable ||
           within(cell, kEquipmentChanged, static_cast<std::uint32_t>(battle::kPartySlots)) ||
           cell == kTimeStoppedByMenu || cell == kPartyRunning || within(cell, kFacings, 2);
}

void takeHandedCells(battle::BattleState& state, std::span<const CellRun> handed, const BattleCells& cells) {
    // A record the runs touch, read whole off the cells.
    const auto readRecord = [&](std::uint32_t first) -> std::optional<battle::ItemRecord> {
        bool touched = false;
        for (const CellRun& run : handed) {
            for (std::size_t i = 0; i < run.bytes.size() && !touched; ++i) {
                touched = within(kWorkRam + run.at + static_cast<std::uint32_t>(i), first, kRecordBytes);
            }
        }
        if (!touched) {
            return std::nullopt;
        }
        battle::ItemRecord record{};
        for (std::uint32_t i = 0; i < kRecordBytes; ++i) {
            record[i] = cells[first - kWorkRam + i];
        }
        return record;
    };
    for (const CellRun& run : handed) {
        for (std::size_t i = 0; i < run.bytes.size(); ++i) {
            const std::uint32_t at = kWorkRam + run.at + static_cast<std::uint32_t>(i);
            if (within(at, kEquipmentChanged, static_cast<std::uint32_t>(battle::kPartySlots))) {
                state.equipmentChangeFlags[at - kEquipmentChanged] = run.bytes[i];
            } else if (at == kFieldTimerFlags) {
                state.eventTimerExpired = (run.bytes[i] & kCountdownRanOutBit) != 0;
            }
        }
    }
    for (std::size_t slot = 0; slot < game::kInventorySlots; ++slot) {
        if (const auto record = readRecord(kInventoryRecords + static_cast<std::uint32_t>(slot) * kRecordBytes)) {
            state.inventory.items[slot] = battle::battleItemFromRecord(*record);
        }
    }
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const auto at = static_cast<std::size_t>(position);
        if (const auto record = readRecord(kWeaponHands + static_cast<std::uint32_t>(position) * kHandItemSize)) {
            state.inventory.weaponHands[at] = battle::battleItemFromRecord(*record);
        }
        if (const auto record = readRecord(kShieldHands + static_cast<std::uint32_t>(position) * kHandItemSize)) {
            state.inventory.shieldHands[at] = battle::battleItemFromRecord(*record);
        }
    }
}

void takeReadsHeldByTheLandedRecords(std::vector<UnwrittenRead>& reads, std::span<const RecordedRecord> landed) {
    const auto held = [&](const UnwrittenRead& read) {
        return std::any_of(landed.begin(), landed.end(), [&](const RecordedRecord& record) {
            const std::uint32_t place = kPlayerRecords + record.place * kPlayerRecordSize;
            return within(read.at, place, kPlayerRecordSize) && record.bytes[read.at - place] == read.value;
        });
    };
    std::erase_if(reads, held);
}

}  // namespace ostinato::trace
