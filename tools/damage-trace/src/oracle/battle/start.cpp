// The cartridge's battle program called whole, as the field calls it, and its start written and
// read back as a scenario.

#include "oracle/damage_oracle.h"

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

#include "cells/ai/ai.h"
#include "cells/battle/menu_queue.h"
#include "cells/battle/shown_party.h"
#include "cells/battle/state.h"
#include "cells/damage/per_target.h"
#include "cells/ending/ending.h"
#include "cells/ending/party.h"
#include "cells/status/effects.h"
#include "cells/status/status.h"
#include "oracle/routines.h"
#include "scenarios/common/bytes.h"

namespace ostinato::trace {

using namespace cells;
using namespace routines;
using namespace detail;

namespace {

// The field's background word, which the graphics program's opening copies into the background shown
// (kBackgroundShown, InitBattleGfx :2247-2248).
constexpr std::uint32_t kFieldBackground = kWorkRam + 0x11E2;
// The graphics program's copy of the monsters shown, laid with $2F2F (_c10fe0 :2203-2206, GfxCmd_12
// :22155-22158).
constexpr std::uint32_t kMonstersShownCopy = kWorkRam + 0x61AB;
// The cell a formation change sets $FF before it lays the new monsters out (GfxCmd_12 :22143-22144).
constexpr std::uint32_t kMonsterLayoutCell = kWorkRam + 0x6191;
constexpr std::uint8_t kMonsterLayoutReset = 0xFF;
// The four equipment-changed flags, which the opening clears.
constexpr std::uint32_t kEquipmentChangedFlagCells = kWorkRam + 0x2F30;
constexpr std::uint32_t kEquipmentChangedFlagCount = 4;
constexpr std::uint8_t kPresentMonsters = 0x3F;
constexpr std::uint8_t kEveryMonster = 0xFF;

}  // namespace

void DamageOracle::answerInBattle(const GraphicsCall& call) {
    StartResult& start = *start_;
    if (call.command == kOpenBattleScene) {
        start.pastTheRecordsAtTheOpening = pastTheRecordsAsTheyStand();
        answerTheOpening();
        return;
    }
    if (call.command == kOneFrame && !start.reachedTheLoop) {
        start.reachedTheLoop = true;
        const std::vector<std::uint8_t> cells =
            machine_.read(retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(start.cells.size())});
        std::copy(cells.begin(), cells.end(), start.cells.begin());
        start.shownParty = shownPartyAsItStands();
        start.unwrittenReads = unwrittenReads();
        writtenSincePoint_.clear();
        // Ended by event 4 with nothing run before it: the interrupting actions the start left (an
        // opening message, a pose reset) run in the loop before its end check (:78-80, :111-113), so
        // their list is emptied. The battle running them is the whole battle's to compare.
        writeByte(kFirstImmediateAction, kFreeSlot);
        writeByte(kEndOfBattleEventsOn, kEventsOnByte);
        writeByte(kEndOfBattleEvent, kEndTheBattleNow);
    }
    // Every frame wait's interrupt leaves its byte at $15DB, the loop's and the wrap-up's alike.
    if (call.command == kOneFrame) {
        layWhatTheInterruptLeavesAtTheWait(call);
    }
}

void DamageOracle::answerTheOpening() {
    layTheOpening();
    openTheLooks();
}

void DamageOracle::layTheOpening() {
    writeWord(kBackgroundShown, readWord(kFieldBackground));
    layTheMonsters();
    layThePincerSides();
    initCharMenuOrder_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    const std::array<std::uint8_t, kEquipmentChangedFlagCount> unchanged{};
    writeBytes(retropp::MemoryRegion{.at = kEquipmentChangedFlagCells, .size = kEquipmentChangedFlagCount}, unchanged);
    // The items obtained: the graphics program's start zeroes the two counts (btlgfx_main.asm:43456-43460)
    // and empties the first thirteen places, leaving the last three as they are (:2472-2480).
    writeByte(kItemsAdded, 0);
    writeByte(kItemsMerged, 0);
    std::array<std::uint8_t, kItemsObtainedEmptiedBytes> emptied{};
    emptied.fill(kNoItemObtained);
    writeBytes(retropp::MemoryRegion{.at = kItemsObtainedRecords, .size = kItemsObtainedEmptiedBytes}, emptied);
    // The menu queue guard: the graphics program's start clears its RAM from $6178 to $8D12 (_c2d3d5
    // btlgfx_main.asm:43456-43460, from BtlGfx_00 :380), the guard among it, which the oracle's machine otherwise
    // holds as the field left it. A later final-battle stage runs no such clear (_c10076 :155-174).
    writeByte(kMenuQueueGuard, 0);
}

