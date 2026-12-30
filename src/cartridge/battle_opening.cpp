// What the graphics program lays for the battle program at the opening, at the final battle's next stage and at a
// formation change, and the party's sheets and looks run by its own routines.

#include "cartridge/battle.h"

#include <array>
#include <cstdint>
#include <stdexcept>

#include "battle/battle_layout.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "data/formations.h"
#include "ostinato/formation_id.h"
#include "ostinato/monster_id.h"

#include "cartridge/cells/battle/field.h"
#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/menu_queue.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/battle/shown_party.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;

namespace {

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

void Battle::answerTheOpening() {
    layTheOpening();
    openTheLooks();
}

void Battle::layTheOpening() {
    writeWord(kBackgroundShown, readWord(kFieldBackground));
    layTheMonsters();
    layThePincerSides();
    routines_.initCharMenuOrder(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    const std::array<std::uint8_t, kEquipmentChangedFlagCount> unchanged{};
    writeBytes(kEquipmentChangedFlagCells, unchanged);
    // The items obtained: the graphics program's start zeroes the two counts (btlgfx_main.asm:43456-43460)
    // and empties the first thirteen places, leaving the last three as they are (:2472-2480).
    writeByte(kItemsAdded, 0);
    writeByte(kItemsMerged, 0);
    std::array<std::uint8_t, kItemsObtainedEmptiedBytes> emptied{};
    emptied.fill(kNoItemObtained);
    writeBytes(kItemsObtainedRecords, emptied);
    // The menu queue guard: the graphics program's start clears its RAM from $6178 to $8D12 (_c2d3d5
    // btlgfx_main.asm:43456-43460, from BtlGfx_00 :380), the guard among it, which a machine otherwise holds as the
    // field left it, and the battle menu window's flag (w7e7bca) with it. A later final-battle stage runs no such
    // clear (_c10076 :155-174).
    writeByte(kMenuQueueGuard, 0);
    writeByte(kMenuWindowOpen, 0);
}

void Battle::layTheMonsters() {
    writeByte(kMenuWindowDesign, static_cast<std::uint8_t>(readByte(kMenuAndWallpaper) & kBattleWallpaperBits));
    writeByte(kReachMonsters, kEveryMonster);
    routines_.sceneInit(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    const auto formation = static_cast<FormationId>(readWord(kFormationCell));
    const auto present = static_cast<std::uint8_t>(getFormation(formation).presentAndBg1 & kPresentMonsters);
    writeByte(kMonstersStanding, present);
    writeByte(kMonstersShownCopy, present);
}

void Battle::layTheFormationChange(std::uint8_t monstersShown) {
    writeByte(kMonsterLayoutCell, kMonsterLayoutReset);
    layThePincerSides();
    writeByte(kMonstersStanding, monstersShown);
    writeByte(kMonstersShownCopy, monstersShown);
}

void Battle::layThePincerSides() {
    // The monsters on each side of a pincer, which InitMonsterPos lays out (btlgfx_main.asm:2854-2857): from the
    // port's own layout of the monsters the battle program loaded.
    if (monsterSprites_ == nullptr) {
        throw std::logic_error(
            "laying the pincer sides needs the monsters' sprites (cartridge::Battle::useMonsterSprites)");
    }
    const auto formation = static_cast<FormationId>(readWord(kFormationCell));
    battle::BattleState placed;
    placed.formation = formation;
    placed.battleType = static_cast<battle::BattleType>(readByte(kBattleType));
    for (int position = 0; position < battle::kMonsterSlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::monster(position);
        const std::uint16_t monster = readWord(kMonsterIndex + detail::slotIndex(slot));
        if (monster != battle::kNoMonsterIndex) {
            placed.at(slot).monster = static_cast<MonsterId>(monster);
        }
    }
    battle::layOutMonsters(placed, *monsterSprites_);
    writeByte(kPincerFirstSide, placed.pincerSides[0].bits);
    writeByte(kPincerSecondSide, placed.pincerSides[1].bits);
}

void Battle::openTheLooks() {
    writeByte(kLooksFrameCounter, 0);
    writeByte(kVanishFading, 0);
    writeByte(kNextLookSlot, 0);
    const std::array<std::uint8_t, battle::kPartySlots> cleared{};
    writeBytes(kSheetLoaded, cleared);
    writeBytes(kClearLook, cleared);
    cutTheVanishFades();
    routines_.copyStatusesForGraphics(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    loadThePartysSheets();
    // InitCharGfx steps the looks' frame counter back one, then forward one after each slot's round, and steps the
    // battle's frame counter ($0E) once a round with it (:8492-8499).
    writeByte(kLooksFrameCounter, static_cast<std::uint8_t>(readByte(kLooksFrameCounter) - 1));
    for (int slot = 0; slot < battle::kPartySlots; ++slot) {
        routines_.updateCharPal(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
        routines_.refreshALook(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
        writeByte(kLooksFrameCounter, static_cast<std::uint8_t>(readByte(kLooksFrameCounter) + 1));
        writeByte(kFrameCounter, static_cast<std::uint8_t>(readByte(kFrameCounter) + 1));
    }
    refreshALook();
}

void Battle::loadThePartysSheets() {
    routines_.initCharGfxMain(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
}

void Battle::cutTheVanishFades() {
    for (std::uint32_t slot = 0; slot < battle::kPartySlots; ++slot) {
        writeByte(kVanishFadeLeft + kCharacterGraphicsData * slot, 0);
    }
}

void Battle::countTheVanishFade() {
    routines_.updateCharPal(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    writeByte(kLooksFrameCounter, static_cast<std::uint8_t>(readByte(kLooksFrameCounter) + 1));
}

void Battle::refreshALook() {
    routines_.copyStatusesForGraphics(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    routines_.refreshALook(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
}

}  // namespace ostinato::cartridge
