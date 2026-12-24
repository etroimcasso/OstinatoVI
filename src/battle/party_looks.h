// How each party member looks in a battle beyond its pose: the sprite sheet loaded for it, whether it is
// drawn in the Clear look, and the fade that plays as that look comes and goes.
//
// A member is drawn with its own graphics unless a status changes them: Morph shows Esper Terra's sheet,
// an imp the imp's, and Clear redraws whatever sheet is loaded so that only its pixels of color 1 are left.
// In a battle whose formation turns running off (FormationAux::runningDisabled()), no status changes a
// member's look.
//
// The looks follow the statuses as the battle last told its presentation them
// (ShownBattle::statusesForThePresentation): the members' statuses after the last action's checks or the
// last Jump's leap, so a status set at any other moment shows from the next action's end. They follow one
// member at a time. One member's look is refreshed on each frame the battle waits on — between its steps,
// in its end's wait, and in the four frames that end every script (kScriptTailFrames in
// battle/battle_script.h) — the four party slots in turn, so a status the battle has told shows up to four
// of those frames later. The Clear look comes and
// goes under a fade, one member at a time: while any member's fade runs, no member's Clear look changes,
// and the fading member's look is not refreshed at all.
//
// The first member's sheet is also where the battle keeps the bytes it reads past the party's records
// (battle/first_slot_sheet_tiles.h). A load of that sheet and its redraw for the Clear look change those
// bytes, and the looks hand the changed bytes on for the battle to take
// (PartyLooks::pastTheRecordsFromTheSheet). A look refresh that loads any member's sheet also leaves the
// data bank the load saves in the cell below the first record, and the looks hand that byte on too
// (PartyLooks::actorLeftBelowTheRecords).
//
//     PartyLooks looks;
//     const ShownBattle battle = sim.shown();
//     loadPartySheets(looks, battle, content.characterSheets);         // as the scene opens
//     ...
//     countVanishFade(looks);                                          // every frame
//     refreshPartyMemberLook(looks, battle, content.characterSheets);  // every frame the battle waits on
//     looks.members[0].sheetLoaded;  // the graphics to draw the first member with
//     looks.members[0].clearLook;    // whether to draw it in the Clear look
//
// The presentation keeps a PartyLooks and runs these as it plays (battle/presentation.h). The colors of
// the fade are not kept here.
#pragma once

#include <array>
#include <cstdint>
#include <optional>

#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/first_slot_sheet_tiles.h"
#include "battle/past_the_records.h"
#include "battle/shown_battle.h"
#include "data/character_battle_sheet.h"
#include "ostinato/character_gfx_id.h"

namespace ostinato::battle {

// What a member's vanish fade starts at as its Clear look comes or goes, and how much each of the member's
// fade turns takes off it: a fade lasts fifteen of the member's turns, sixty frames.
inline constexpr std::uint8_t kVanishFadeStart = 30;
inline constexpr std::uint8_t kVanishFadeATurn = 2;

// The party slot whose vanish fade counts on the frame after a load of the party's sheets: the second. The
// fade's turns follow a count of frames, each frame's turn going to the slot after the count's, and a load
// starts the count again from nothing.
inline constexpr std::uint8_t kFadeTurnAfterALoad = 1;

// One party member's look.
struct PartyMemberLook {
    // The graphics whose sheet is loaded for the member: its own, Esper Terra's while it is morphed, the
    // imp's while it is an imp. None for a member with no graphics, for which nothing is loaded, and for a
    // slot no one sits in.
    std::optional<CharacterGfxId> sheetLoaded;
    // The sheet loaded is redrawn in the Clear look.
    bool clearLook = false;
    // What is left of the member's vanish fade: kVanishFadeStart as its Clear look comes or goes,
    // kVanishFadeATurn less at each of the member's fade turns, and none at 0.
    std::uint8_t vanishFadeLeft = 0;