void DamageOracle::layTheMonsters() {
    writeByte(kMenuWindowDesign, static_cast<std::uint8_t>(readByte(kMenuAndWallpaper) & kBattleWallpaperBits));
    writeByte(kReachMonsters, kEveryMonster);
    sceneInit_(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    const auto formation = static_cast<FormationId>(readWord(kFormationCell));
    const auto present = static_cast<std::uint8_t>(getFormation(formation).presentAndBg1 & kPresentMonsters);
    writeByte(kMonstersStanding, present);
    writeByte(kMonstersShownCopy, present);
}

void DamageOracle::layTheFormationChange(std::uint8_t monstersShown) {
    writeByte(kMonsterLayoutCell, kMonsterLayoutReset);
    layThePincerSides();
    writeByte(kMonstersStanding, monstersShown);
    writeByte(kMonstersShownCopy, monstersShown);
}

void DamageOracle::layThePincerSides() {
    // The monsters on each side of a pincer, which InitMonsterPos lays out (btlgfx_main.asm:2854-2857): from the
    // port's own layout of the monsters the battle program loaded.
    if (monsterSprites_ == nullptr) {
        throw std::logic_error("a whole battle needs the monsters' sprites (DamageOracle::useMonsterSprites)");
    }
    const auto formation = static_cast<FormationId>(readWord(kFormationCell));
    battle::BattleState placed;
    placed.formation = formation;
    placed.battleType = static_cast<battle::BattleType>(readByte(kBattleType));
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::monster(position);
        const std::uint16_t monster = readWord(kMonsterIndex + slotIndex(slot));
        if (monster != battle::kNoMonsterIndex) {
            placed.at(slot).monster = static_cast<MonsterId>(monster);
        }
    }
    battle::layOutMonsters(placed, *monsterSprites_);
    writeByte(kPincerFirstSide, placed.pincerSides[0].bits);
    writeByte(kPincerSecondSide, placed.pincerSides[1].bits);
}

StartResult DamageOracle::battleStart(const StartScenario& scenario) {
    writeStartScenario(scenario);
    return battleStartAsItStands();
}

StartResult DamageOracle::battleStartAsItStands() {
    start_.emplace();
    writtenSincePoint_.clear();
    writtenBeyond_.clear();
    graphicsCalls_.clear();
    soundCalls_.clear();
    unansweredGraphics_.reset();
    machine_.escapes()[kGraphicsKey].armed(true);
    machine_.escapes()[kSoundKey].armed(true);
    if (!beyondArmed_) {
        machine_.watches()[kBeyondKey].armed(true);
        beyondArmed_ = true;
    }
    // The field's call of the battle, on the field's stack, to BattleMain's last instruction: the opening's
    // answer ends the battle at the loop's first end check.
    machine_.escapes()[kBattleClosedKey].armed(true);
    call([&] { runOnTheFieldsStack([&] { stepOnTheFieldsStack(); }); });
    machine_.escapes()[kBattleClosedKey].armed(false);
    machine_.escapes()[kSoundKey].armed(false);
    machine_.escapes()[kGraphicsKey].armed(false);
    StartResult result = std::move(*start_);
    start_.reset();
    result.calls = graphicsCalls_;
    result.soundCalls = soundCalls_;
    result.returned = !result.calls.empty() && result.calls.back().command == kCloseBattle;
    if (unansweredGraphics_) {
        throw std::runtime_error("the battle called graphics command " + std::to_string(*unansweredGraphics_) +
                                 ", which the oracle has no answer for");
    }
    return result;
}
namespace {

// The field's cells a battle's start reads (battle/battle_main.asm InitBattle :6053-6195 and the
// routines it calls): the formation asked for, the background and the field's flags (:6078,
// LoadBattleProp :7940-7992); the play clock's frames (:6088); the frame count the clock's first
// update waits on (UpdateBattleTime :2675-2681); the byte above the random numbers' position, which
// the Chain Saw's roll reads (Rand :12378-12384 from ToolsEffect_03 :7127); the battle settings — wait mode and
// speed, the gauge, the spell order (:6108-6123, :14101); the battle switches (:6083-6087); the story's
// flags for Shadow and Gau (:7775, :11958); the party played (:7761); the inventory (InitInventory
// :13911-13956); the play time at the last save (:14189-14191); and a colosseum match or the final
// battle's line of fighters (InitParty :7724-7756, InitMonsters :7697).
constexpr std::uint32_t kFieldFormation = kWorkRam + 0x11E0;
constexpr std::uint32_t kFieldSwitches = kWorkRam + 0x1DC9;
constexpr std::uint32_t kFieldItems = kWorkRam + 0x1869;
constexpr std::uint32_t kFieldQuantities = kWorkRam + 0x1969;
constexpr std::uint32_t kColosseumWager = kWagerCell;
constexpr std::uint32_t kColosseumOpponent = kWorkRam + 0x0206;
constexpr std::uint32_t kColosseumPrize = kPrizeCell;
constexpr std::uint32_t kColosseumFighter = kWorkRam + 0x0208;
// The colosseum's two formations, the last two (InitParty :7748-7750).
constexpr std::uint16_t kFirstColosseumFormation = 0x023E;

bool colosseumFormation(FormationRef formation) {
    return static_cast<std::uint16_t>(formation.formationId()) >= kFirstColosseumFormation;
}
}  // namespace

