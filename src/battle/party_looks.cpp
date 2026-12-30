#include "battle/party_looks.h"

#include <cstddef>
#include <optional>

#include "data/formations.h"
#include "ostinato/status_id.h"

namespace ostinato::battle {

namespace {

constexpr std::size_t kFirstSlot = 0;

// The party slots take turns in order.
std::uint8_t slotAfter(std::uint8_t slot) { return static_cast<std::uint8_t>((slot + 1) % kPartySlots); }

// Load `graphics`' sheet for party slot `slot`. No graphics loads nothing (LoadCharGfx
// btlgfx_main.asm:8512-8514): the first slot's tiles stay as they are.
void loadSheet(PartyLooks& looks, std::size_t slot, std::optional<CharacterGfxId> graphics,
               const CharacterBattleSheets& sheets) {
    looks.members[slot].sheetLoaded = graphics;
    if (slot == kFirstSlot && graphics) {
        looks.firstSlotTiles = sheetTilesTheBattleWrites(sheets, *graphics);
        looks.pastTheRecordsFromTheSheet = pastTheRecordsIn(looks.firstSlotTiles);
    }
}

// A look refresh's load of `graphics`' sheet for party slot `slot`: the load saves the data bank into the cell
// below the first record (LoadCharGfx :8531, kActorASheetLoadLeaves) and hands it on for the battle. No graphics
// loads nothing and returns before any push (:8512-8514).
void loadSheetInARefresh(PartyLooks& looks, std::size_t slot, std::optional<CharacterGfxId> graphics,
                         const CharacterBattleSheets& sheets) {
    loadSheet(looks, slot, graphics, sheets);
    if (graphics) {
        looks.actorLeftBelowTheRecords = kActorASheetLoadLeaves;
    }
}

// Redraw party slot `slot`'s sheet for the Clear look (_c13106 :6904-6945).
void redrawForTheClearLook(PartyLooks& looks, std::size_t slot) {
    if (slot == kFirstSlot) {
        clearLookRewrite(looks.firstSlotTiles);
        looks.pastTheRecordsFromTheSheet = pastTheRecordsIn(looks.firstSlotTiles);
    }
}

// The graphics a member's statuses ask for (_c12f79 :6710-6744). `told` is the member's statuses as the
// battle last told the presentation them.
std::optional<CharacterGfxId> graphicsAskedFor(const ShownBattler& member, const StatusSet& told,
                                               bool statusesChangeLooks) {
    if (statusesChangeLooks && told.has(StatusId::MORPH)) {
        return CharacterGfxId::ESPER_TERRA;
    }
    if (statusesChangeLooks && told.has(StatusId::IMP)) {
        return CharacterGfxId::IMP;
    }
    return member.graphics;
}

}  // namespace

// InitCharGfxMain :8236-8257, and its clear of the frame counter (:8418-8419): a fade turn is the slot after
// the counter's low two bits (UpdateCharPal :6441-6445).
void loadPartySheets(PartyLooks& looks, const ShownBattle& battle, const CharacterBattleSheets& sheets) {
    for (std::size_t slot = 0; slot < looks.members.size(); ++slot) {
        loadSheet(looks, slot, battle.at(BattlerSlot::character(static_cast<int>(slot))).graphics, sheets);
    }
    looks.fadeTurn = kFadeTurnAfterALoad;
}

// _c12f79 :6699-6785.
void refreshPartyMemberLook(PartyLooks& looks, const ShownBattle& battle, const CharacterBattleSheets& sheets) {
    const std::size_t slot = looks.nextLookSlot;
    looks.nextLookSlot = slotAfter(looks.nextLookSlot);
    PartyMemberLook& look = looks.members[slot];
    if (look.vanishFadeLeft != 0) {
        return;
    }
    const ShownBattler& member = battle.at(BattlerSlot::character(static_cast<int>(slot)));
    // The statuses the refresh reads are the ones the battle last copied for its graphics (:6713, :6725,
    // :6748 read what _c10df3 :1934-1939 takes from UpdateCharGfxBuf's copy), not the member's as they stand.
    const StatusSet& told = battle.statusesForThePresentation[slot];
    // The formation's own flag (btlgfx_main.asm:6710-6712, :6745-6747), not whether the party can run now.
    const bool statusesChangeLooks = !getFormationAux(battle.formation).runningDisabled();

    const std::optional<CharacterGfxId> asked = graphicsAskedFor(member, told, statusesChangeLooks);
    if (look.sheetLoaded != asked) {
        loadSheetInARefresh(looks, slot, asked, sheets);
        look.clearLook = false;
    }

    // The Clear look comes, or goes, when no fade is under way (:6745-6774).
    const bool clear = statusesChangeLooks && told.has(StatusId::INVISIBLE);
    if (clear == look.clearLook || looks.vanishFading) {
        return;
    }
    looks.vanishFading = true;
    if (clear) {
        redrawForTheClearLook(looks, slot);
    } else {
        loadSheetInARefresh(looks, slot, look.sheetLoaded, sheets);
    }
    look.clearLook = clear;
    look.vanishFadeLeft = kVanishFadeStart;
}

// UpdateCharPal :6441-6459, and the frame counter's step after it (:1774).
void countVanishFade(PartyLooks& looks) {
    std::uint8_t& left = looks.members[looks.fadeTurn].vanishFadeLeft;
    if (left != 0) {
        left = static_cast<std::uint8_t>(left - kVanishFadeATurn);
        if (left == 0) {
            looks.vanishFading = false;
        }
    }
    looks.fadeTurn = slotAfter(looks.fadeTurn);
}

}  // namespace ostinato::battle
