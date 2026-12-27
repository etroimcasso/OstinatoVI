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
#include "battle/action_queue.h"
#include "battle/battle_requests.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/party_looks.h"
#include "battle/past_the_records.h"
#include "data/character_battle_sheet.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/status_set.h"

#include "cartridge/cells/cell_writers.h"
#include "cartridge/course.h"
#include "cartridge/lay/first_step.h"
#include "cartridge/read/script.h"
#include "scenarios/battle/item_menu_write.h"
#include "scenarios/battle/presentation_model.h"
#include "scenarios/battle/script_shown.h"
#include "scenarios/battle/start.h"
#include "scenarios/ending/ending.h"

namespace ostinato::trace {

// The most frames a whole battle runs before it is called a failed draw.
inline constexpr std::uint64_t kBattleFrameCap = 20'000;

// What a scenario lays onto both sides once, as the battle's first loop step is reached and before that step is
// compared (cartridge/lay/first_step.h).
using cartridge::FirstStepLaid;
using cartridge::GaugeLaid;
using cartridge::MorphLaid;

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

// A command written into the port's state at a loop step's frame wait, once that step's state is recorded, over the
// command of a battler's first action: the port's side of a StepCellWrite that writes the same command into the
// action's slot on the cartridge's side.
struct StepCommandWrite {
    std::size_t step = 0;
    int battler = 0;
    BattleCommandId command{};
};

// One party slot's menus in a battle with a player: whether the member's menus are answered, and how. Each menu the
// member's turn opens is answered `answerAfterFrames` frames after the frame it opened on, with a record the port's run
// draws from its state then (drawPlayerRecord()); a member whose rows let it choose nothing leaves the menu open. For a
// member who uses the Item menu, each answer comes after a write in it on a frame drawn between the opening and it.
//
// Under wait mode the menu stops battle time from the frame A chooses a command until the command menu has closed, so
// the stop stands on the frames before the record, on the frame it lands and on the frames the menu takes to close
// after it; a window opened and left with B stops time while it is open. A stop standing when the battle's end closes
// the menus ends that member's closing frames after the close.
struct AbandonedWindow {
    int frames = 0;             // the frames it stays open
    int endsBeforeTheStop = 0;  // the frames between its close and the answer's own stop, or the record with none
};

// The kind of frame a record lands on, as the port's run plays the frames: one of the opening's, the loop's frame
// wait, one of a script's own frames or of the four of its tail, one of the wrap-up's waits, one of the celebration's
// (its menus closing and its fanfare), or another — an idle frame once the battle has its outcome, or a frame of the
// cartridge's battle program shown as the battle.
enum class LandingFrame : std::uint8_t {
    TheOpening,
    TheLoopsWait,
    AScriptsOwnFrame,
    AScriptsTail,
    AWrapUpWait,
    TheCelebration,
    AnotherFrame,
};

// What Mimic remembers that a played member's record waits for: a command, X-Magic's two spells, or a Jump
// (battle::MimicMemory), written since the battle began.
enum class MimicRemembers : std::uint8_t { ACommand, XMagic, AJump };

struct PlayedMember {
    bool played = false;
    int answerAfterFrames = 0;
    // The frames before the record on which the command chosen stops battle time, 0 for a command that does not.
    int subMenuFrames = 0;
    // The frames after the record the stop stands on while the menu closes, where subMenuFrames is above 0.
    int menuClosingFrames = 0;
    std::optional<AbandonedWindow> abandonedWindow;
    bool itemMenuTrade = false;
    // What an aimed battle gives the answer. The record lands on the first frame from answerAfterFrames on that is of
    // the kind `landsOn` names, on which Mimic remembers what `waitsForTheMimicOf` names, and on which an action other
    // than the member's own holds the top action slot where `waitsForTheTopSlotHeld` is set; a member still waiting
    // kLandingWaitAtMost frames on leaves its menu open. Its command is `command` and its attack `attack` where they
    // are given, in place of what drawPlayerRecord() draws (drawPlayerRecordOf()); with `stopsTimeUntilTheAnswer` the
    // command is chosen as the window has opened, so battle time stands from then to the record and while the menu
    // closes after it (subMenuFrames and the abandoned window are not drawn for it).
    std::optional<LandingFrame> landsOn;
    std::optional<MimicRemembers> waitsForTheMimicOf;
    bool waitsForTheTopSlotHeld = false;
    std::optional<BattleCommandId> command;
    std::optional<AttackId> attack;
    bool stopsTimeUntilTheAnswer = false;
};

// The most frames past its answer's frame an aimed record waits for the frame it is aimed at.
inline constexpr std::uint64_t kLandingWaitAtMost = 2'000;

// The menus of a battle with a player, for each party slot, and the seed of the generator the port's run draws each
// record and each trade from, in the order it comes to them, so a battle drawn twice is answered twice alike. With
// `answeredTogether` every played member's record lands on one frame: the first on which every played member's menu
// is open and its answer due.
struct PlayedMenus {
    std::array<PlayedMember, battle::kPartySlots> members{};
    std::uint32_t seed = 0;
    bool answeredTogether = false;
};

// Statuses added to a party member in the port's state at a loop step's frame wait, once that step's state is
// recorded: the port's side of the StepCellWrite that writes the same status bytes into the member's cells on the
// cartridge's side.
struct StepStatusWrite {
    std::size_t step = 0;
    battle::BattlerSlot member = battle::BattlerSlot::character(0);
    StatusSet added;
};

// The frames the battle menu's window takes to open before anything can be chosen in it.
inline constexpr int kMenuOpeningFrames = 10;

struct BattleScenario {
    StartScenario start;
    PresentationModel model;
    // No member played: every menu that opens is never answered.
    PlayedMenus played{};
    FirstStepLaid firstStep{};
    std::uint64_t frameCap = kBattleFrameCap;
    // Written into the cartridge's side only (DamageOracle::wholeBattle()); the port's side never sees them.
    std::vector<StepCellWrite> cartridgeWrites{};
    // Written into the port's side only (portBattle()).
    std::vector<StepCommandWrite> portWrites{};
    std::vector<StepStatusWrite> portStatusWrites{};
    // The port's battle is the cartridge's battle program kept beside it, shown from the first tick
    // (battle::BattleSim::showTheRunFromTheFirstTick()): the port takes no step of its own, and every loop frame wait
    // is the run's. The battle must be one that keeps a run (PortBattle::keptARun).
    bool shownFromTheCartridgeAtTheStart = false;
};

// One loop frame wait of the cartridge's battle program shown on the port's side (battle::BattleSim), read before its
// frame runs: the cells, the frames run before it, and the first request made from it on.
struct HandedWait {
    BattleCells cells{};
    std::uint64_t frame = 0;
    std::size_t firstRequest = 0;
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
// into the middle of other code and the whole battle runs on with it (DamageOracle::wholeBattle()) until it closes,
// stalls or resets; the port's battle hands over to the cartridge's battle program kept running beside it at the same
// jump (battle::BattleSim), and the two are compared through it.
using battle::PastATable;

// A jump past a table the cartridge's battle took, and the loop step whose body took it.
struct JumpTaken {
    battle::JumpPastATable jump;
    std::size_t step = 0;
};

// The cartridge's whole battle: every graphics call in order, every loop step, and the cells at the end.
struct WholeBattleResult {
    std::vector<GraphicsCall> calls;
    // The places among `calls` of the calls made while another call's answer ran: the clock's, from inside a frame
    // wait. ExecBtlGfx gives the battle program back its registers as the outer call found them.
    std::set<std::size_t> callsMadeInsideAnAnswer;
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
    // How the run went: Ended where TerminateBattle closed the battle on the field's stack, Stalled at a loop frame
    // wait the console crashes at or whose stack lies outside work RAM or where the engine's guard abandoned a step,
    // Reset where the reset vector's code was reached, Running where it was stopped otherwise.
    cartridge::HandedCourse course = cartridge::HandedCourse::Running;
    // A stalled battle stalled where the engine's guard abandoned it after a jump past a table, not at a loop frame
    // wait by rule.
    bool stalledAtTheGuard = false;
    // The jumps past a table the battle took, in order, each with the step whose body took it; the battle ran on
    // from each.
    std::vector<JumpTaken> jumpsPastATable;
    // How the battle program went on from its first jump past a table. The loop frame waits it reached after the jump
    // are `steps` past the jump's, each with its graphics call's stack pointer in `calls`.
    //   - The steps recorded when the dispatch the jump took returned: the return its `jsr` pushed popped by a return
    //     to the dispatch's next instruction (routines::kLevelUpBonusDispatchReturn, kCommandDispatchReturn), the
    //     stack as the jump left it. None for a jump through the attack's command, taken by a `jmp`, or a dispatch
    //     never returned through.
    //   - A BRK or a COP taken after the jump (routines::kBreakLanding).
    //   - The stack pointer of the loop frame wait the battle stalled at by rule (cartridge::Battle::stalledAtTheWait()).
    //   - Every cell of $7E:0000-3FFF the battle program read after the jump, and before any BRK or COP, that nothing
    //     had written since the battle began, the first read of each with the byte read: the read-set gate over the
    //     landing's.
    std::optional<std::size_t> dispatchReturnedAfterSteps;
    bool breakTaken = false;
    std::optional<std::uint16_t> stalledAtTheWait;
    std::vector<UnwrittenRead> readsAfterTheJump;
    std::uint64_t frames = 0;
    // The cells when the battle ended, after what the game keeps was written (UpdateSRAM), and what the
    // game keeps read from them; the Veldt's battles as they stood before the battle. A battle that stalled or reset
    // has its cells as they stood then.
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
    // The battle's start's cells before anything wrote them, and its reads past $7E:3FFF before a jump past a
    // table.
    std::vector<UnwrittenRead> unwrittenReads;
    std::vector<UnwrittenRead> readsBeyondTheBattlesCells;
    // The battle program's reads past $7E:3FFF after a jump past a table of cells nothing had written since the
    // battle began, with the byte read: the read-set gate over the landing's, past the battle program's own cells.
    std::vector<UnwrittenRead> readsBeyondTheBattlesCellsAfterTheJump;
};

// A played member's record as it landed, read from the port's state as the frame began, before the menu's write of an
// Item or Throw record's use: the frame and its kind, the record, the loop steps recorded by then, the member's
// standing and statuses, Mimic's mark and memory, the dance last danced and the member's own, the top action slot,
// battle time stopped by a menu and the battle's end under way; for an Item or Throw record, the quantity of the
// list's first place holding its item before the use and after it. Battle time stands stopped by a menu under wait mode
// alone.
struct PlayedLanding {
    std::uint64_t frame = 0;
    LandingFrame kind = LandingFrame::AnotherFrame;
    battle::PlayerAction record;
    std::size_t stepsBefore = 0;
    bool standing = true;
    bool muddled = false;
    bool zombie = false;
    bool mimicking = false;
    // Mimic's memory as the start left it, untouched by any command since.
    bool mimicRemembersTheStart = false;
    battle::MimicMemory mimic;
    bool lastDanceNone = false;
    bool memberDancesNone = false;
    bool topSlotHeldByAnother = false;
    bool timeStopped = false;
    bool endUnderWay = false;
    std::optional<std::uint8_t> quantityBefore;
    std::optional<std::uint8_t> quantityAfter;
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
    // What the game keeps from the cartridge's battle program kept running beside the port's battle
    // (cartridge::BattleRun), where it closed with the port's and was never shown, and the field's page as it stood
    // when that run's battle program began, which the two results' pages are laid over.
    std::optional<battle::BattleResult> runResult;
    std::array<std::uint8_t, battle::kFieldDirectPageCells> runPageBefore{};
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
    // What the player of a battle with a player did, by frame: the records handed to the battle, the frames a sub-menu
    // stopped battle time on, and the Item menu's trades, each as the port's run made it.
    PlayedAnswers played;
    // Each played record as it landed, in order, and what the Item menu wrote at each trade, by frame. A stop under
    // way when the battle's end closed the menus was cut there.
    std::vector<PlayedLanding> landings;
    std::map<std::uint64_t, ItemMenuWrite> itemMenuWrites;
    bool aStopCutByTheEnd = false;
    // The frame the wrap-up's wait begins on, once it has been asked for.
    std::optional<std::uint64_t> wrapUpWaitFrom;
    // The battle kept the cartridge's battle program running beside it (battle::jumpsArePossible()).
    bool keptARun = false;
    // The cartridge's battle program shown as the battle, from the step whose body jumped past a table (`handedAtStep`,
    // the last of `steps`) or from the first tick (`shownFromTheStart`): the first jump its battle program took, the
    // loop frame waits it reached after the hand-over, how it went once it settled with the frame it settled on, and
    // its cells then.
    bool shownFromTheStart = false;
    std::optional<std::size_t> handedAtStep;
    std::optional<battle::JumpPastATable> handedOver;
    std::vector<HandedWait> handedWaits;
    std::optional<cartridge::HandedCourse> handedCourse;
    bool handedStalledAtTheGuard = false;
    // The machine frames the run had run when it settled (cartridge::BattleRun::framesRun()).
    std::uint64_t handedCourseFrame = 0;
    BattleCells cellsAtTheSettle{};
};

// The port's battle over `scenario`. This run stands in for the presentation: it spends the frames the
// scenario's model gives each request, keeps the party's looks as the presentation keeps them
// (battle/party_looks.h) with `sheets`, and hands the battle what the first party member's sheet leaves
// past the party's records.
[[nodiscard]] PortBattle portBattle(const BattleScenario& scenario, const TextCorpus& text,
                                    const MonsterSprites& sprites, const CharacterBattleSheets& sheets);

// The action holding the top action slot, if any: the slot's targets, compared at every step, are what a Jump's ready
// stance reads.
[[nodiscard]] const battle::Action* topSlotHolder(const battle::BattleState& state);

// The party's sprite sheets, read in place from `cartridge`. Throws std::runtime_error for a cartridge
// whose sheets have no known place.
[[nodiscard]] CharacterBattleSheets characterSheetsOf(const assets::HiRomImage& cartridge);

// The script command that changes the monsters shown and its next stage's bit (cartridge/read/script.h).
using cartridge::kFinalBattleScrollCommand;
using cartridge::kNextStageBit;

// Whether a script stops battle time for all its frames, read from the cartridge's script queue
// (cartridge::scriptStopsTime()) or from the port's script: it plays a battle event other than Gau's ($1B) and
// Wrexsoul's ($1F). A script that follows the final battle's scroll command ($0C, BtlGfx_0c
// btlgfx_main.asm:135) stops time as well, which neither form of the script shows: each side of the comparison
// knows it from the scroll asked for — kScrollFinalBattle on the cartridge's side, ScrollFinalBattleBackground on
// the port's — until the loop's next frame wait.
using cartridge::scriptStopsTime;
[[nodiscard]] bool scriptStopsTime(const battle::RunBattleScript& script);

// What a request shows, and what a graphics call shows, in the same words: the menu opened, closed or
// refreshed and whose, a script command by command (scriptShown(), its lines joined with "; "), the
// monsters' names, an item obtained, the scene opened, scrolled or closed, the fanfare or the
// celebration. Nothing for a frame wait ($01), the port's waits (a script holding one Wait: the
// celebration's menus closing and the wrap-up's) and the items obtained merged ($0A), which have no
// request. A call shows as the requests requestsOf() (cartridge/read/requests.h) answers for it show in a won
// battle's end, `script` the script it played as readScript() read it; requestsOf() throws for a command with no
// request.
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
// The cells a battle program landing past a table read first that the read-set gate over the landing passes by their
// measured writers (cartridge::cells::writersOf()): a count of cells for each holder of the first fight's writer, and
// how many of them the second battle's writer gives another holder. Each is a cell whose byte another program's port,
// or nothing since power-on, makes on the console.
struct LandingReadsByHolder {
    std::array<std::size_t, cartridge::cells::kLandingReadHolders> cells{};
    std::size_t holdersDiffer = 0;
};

// One line naming the counts, holder by holder: "the landing's reads by holder: the battle program 0, ...".
[[nodiscard]] std::string landingReadsByHolderLine(const LandingReadsByHolder& counts);

// A whole battle checked: what differed, the two battles as run, and, for a battle that jumped past a table, the
// cells its landing read first counted by holder.
struct BattleCheck {
    std::string differences;
    WholeBattleResult cartridge;
    PortBattle port;
    LandingReadsByHolder landingReadsByHolder;
};

}  // namespace ostinato::trace