    bool operator==(const PartyMemberLook&) const = default;
};

// The party's looks.
struct PartyLooks {
    std::array<PartyMemberLook, kPartySlots> members;
    // A member's vanish fade is under way: no member's Clear look comes or goes until it ends. A fade ends
    // when its member's count reaches 0 under countVanishFade(); one whose count is zeroed any other way
    // — the final battle's move to its next stage zeroes all four — stays under way for good.
    bool vanishFading = false;
    // The party slot the next look refresh is for. The slots take turns in order.
    std::uint8_t nextLookSlot = 0;
    // The party slot whose vanish fade counts on the next frame. The slots take turns in order.
    std::uint8_t fadeTurn = 0;
    // The three tiles of the first member's sheet that the battle writes into, as they stand.
    FirstSlotSheetTiles firstSlotTiles;
    // What a load or a Clear redraw of the first member's sheet left, this frame, in the bytes the battle
    // reads past the party's records. Empty on a frame with neither. The battle takes it in its tick of
    // the same frame, which follows the presentation's (BattleInput::pastTheRecords).
    std::optional<PastTheRecords> pastTheRecordsFromTheSheet;
    // What a look refresh's sheet load left this frame in the cell below the first record: the data bank the
    // load saves (kActorASheetLoadLeaves). Empty on a frame the refresh loaded nothing on. The battle
    // takes it in its tick of the same frame and keeps it for that tick alone
    // (BattleInput::actorLeftBelowTheRecords), so a load on one of the four frames that end a script, on
    // which the battle loop takes no step, is read by no step.
    std::optional<std::uint8_t> actorLeftBelowTheRecords;
};

// Load every party slot's sheet from its member's graphics as they stand: the sheet loaded for a slot is
// its member's graphics, none where the member has none or no one sits. The first slot's three tiles are
// laid from its sheet and handed on for the battle; a first member with no graphics leaves them as they
// are. The load hands no byte below the first record: the frame interrupt writes that cell after it. The
// load gives the vanish fade's next turn to the second slot (kFadeTurnAfterALoad). Nothing else of
// the looks changes: a member in the Clear look keeps it marked though its sheet is loaded whole, and is
// drawn whole until Clear leaves it and comes again; a fade under way stays under way; the look refresh's
// turn stays where it was.
//
// The scene's opening loads the sheets this way, and so does the formation change that scrolls the final
// battle's background on to its next stage (FormationChanges::scrollBackground), as it ends.
void loadPartySheets(PartyLooks& looks, const ShownBattle& battle, const CharacterBattleSheets& sheets);

// Refresh the look of the member whose turn it is (PartyLooks::nextLookSlot) and pass the turn on.
//
// Nothing of the member's look changes while its vanish fade runs. Otherwise the sheet loaded becomes the
// one its statuses, as the battle last told them (ShownBattle::statusesForThePresentation), ask for —
// Esper Terra's under Morph, else the imp's for an imp, else the member's own graphics, and always its own
// where the formation turns running off — and a load drops the Clear look.
// Then, with no fade under way: a member with Clear whose sheet is not in the Clear look has it redrawn,
// and a member without Clear whose sheet is in the look has it loaded again. Either starts the member's
// vanish fade. Where the formation turns running off, Clear redraws nothing.
//
// A load of the first member's sheet lays its three tiles, a redraw redraws them as they stand, and both
// hand the tiles' bytes on for the battle. A load of any member's sheet hands the data bank it saves on as the
// byte it leaves below the first record (PartyLooks::actorLeftBelowTheRecords); a member with no graphics
// loads nothing and hands nothing.
void refreshPartyMemberLook(PartyLooks& looks, const ShownBattle& battle, const CharacterBattleSheets& sheets);

// Count one frame of the vanish fade: the member whose fade turn it is (PartyLooks::fadeTurn) has
// kVanishFadeATurn taken off a fade that is running, a fade that reaches 0 lets Clear looks change again,
// and the turn passes on.
void countVanishFade(PartyLooks& looks);

}  // namespace ostinato::battle