void DamageOracle::writeStartScenario(const StartScenario& scenario) {
    const battle::BattleStart& start = scenario.start;
    const game::Party& party = scenario.cells.party;
    laidBeyond_.clear();
    writeParty(scenario.cells);
    // What the field leaves the battle besides the party: the z-level ExecBattle loads, the byte below the first
    // record, and what lies past the party's records.
    writeByte(kPartyZLevel, start.partyZLevel);
    writeByte(kBelowTheRecordsActor, start.actorBelowTheRecords);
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

StartScenario DamageOracle::readStartScenario() {
    StartScenario s;
    s.cells = readParty();
    game::Party& party = s.cells.party;
    party.currentParty = readByte(kPartyPlayed);
    for (std::size_t slot = 0; slot < game::kInventorySlots; ++slot) {
        party.inventory[slot] = game::InventorySlot{
            .item = static_cast<ItemId>(readByte(kFieldItems + static_cast<std::uint32_t>(slot))),
            .quantity = readByte(kFieldQuantities + static_cast<std::uint32_t>(slot))};
    }
    party.steps = 0;
    for (std::uint32_t i = 0; i < 3; ++i) {
        party.steps |= static_cast<std::uint32_t>(readByte(kSteps + i)) << (8 * i);
    }
    party.playTimeAtLastSave = game::PlayTime{
        .hours = readByte(kSaveHours), .minutes = readByte(kSaveMinutes), .seconds = readByte(kSaveSeconds)};
    const std::vector<std::uint8_t> switches =
        machine_.read(retropp::MemoryRegion{.at = kFieldSwitches, .size = game::kBattleVariables});
    std::copy(switches.begin(), switches.end(), s.switches.variables.begin());

    battle::BattleStart& start = s.start;
    start.formation = FormationRef{.raw = readWord(kFieldFormation)};
    start.background = static_cast<BattleBackgroundId>(readByte(kFieldBackground));
    start.byteAfterTheBackground = readByte(kByteAfterTheBackgroundCell);
    start.fieldFlags = battle::FieldBattleFlags{.bits = readByte(kFieldFlags)};
    const std::vector<std::uint8_t> afterTheFlags = machine_.read(
        retropp::MemoryRegion{.at = kBytesAfterTheFieldFlagsCell, .size = battle::kBytesAfterTheFieldFlags});
    std::copy(afterTheFlags.begin(), afterTheFlags.end(), start.bytesAfterTheFieldFlags.begin());
    start.fieldEquipmentEffects = FieldEffectSet{.bits = readByte(kFieldEquipmentEffectsCell)};
    start.gauRecruited = (readByte(kStoryFlags) & kGauRecruitedBit) != 0;
    start.shadowAvailable = (readByte(kAvailableCharacters) & kShadowAvailableBit) != 0;
    start.playTimeFrames = readByte(kPlayClockFrames);
    start.frameCount = readByte(kFrameCounter);
    start.partyZLevel = readByte(kPartyZLevel);
    start.actorBelowTheRecords = readByte(kBelowTheRecordsActor);
    takeTheCartridgesTables(start, cartridge_);
    start.pastTheRecords = readPastTheRecords();
    setByteAboveRngPosition(s, cartridge_, readByte(kAboveRngPosition));
    start.itemsObtainedTail = readItemsObtainedTail();
    start.version = GameVersion::US_1_1;
    if (colosseumFormation(start.formation)) {
        start.colosseum = battle::ColosseumMatch{.wager = static_cast<ItemId>(readByte(kColosseumWager)),
                                                 .prize = static_cast<ItemId>(readByte(kColosseumPrize)),
                                                 .opponent = static_cast<MonsterId>(readByte(kColosseumOpponent)),
                                                 .fighter = static_cast<CharacterPropId>(readByte(kColosseumFighter))};
    } else if (start.formation.raw == FormationRef::of(kFinalBattleFormations[0]).raw) {
        for (std::uint32_t i = 0; i < kFinalBattleLineSize; ++i) {
            const std::uint8_t record = readByte(kFinalBattleLine + i);
            if (record != kEndOfLine) {
                start.finalBattleOrder.push_back(record);
            }
        }
    }
    return s;
}

}  // namespace ostinato::trace
