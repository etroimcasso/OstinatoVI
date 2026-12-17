// A whole battle: what it starts from and how its graphics program spends time, the cartridge's battle
// program run on it loop step by loop step, and the port's BattleSim run on the same.
//
//     const BattleScenario scenario{.start = start, .model = drawPresentationModel(seed, kCountdownLatest + 1)};
//     const WholeBattleResult cartridge = oracle.wholeBattle(scenario);   // the cartridge's battle
//     const PortBattle port = portBattle(scenario, text, sprites, sheets);  // the port's
//     const BattleCheck check = oracle.checkBattle(scenario);             // both, compared
//
// A drawn model's story countdown is bounded well before the frame cap, so a battle it ends plays its end out
// inside the cap; the battle sweep's draws bound it by kCountdownLatest (battle_draw.h).
#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "assets/rom_reader.h"
#include "battle/battle_requests.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/party_looks.h"
#include "battle/past_the_records.h"
#include "data/character_battle_sheet.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "ostinato/status_set.h"

#include "scenarios/battle/presentation_model.h"
#include "scenarios/battle/script_shown.h"
#include "scenarios/battle/start.h"
#include "scenarios/ending/ending.h"

namespace ostinato::trace {

// The most frames a whole battle runs before it is called a failed draw.
inline constexpr std::uint64_t kBattleFrameCap = 20'000;

// What a scenario lays onto both sides once, as the battle's first loop step is reached and before that
// step is compared: statuses added to battlers, and battlers' HP. It brings into a battle what no record or
// equipment can — Berserk, Muddled — and cuts the monsters' HP so a battle is short. A status is laid with
// what its set handler leaves beside its bit: Muddled draws the battler facing the other way and marks a
// party member's statuses changed (SetStatus_0d battle_main.asm:11366-11383); Berserk's handler leaves
// nothing (SetStatusNoEffect). A morph under way is laid as UpdateMorph leaves a member it has just
// morphed (:1679-1756): Morph's status, the member as the one morphed ($3EE2), Morph and Revert traded in
// their battle commands ($202E), and the meter and its speed ($3F30, $3F32), here of the scenario's
// choosing; told to the presentation, its slot's statuses copied for the graphics program as well ($2E98,
// $2EA0). A gauge is laid as the word the time update fills.
struct MorphLaid {
    battle::BattlerSlot member;
    std::uint16_t counter = 0;
    std::uint16_t speed = 1;
    // The morph's status already copied for the graphics program, as the Morph command's end copies it
    // (battle::copyStatusesForThePresentation(); UpdateCharGfxBuf :15269-15272): the member's next look refresh
    // loads the morph's sheet. Left false, the copy waits for the first action's end and the load for its
    // script's tail.
    bool toldToThePresentation = false;
};

// A member's ATB gauge at the first step ($3218 + 2 × slot), of the scenario's choosing. A counter of
// 0x10000 minus the member's rate fills at the first time update that fills it.
struct GaugeLaid {
    battle::BattlerSlot member;
    std::uint16_t counter = 0;
};

struct FirstStepLaid {
    std::array<StatusSet, battle::kBattlerSlots> statusesAdded{};
    std::array<std::optional<std::uint16_t>, battle::kBattlerSlots> hp{};
    std::optional<MorphLaid> morph;
    std::optional<GaugeLaid> gauge;
};

// `laid` laid onto the port's state.
void layFirstStep(battle::BattleState& state, const FirstStepLaid& laid);

// Bytes written into the cartridge's cells at a loop step's frame wait, once that step's cells are read: a
// cell carried into the next step set to a value of the check's choosing. Running a battle twice with a cell
// set two ways, and both runs agreeing with the port to the end, proves nothing the battle reads depends on
// what the cell held.
struct StepCellWrite {
    std::size_t step = 0;
    std::uint32_t at = 0;
    std::vector<std::uint8_t> bytes;
};

struct BattleScenario {
    StartScenario start;
    PresentationModel model;
    FirstStepLaid firstStep{};
    std::uint64_t frameCap = kBattleFrameCap;
    // Written into the cartridge's side only (DamageOracle::wholeBattle()); the port's side never sees them.
    std::vector<StepCellWrite> cartridgeWrites{};
};

// One loop step as the cartridge ran it, read at the step's frame wait (BattleLoop's graphics command $01,
// battle/battle_main.asm:72-73) before the frame runs.
struct CartridgeStep {
    BattleCells cells{};
    // The bytes past the party's records, in the second bank of work RAM, read with the cells.
    battle::PastTheRecords pastTheRecords;
    // The party's looks as the graphics program's cells hold them (cells/battle/looks.h), read with the
    // cells: each slot's sheet loaded, Clear look and vanish count, the fade under way and the two turns. The
    // first slot's tiles are not read into it; the bytes past the records are their compared part.
    battle::PartyLooks looks;
    // The graphics program's cells that show the party (cells/battle/shown_party.h), read with the cells.
    ShownPartyCells shownParty;
    // The byte at $15DB after this step's frame work, which the step's refresh of a slot with no record index reads
    // as its actor: the frame interrupt's, or what the look refresh's sheet load and the clock's work left after it.
    std::uint8_t actorLeftBelowTheRecords = 0;
    std::uint64_t frame = 0;     // the frames run before this one
    std::size_t firstCall = 0;   // this step's frame wait among WholeBattleResult::calls
    // Every cell of $7E:0000-3FFF the battle program wrote from the step before's frame wait to this one.
    std::set<std::uint32_t> writes;
    // Every read the battle program made from the step before's frame wait to this one of a cell nothing
    // had written since that wait, but CreateAction's copy of the targets.
    std::vector<UnwrittenRead> carriedReads;
    // CreateAction's copies of $B8-$B9 carried from the step before into an action's slot (:12960-12961):
    // the reads, and the targets bytes holding a carried byte at this step's frame wait, each a cell of
    // $3520 on.
    std::vector<UnwrittenRead> carriedTargetCopies;
    std::set<std::uint32_t> cellsHoldingCarriedTargets;
    // The stack's two pages ($7E:0100-01FF, used by a battle called from the reset code, then $7E:1500-15FF,
    // used by one the field calls) as they stood at the first of those reads the carried-read gate reports,
    // a read of a cell wholly on kCellsNotCompared: the returns on them name the routine reading.
    std::vector<std::uint8_t> stackAtFirstCarriedRead;
    // The trace's last line before that read, when the oracle was tracing (DamageOracle::trace()).
    std::string tracedBeforeFirstCarriedRead;
    // The battle program's accesses just before that read, oldest first, each "r" or "w" with its cell
    // and byte: the cells next to it name the routine reading.
    std::vector<std::string> accessesBeforeFirstCarriedRead;
};

// Where the cartridge's battle jumps through a table of routines past its end: a level up whose esper bonus is
// $11-$7F, or a command of $34-$7F jumped to, which a party member's random pick can queue. The cartridge goes on
// into the middle of other code; a whole battle stops there (DamageOracle::wholeBattle()), and the port's is
// compared up to the same point.
enum class PastATable : std::uint8_t { LevelUpBonus, Command };

struct StoppedPastATable {
    PastATable where = PastATable::Command;
    // The bonus byte or the command.
    std::uint8_t index = 0;
};

// The cartridge's whole battle: every graphics call in order, every loop step, and the cells at the end.
struct WholeBattleResult {
    std::vector<GraphicsCall> calls;
    // The graphics program's calls of the sound program, in order.
    std::vector<SoundCall> soundCalls;
    // Each script the battle asked to play (graphics command $04), read as the graphics program reads it
    // as it starts to play, by its call's place among `calls`.
    std::map<std::size_t, std::vector<ScriptCommandRead>> scripts;
    std::vector<CartridgeStep> steps;
    // The battle reached TerminateBattle (battle/battle_main.asm:150-154) after its graphics command $09.
    bool ended = false;
    // The frame cap passed before the battle ended.
    bool timedOut = false;
    // The battle reached a table past its end and was stopped there, after its last step in `steps`; it did
    // not end, and nothing is read at an end.
    std::optional<StoppedPastATable> stoppedPastATable;
    std::uint64_t frames = 0;
    // The cells when the battle ended, after what the game keeps was written (UpdateSRAM), and what the
    // game keeps read from them; the Veldt's battles as they stood before the battle.
    BattleCells endCells{};
    WriteBackResult kept;
    std::bitset<512> veldtBattlesBefore;
    // The field's direct page as it was saved before the battle ran, which the battle's writes are laid over.
    std::array<std::uint8_t, battle::kFieldDirectPageCells> fieldDirectPageBefore{};
    // The last three places of the items obtained once the battle has closed ($7E:606E-$7E:607C), the
    // tail the next battle is handed.
    battle::ItemsObtainedTail itemsObtainedTail = battle::kEmptyItemsObtainedTail;
    // The stack pointer at every arrival at the loop's head and at TerminateBattle: one value when every
    // step left the stack as it found it.
    std::set<std::uint16_t> stackPointers;
    // The battle's start's cells before anything wrote them, and its reads past $7E:3FFF.
    std::vector<UnwrittenRead> unwrittenReads;
    std::vector<UnwrittenRead> readsBeyondTheBattlesCells;
};

// The port's whole battle over the same scenario: its state at each loop step's frame wait, before the
// frame runs, and every request in order.
struct PortBattle {
    // Each step's state as the loop is about to read it, with the sheet's bytes a load laid since the last tick, and
    // the byte below the records (BattleState::actorLeftBelowTheRecords) as the step's refresh read it, written after
    // the step frame's tick.
    std::vector<battle::BattleState> steps;
    // The party's looks at each step's frame wait, before the frame's fade turn and look refresh.
    std::vector<battle::PartyLooks> looks;
    // What each step frame's look refresh handed the battle (battle::PartyLooks::actorLeftBelowTheRecords after the
    // refresh, before the tick takes it): the data bank a sheet load leaves (battle::kActorASheetLoadLeaves), none
    // when the refresh loaded nothing. The step's byte in `steps` is what stood once the tick's own writers ran.
    std::vector<std::optional<std::uint8_t>> handedBelowTheRecords;
    std::vector<std::uint64_t> stepFrames;
    // Each step's first request among `requests`: the requests made from its frame wait on.
    std::vector<std::size_t> stepRequests;
    std::vector<battle::BattleRequest> requests;
    std::optional<battle::BattleResult> result;
    // The battle's state as it closed, once it has.
    std::optional<battle::BattleState> closed;
    std::uint64_t frames = 0;
    bool timedOut = false;
    // The frame whose tick gave the battle its outcome, once it has one. A battle stopped at the frame cap
    // with its end under way has one; a battle that never ends has none.
    std::optional<std::uint64_t> outcomeFrame;
    // The battlers facing right as each frame began, one mask a frame ($2F50-$2F51's form): the facings
    // the graphics program hands the battle program on every frame (DamageOracle::wholeBattle()).
    std::vector<std::uint16_t> facings;
    // Whether a battler was in Morph as each frame began, one a frame.
    std::vector<bool> morphed;
    // The frame the wrap-up's wait begins on, once it has been asked for.
    std::optional<std::uint64_t> wrapUpWaitFrom;
};

// The port's battle over `scenario`. This run stands in for the presentation: it spends the frames the
// scenario's model gives each request, keeps the party's looks as the presentation keeps them
// (battle/party_looks.h) with `sheets`, and hands the battle what the first party member's sheet leaves
// past the party's records.
[[nodiscard]] PortBattle portBattle(const BattleScenario& scenario, const TextCorpus& text,
                                    const MonsterSprites& sprites, const CharacterBattleSheets& sheets);

// The party's sprite sheets, read in place from `cartridge`. Throws std::runtime_error for a cartridge
// whose sheets have no known place.
[[nodiscard]] CharacterBattleSheets characterSheetsOf(const assets::HiRomImage& cartridge);

// The script command that changes the monsters shown to the formation's (GfxCmd_12
// btlgfx_main.asm:22118-22167), queued by a formation change (Cmd_20 :13241-13244) and by the final
// battle's next stage (InitBattle :6185-6193). Every one lays the new monsters out (:22146-22149); one
// whose first byte has bit 7 is the final battle's next stage: it scrolls the background on, loads the
// party's sheets again and starts battle time again first (:22121-22124, _c19275 :22038-22104).
inline constexpr std::uint8_t kFinalBattleScrollCommand = 0x12;
inline constexpr std::uint8_t kNextStageBit = 0x80;

// Whether a script stops battle time for all its frames, read from the cartridge's script queue
// ($7E:2D6E, four bytes a command, $FF at the end) or from the port's script: it plays a battle event
// other than Gau's ($1B) and Wrexsoul's ($1F). A script that follows the final battle's scroll command
// ($0C, BtlGfx_0c btlgfx_main.asm:135) stops time as well, which neither form of the script shows: each
// side of the comparison knows it from the scroll asked for — kScrollFinalBattle on the cartridge's side,
// ScrollFinalBattleBackground on the port's — until the loop's next frame wait.
[[nodiscard]] bool scriptStopsTime(const std::vector<std::uint8_t>& queue);
[[nodiscard]] bool scriptStopsTime(const battle::RunBattleScript& script);

// What a request shows, and what a graphics call shows, in the same words: the menu opened, closed or
// refreshed and whose, a script command by command (scriptShown(), its lines joined with "; "), the
// monsters' names, an item obtained, the scene opened, scrolled or closed, the fanfare or the
// celebration. Nothing for a frame wait ($01), the port's waits (a script holding one Wait: the
// celebration's menus closing and the wrap-up's) and the items obtained merged ($0A), which have no
// request. A call that plays a script shows `script`, the
// script it played as readScript() read it.
[[nodiscard]] std::optional<std::string> requestShown(const battle::BattleRequest& request, const TextCorpus& text);
[[nodiscard]] std::optional<std::string> callShown(const GraphicsCall& call, std::span<const ScriptCommandRead> script,
                                                   const TextCorpus& text);

// What a run of requests shows, in order. In a `won` battle's end the celebration — every menu closing,
// first slot first, the menus' closing wait, then the fanfare and battle event 1 where they were asked
// for — shows as the cartridge's one call ($08) shows: "celebration".
[[nodiscard]] std::vector<std::string> requestsShown(std::span<const battle::BattleRequest> requests, bool won,
                                                     const TextCorpus& text);

// Every line where the party's looks part: a slot's sheet loaded, its Clear look or its vanish count, the
// fade under way, the slot the next look refresh is for and the slot whose fade counts next. The first
// slot's tiles are left to the bytes past the records.
[[nodiscard]] std::string differences(const battle::PartyLooks& port, const battle::PartyLooks& guest);

// A whole battle checked: every line where the cartridge's and the port's part, empty when they agree.
struct BattleCheck {
    std::string differences;
    WholeBattleResult cartridge;
    PortBattle port;
};

}  // namespace ostinato::trace
