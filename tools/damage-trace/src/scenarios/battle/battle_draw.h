// The whole battles the battle sweep draws, aimed at the rows of its reach table that no odds reach, and
// the table of what each one took and how it ended.
//
//     std::mt19937 rng{seed};
//     const AimedBattle drawn = drawBattle(rng, text, sprites, noDanceBackground, oracle.cartridge());
//     const BattleCheck check = oracle.checkBattle(drawn.scenario);
//     for (const std::string_view row : battleReached(drawn.scenario, check)) ++counts[row];
//
//     const AimedBattle terra =
//         drawAimedBattleScenario(rng, text, sprites, noDanceBackground, oracle.cartridge(), BattleAim::TerrasMagicEvent);
//     if (!terra.reached) { /* no try of kAimTries reached it: terra.scenario is the last drawn */ }
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/rom_reader.h"
#include "cartridge/cells/cell_writers.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "game/character_record.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/battle_command_id.h"

#include "scenarios/battle/whole_battle.h"

namespace ostinato::trace {

// What a drawn battle is aimed at: a row of the reach table that hangs on the cartridge's own roll or on a
// chain no odds make likely, or Terra's Magic starting her battle event.
enum class BattleAim : std::uint8_t {
    None,
    Dancing,           // a Muddled member who holds Dance, whose chooser picks it
    GauTurnsUp,        // a won battle on the Veldt that Gau comes back from
    ShadowWalksOff,    // a won battle that Shadow leaves the party after
    FinalStageScrolledOn,  // a stage of the final battle won, and the background scrolled on to the next
    TerrasMagicEvent,  // a Muddled Terra casting Magic while battle switch 65 calls for her event
    MorphTimerRevert,  // a morph laid on the first seated member, its meter running out while the battle runs
    // A scripted setup seating a character no record holds, refreshed through the place its record index names:
    // a record (a graphics byte under 16), the inventory's item ids (Kefka's and Gestahl's), the record below the
    // first (no graphics byte); and Shadow seated so, walking off after a win and taken from the party through it.
    SeatThroughARecord,
    SeatThroughInventoryItemIds,
    SeatThroughTheRecordBelowTheFirst,
    ShadowWithNoRecordWalksOff,
    FormationChangeByAScript,  // a start at a formation one of whose monsters' scripts changes the formation
    // A won battle at a formation whose monster's counterattack script changes the formation to one leaving its own,
    // fallen, slot empty, whose drop reads past the item table.
    WinWithAFallenSlotAFormationChangeEmptied,
    // The random pick, through the first record of the party played, Muddled, its four command rows written whole:
    // the pick letting each of the battle's own commands it can through, dropping a row past the menu's commands, and
    // skipping a removed row other than an empty one.
    PickLetsTheFormationChangeThrough,
    PickLetsTheSpellWithNoCasterThrough,
    PickLetsTheAiEffectThrough,
    PickDropsARowPastTheMenusCommands,
    PickSkipsARemovedRow,
    // The party's looks (battle/party_looks.h), each through the first party slot, whose sheet holds the bytes
    // the battle reads past the party's records, or a second slot beside it.
    FirstMemberInClearAtTheOpening,       // the first slot's record in Clear, so the opening takes the look
    FirstMembersSheetEsperTerrasAndBack,  // a morph laid on the first slot, told at an action's end, then run out
    FirstMembersSheetTheImpsAndBack,      // the first slot's record an imp, Muddled and casting Imp
    SecondMembersClearWaits,              // the first slot's record and the next seated one's both in Clear
    NoRecordFirstSeatUnderMorph,          // a setup seating a character no record holds in the first slot, morphed
    LaterStageEmptySlotWithTheFirstSeated,  // a later final-battle stage, the first slot seated and another empty
    // A later final-battle stage with the first slot's member carried into it under Morph, laid at the first step
    // with a meter that outlasts the stage, and a slot empty: the stage's script loads Esper Terra's sheet for the
    // first slot before the stage's first step refreshes the empty slot. The start is the final battle's first stage
    // with a line of kFinalLineLeast records (start_draw.h), all four seated, so a member taken out at the stage's end leaves a slot
    // the next stage cannot fill; the record seated first stands at its full HP and the three others at 1 HP.
    LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot,
    WinWithASeatNoRecordHolds,            // a won battle with a seat no record holds
    // A dance changing the battle's background, on a start shown on a background a dance does not keep, or on one
    // it keeps (danceKeepsBackground()); a final stage scrolled on after a dance changed the battle's background; and a
    // dance in the final battle with the background shown stepped past the table of the backgrounds a dance keeps.
    DanceChangingTheBackgroundShown,
    DanceOnABackgroundTheTableKeeps,
    FinalStageAfterADanceChangedTheBattlesBackground,
    DanceWithTheBackgroundShownPastTheTable,
    // The final battle with every member's menu never answered and the run buttons held from the first frame, so the
    // first tier's monsters act until Face casts R. Polarity, whose animation walks the party members aimed at.
    RPolarityWalksAPartyMember,
    // A morph laid at the first step on the member seated in the second party slot, whose look the first loop wait's
    // look refresh refreshes (the opening leaves the next look slot at the second): its load of Esper Terra's sheet
    // leaves the data bank below the records.
    ALookLoadAtTheLoopsWait,
    // A morph laid at the first step on the member seated in the second party slot, already told to the graphics
    // program, with that member's gauge one time update short of full, and every record played waiting on a menu
    // never answered: the first step's look refresh loads the morph's sheet, and the first time update fills the
    // gauge and opens the member's menu on the same frame, where the opening's pushes stand over the load's. A morph
    // the battle tells the graphics program of itself loads in its action's script, never on a step's frame. Where the
    // first time update comes at the second step, the same draw is laid on the third slot, whose look that step's
    // refresh takes.
    ALookLoadAndAMenuOpeningOnOneFrame,
    // The run buttons held from the first frame in a start at a formation whose run difficulty is other than 0,
    // neither a side attack nor a preemptive one (a start of another kind is a try spent), so a seated member who is
    // not away rolls to run at a time update.
    ARunRollAtTheLoopsWait,
    // Poison laid at the first step on the first member seated (FirstStepLaid::statusesAdded; its set handler leaves
    // nothing beside the bit, SetStatusTbl battle_main.asm:11664), so the status timers' job queues its beat at a
    // time update.
    ADamageOverTimeActionAtTheLoopsWait,
    // A won battle whose first seated record is given an esper whose level-up bonus lies past the bonus table, at
    // level 1 with the most experience, so the win's level up jumps past the table.
    LevelUpThroughABonusPastTheTable,
    // The first record of the party played Muddled, its first command row one of the commands past the command table
    // the random pick lets through, so the action it picks jumps past the table.
    PickOfACommandPastTheTable,
    // The level up above over the start its landings were measured on (measuredBattleOf()): through the bonus of esper
    // 87 or 91 on the first fight's start, the player pressing A at every menu from the jump on
    // (PresentationModel::pressesAFromTheHandOver).
    LevelUpThroughABonusPastTheTableOnTheFirstFight,
    // The level up above through the bonus of an esper whose landing returned through the dispatch on the measured
    // starts (kEspersReturningThroughTheDispatch), or stalled through a BRK (kEspersStallingThroughABreak); and the random
    // pick above of a command whose landing ran the battle loop nested (kCommandsRunningTheLoopNested). Each is drawn as
    // its plain aim with its esper or command drawn from its set, and named by the course its landings took.
    LevelUpThroughABonusReturningThroughTheDispatch,
    LevelUpThroughABonusStallingThroughABreak,
    PickOfACommandRunningTheLoopNested,
    // The played battle sweep's rows, one aim each, in the table's order (played.h, drawAimedPlayedBattle()).
    PlayedAtTheLoopsWait,
    PlayedOnAScriptsOwnFrame,
    PlayedOnAScriptsTail,
    PlayedOnAnOpeningFrame,
    PlayedInsideAStop,
    PlayedInsideAStopThatOutlastsIt,
    PlayedStopWithNoRecord,
    PlayedStopCutByTheEnd,
    PlayedWhileTheEndPlays,
    PlayedForAMemberNoLongerStanding,
    PlayedFifthRecord,
    PlayedFourRecordsOnOneFrame,
    PlayedXMagic,
    PlayedSummonOfTheEquippedEsper,
    PlayedItemInHand,
    PlayedThrowInHand,
    PlayedJokerDoom,
    PlayedUnlearnedBlitz,
    PlayedDanceOfNone,
    PlayedMimicOfADanceOfNone,
    PlayedMimicOfACommand,
    PlayedMimicOfXMagic,
    PlayedMimicOfAJump,
    PlayedMimicOfNothing,
    PlayedJumpWithTheTopSlotHeld,
    PlayedUseLeavingOneFewer,
    PlayedUseEmptyingItsPlace,
    PlayedTradeListItemFirst,
    PlayedTradeHandFirst,
    PlayedSameItemPutBack,
    PlayedHandsSwapped,
    PlayedListPlacesSwapped,
    PlayedListFullRecordDropped,
    PlayedListFullFirstWeaponHandOverwritten,
    PlayedMuddledAfterItsMenuOpened,
    PlayedZombieAfterItsMenuOpened,
};

// The landings past the two tables, by the course the cartridge's battle program took from them on the first fight and
// the second battle: the espers whose level-up bonus returned through the dispatch, the espers whose bonus stalled
// through a BRK, and the command past the command table, of those the random pick lets through, that ran the battle
// loop nested.
inline constexpr std::array<std::uint8_t, 2> kEspersReturningThroughTheDispatch{66, 77};
inline constexpr std::array<std::uint8_t, 5> kEspersStallingThroughABreak{59, 71, 78, 86, 125};
inline constexpr std::array<std::uint8_t, 1> kCommandsRunningTheLoopNested{0x52};

// The battle whose measured start `aim` draws over, and nothing for an aim that draws its own start.
[[nodiscard]] std::optional<cartridge::cells::MeasuredBattle> measuredBattleOf(BattleAim aim);

// A record's four command rows: `first`, `second` and two empty rows.
constexpr std::array<BattleCommandId, 4> rowsOf(BattleCommandId first, BattleCommandId second = BattleCommandId::NONE) {
    return {first, second, BattleCommandId::NONE, BattleCommandId::NONE};
}

// Every row `row` but the first, which is `first`: a row the pick's tests should drop, held four times, is four
// candidates in five at every pick if it is let through.
constexpr std::array<BattleCommandId, 4> everyRow(BattleCommandId row, BattleCommandId first) {
    return {first, row, row, row};
}

// The most times an aimed battle is drawn again before the last one drawn is taken as it is.
inline constexpr int kAimTries = 128;

// The last frame a drawn battle's story countdown runs out on, 8,000 frames before the frame cap
// (kBattleFrameCap): the end check finds the countdown out at the next loop step (CheckBattleEnd
// :11900-11904), and the end plays out before the cap, the wrap-up's thirty-two frame waits (:12076-12080)
// among its frames and a won battle's celebration, level-ups and items besides.
inline constexpr std::uint64_t kCountdownLatest = 12'000;

// A battle drawn for an aim, and whether the port's own battle over it reached what it was aimed at.
struct AimedBattle {
    BattleScenario scenario;
    BattleAim aim = BattleAim::None;
    bool reached = false;
};

// One whole battle with no player, drawn to end. The start is drawStartScenario()'s; then every party
// member seated is one of — Berserk or Muddled (laid at the first loop step, FirstStepLaid), Umaro, or a
// member whose menu opens and is never answered — or the start is a colosseum match, where the member
// fights on their own. A Berserk member holds Rage among their commands now and then, and a Muddled one
// Rage or Dance, so the battle begins a rage or a dance for them itself. One battle in two with a Muddled
// member gives the first Muddled record Tools and the party a Chain Saw as the only tool it owns, from a
// generator of its own, so the Chain Saw's roll is reached with the byte above the random numbers' position
// as the start drew it. The party's HP is cut now and then, and every monster's HP is cut, so a battle is a
// few hundred frames. The frame model is drawPresentationModel()'s, and every battle has a story countdown
// running out by kCountdownLatest: the model's own one battle in eight, otherwise one from frame 8,000 on. The
// run buttons are held from a drawn frame one battle in eight. One battle in ten is aimed at each of a
// dancing member, Gau turning up, Shadow walking off and a final stage scrolled on
// (drawAimedBattleScenario()).
[[nodiscard]] AimedBattle drawBattle(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                     BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge);

// drawBattle()'s battle alone.
[[nodiscard]] BattleScenario drawBattleScenario(std::mt19937& rng, const TextCorpus& text,
                                                const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                                const assets::HiRomImage& cartridge);

// One battle drawn as drawBattle() draws one and given what `aim` needs, then drawn again whole — every
// draw from `rng`, in order — until the port's own battle over it reaches the aim, at most kAimTries times.
// The first that reaches it is the battle; when none does, the last drawn is, with `reached` false. What
// each aim is given:
//   - a dancing member: the first record of the party played Muddled, holding Dance and no Rage;
//   - Gau turning up: every seat Berserk and the monsters' HP cut further, in a start where Gau may
//     appear (a start of another kind is a try spent);
//   - Shadow walking off: Shadow's record in the party played and standing — the record holding him
//     swapped into the first record played's place, or the first record played made him when none
//     holds him — free to walk off at a win (BattleStart::shadowAvailable set, the switch that keeps
//     him clear), every seat Berserk and the monsters' HP cut further;
//   - a final stage scrolled on: every seat Berserk and the monsters' HP cut further, in a start at the
//     final battle's first stage (a start of another kind is a try spent);
//   - Terra's Magic and her event: one record of the party played is Terra, Muddled, holding Magic and a
//     spell she can pay for, with battle switch 65 set;
//   - a morph timer's Revert: a morph laid on the first member seated (MorphLaid), its meter a drawn
//     number of time updates of 1 to 16, so it runs out while the battle runs;
//   - a seat no record holds: the start made a field formation whose scripted setup seats a character through
//     that kind of place (drawn among them), with the Gau-may-appear bit clear so the formation's setup is the
//     one in force, and the record the start's drawing gave that character emptied (its actor $FF); a record of
//     the party played holding them leaves the party played first, unless it is the only one played (a try
//     spent);
//   - Shadow with no record walking off: the same with a setup seating Shadow, in a formation with a monster to
//     defeat other than the event monster, free to walk off as for Shadow walking off, every seat Berserk and
//     the monsters' HP cut further;
//   - a script's formation change: the start made one of the formations a monster's script changes from
//     (fieldFormationsWhoseScriptsChangeTheFormation()), drawn, with no colosseum and no final battle, every seat
//     Berserk and the monsters' HP cut further;
//   - a win with a fallen slot a formation change emptied: the start made one of the field formations holding a
//     monster whose counterattack script changes the formation to one leaving its own slot empty
//     (fieldFormationsWhoseCounterattackScriptsEmptyTheirSlot()), drawn, with no colosseum and no final battle, every
//     seat Berserk and the monsters' HP cut further;
//   - the random pick's rows: the first record of the party played Muddled, with no Umaro and no Chain Saw, its four
//     command rows written whole — rowsOf() each of the formation change, the spell with no caster and the AI's
//     effect for the pick letting it through; everyRow() of the row the confused test drops (the menu's $22) for a
//     row dropped; everyRow() of a removed row ($84) with another removed row ($85) first for a row skipped;
//   - the first member's Clear look at the opening: the record the start seats in the first party slot in Clear;
//   - the first member's sheet Esper Terra's and back: a morph laid on the member in the first party slot, its
//     meter a drawn number of time updates of 1 to 255, long enough for an action to end before it runs out;
//   - the first member's sheet the imp's and back: the record the start seats in the first party slot an imp,
//     Muddled, holding Magic, the Imp spell and the MP for it (a record whose character learns no spells, and
//     the colosseum, are tries spent);
//   - a second member's Clear waiting: the records the start seats in the first party slot and in the next slot
//     seated both in Clear;
//   - a first seat no record holds under Morph: the start made a field formation whose scripted setup seats a
//     character in the first party slot, that character's record emptied as for a seat no record holds, and the
//     long morph laid on the slot;
//   - a later stage's empty slot with the first slot seated: as a final stage scrolled on;
//   - a win with a seat no record holds: the start made a field formation with a monster to defeat other than
//     the event monster whose scripted setup seats a character, that character's record emptied as for a seat no
//     record holds, every seat Berserk and the monsters' HP cut further;
//   - a dance changing the background shown, or a dance on a background the table keeps: as a dancing member,
//     with the start's background drawn from the 41 backgrounds a dance does not keep, or from the fifteen it keeps;
//   - a final stage scrolled on after a dance changed the battle's background: the start made the final battle's
//     first stage with its line drawn as a start of that kind draws it, the record the line seats first the dancer,
//     Muddled, every other seat Berserk and the monsters' HP cut further; the dancer standing at its full HP, out of
//     Magitek armor and no zombie, holding Dance and no Rage, the party knowing a dance other than the one that
//     matches the start's background, and the switch that lets only magic work cleared;
//   - a dance with the background shown past the table: the same, the start's background drawn from FINAL_BATTLE_3,
//     FINAL_BATTLE_4 and TENTACLES, so a later stage shows 56 to 58;
//   - a look's load leaving the data bank below the records: a morph laid at the first step on the member seated in
//     the second party slot, as a morph timer's Revert lays one (a start with that slot empty is a try spent);
//   - a look's load and a menu opening on one frame: the same morph already told to the graphics program, with that
//     member's gauge one time update short of full, every record of the party played waiting on a menu never
//     answered, with no Umaro drawn; laid again on the third slot on a miss (a start with neither slot seated is a try
//     spent);
//   - a run roll leaving its byte below the records: the run buttons held from the first frame, the start drawn again
//     while its formation's run difficulty is 0 (a side attack or a preemptive start is a try spent);
//   - a damage-over-time action leaving its slot below the records: Poison laid at the first step on the first
//     member seated;
//   - a level up through a bonus past its table: every seat Berserk and the monsters' HP cut further, outside the
//     colosseum (a try spent), the first seated record's esper one of those whose bonus lies past the bonus table,
//     drawn, its level 1 and its experience the most a record holds;
//   - the random pick of a command past its table: the first record of the party played Muddled, as for the random
//     pick's rows, its rows rowsOf() one of the commands past the command table the pick's confused test lets
//     through, drawn;
//   - the level up over a measured start: `measuredStart` in place of the start drawn and the bonus of esper 87 or 91,
//     drawn, with A pressed at every menu from the jump on; std::invalid_argument when `measuredStart` is empty;
//   - a level up through a bonus returning through the dispatch, or stalling through a BRK: as a level up through a
//     bonus past its table, the esper drawn from kEspersReturningThroughTheDispatch or kEspersStallingThroughABreak;
//   - the random pick of a command running the loop nested: as the random pick of a command past its table, the
//     command drawn from kCommandsRunningTheLoopNested.
// An aim at a course is reached when the port's battle takes its jump: where the cartridge's battle program goes from
// there is the cartridge's own.
// Every seat Berserk is every party member the start seats but Umaro, outside a colosseum match, a seat no record
// holds and a cast member seated through a record not played among them, so no seat stands still until the
// countdown ends the battle. BattleAim::None draws once.
[[nodiscard]] AimedBattle drawAimedBattleScenario(std::mt19937& rng, const TextCorpus& text,
                                                  const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                                  const assets::HiRomImage& cartridge, BattleAim aim,
                                                  const std::optional<StartScenario>& measuredStart = std::nullopt);

// One loop step of the port's own battle over a drawn scenario: the state at the step's frame wait. A routine
// run alone is run over one: it carries what a battle leaves between steps — the menus, the lists, the
// inventory, the gauges, the statuses, the records' boosts and the last attack's leavings.
struct LoopStep {
    battle::BattleState state;
    // The start's byte above the random numbers' position (StartScenario::byteAboveRngPosition), which no
    // step writes and the state's Chain Saw entries were picked by.
    std::uint8_t byteAboveRngPosition = 0;
};

// One loop step of a port battle, handed out as a routine run alone receives it: the state at `step`'s frame wait
// with the byte below the records reset, since a step's own frame begins at the interrupt's byte and the routine
// checks lay the frame's work themselves. `byteAboveRngPosition` is the start's (StartScenario::byteAboveRngPosition).
[[nodiscard]] LoopStep loopStepOf(PortBattle port, std::size_t step, std::uint8_t byteAboveRngPosition);

// drawBattleScenario()'s battle run on the port (portBattle()) and one of its loop steps, the first to the
// last alike (loopStepOf()).
[[nodiscard]] LoopStep drawLoopStep(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                    BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge);

// A loop step at the final battle's second stage or later with a party slot left empty: a battle aimed at a
// final stage scrolled on (drawAimedBattleScenario()), drawn until the port's battle over it reaches a later
// stage seating fewer than four, and one of the steps of such a stage (loopStepOf()), at most kAimTries battles.
// Nothing when none does.
[[nodiscard]] std::optional<LoopStep> drawLaterFinalStageStep(std::mt19937& rng, const TextCorpus& text,
                                                              const MonsterSprites& sprites,
                                                              BattleBackgroundId noDanceBackground,
                                                              const assets::HiRomImage& cartridge);

// The esper bytes whose row of `state`'s esper properties holds a level-up bonus past the bonus table, in order: the
// espers a battle aimed at a level up through a bonus past its table is drawn with.
[[nodiscard]] std::vector<std::uint8_t> espersWithABonusPastTheTable(const battle::BattleState& state);

// The commands past the command table the random pick's confused test lets through on `state`'s run, in order: the
// commands a battle aimed at the random pick of one is drawn with.
[[nodiscard]] std::vector<BattleCommandId> commandsPastTheTableThePickLetsThrough(const battle::BattleState& state);

// How a battle handed to the cartridge's battle program went on from its jump past a table: the reach table's rows
// past the two jump rows, in the order battleReachRows() gives them, with running on without the dispatch's return among
// them, and then the stack outside work RAM. Those two are courses no drawn battle reaches and so no rows of the table,
// named where a battle reaches them.
enum class HandedCourseRow : std::uint8_t {
    ReturnedThroughTheDispatch,
    RanTheLoopNested,
    RanOnWithoutTheDispatchsReturn,
    StalledThroughABreak,
    StalledAtTheTrampolines,
    StalledWithItsStackOutsideWorkRam,
};
[[nodiscard]] std::string_view handedCourseRow(HandedCourseRow row);

// The reach table's row an aim is for; Terra's event, which is no row of it, is named as its own.
[[nodiscard]] std::string_view aimName(BattleAim aim);

// The aim for a row of the reach table that no odds make likely, or nothing for a row the draws reach on
// their own. A sweep draws for each row its draws left at zero.
[[nodiscard]] std::optional<BattleAim> aimFor(std::string_view row);

// `record` standing at its full HP, as bringIntoTheParty() makes a record: none of the fallen statuses, its maximum HP
// at least 1 and its HP the maximum. The dancer's fitting and the played aims that need a member to answer go
// through it.
void standAtFullHp(game::CharacterRecord& record);

// One line naming what a drawn battle is: the start (describe()), each member's part, and whether the
// run buttons are held.
[[nodiscard]] std::string describe(const BattleScenario& scenario);

// The rows of the battle sweep's reach table, in the order it prints them: each part a member took, then
// each way a battle ended — won, won with the fanfare off, lost, fled, a final stage scrolled on, Gau
// turning up, Shadow walking off, a story countdown running out, and an ending a battle event or the
// story chose — a Chain Saw's roll read past the RNG table, the top action slot held by a script's
// dialog or effect, a morph timer's Revert, the party's escape made by the battle's escape job or set
// off by a member, a seat no record holds refreshed through each kind of place its record index names, such
// a seat taken from the party, the random pick letting each of the battle's own commands it can through,
// dropping a row past the menu's commands and skipping a removed row other than an empty one, a formation
// change a script's step ran, a win with a fallen slot a formation change emptied, whose drop is read past
// the item table, and the party's looks: the first member's Clear look taken at the opening, its
// sheet Esper Terra's and back, its sheet the imp's and back, a second member's Clear look waiting on the
// first's fade, a first seat no record holds under Morph, a later final-battle stage with the first slot
// seated and another empty, and a win with a seat no record holds; and the background shown: a dance changing the
// battle's background with the background shown one a dance does not keep, and with one it keeps, a later
// final-battle stage whose battle's background a dance changed, and a dance changing the battle's background with the
// background shown past the table of the backgrounds a dance keeps; R. Polarity walking a party member to the other
// row; a later stage's empty slot refreshed with the weapon a carried Morph's sheet left past the records; and what a
// step frame's work leaves below the records: a run roll's byte, a damage-over-time action's slot, a menu opening's
// page, the data bank a look's load saves, and a look's load and a menu opening on a step's own frame, the opening's
// byte standing. A drawn battle has no player, so no step of one takes a command in. Last, a battle that jumped through
// a table past its end on both sides, one row per place (battleJumpRows()), and how the cartridge's battle program the
// battle was handed to went on from the jump: it returned through the dispatch, ran the loop nested, or stalled — at
// the engine's guard after a BRK or a COP, or by rule at a loop frame wait the console's next interrupt crashes at, its
// handler reaching the interrupt's trampolines. Running on at the loop's own depth without the dispatch's return, and
// stalling by rule at a loop frame wait whose stack lies outside work RAM, are courses no drawn battle reaches and no
// rows of the table (handedCourseRow()).
[[nodiscard]] std::span<const std::string_view> battleReachRows();

// The reach table's rows of a battle that jumped through a table past its end on both sides and was handed to the
// cartridge's battle program from there, one per place a battle jumps at, in PastATable's order: a level up's bonus
// and a command.
[[nodiscard]] std::span<const std::string_view> battleJumpRows();

// The rows `check`'s battle reached, from the scenario and the port's battle (the two sides having been
// found the same, or the port's side alone). The two escape rows are read from the cartridge's action
// slots, since the port's escape is made and run within one step: a slot whose word becomes the escape's
// between two steps, with the escape job's offset or a party slot's as its attack. A battle handed to the
// cartridge's battle program at a jump past a table reaches what the port's own steps show, its jump row and how the
// cartridge's battle program went on from the jump, as the cartridge's side observed it (WholeBattleResult); nothing
// of how its end plays.
[[nodiscard]] std::vector<std::string_view> battleReached(const BattleScenario& scenario, const BattleCheck& check);

}  // namespace ostinato::trace
