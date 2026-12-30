// The cartridge's battle program kept running beside the port's own battle, a host frame at a time, and shown from
// the step where the battle jumps through one of its tables past the table's end.
//
//     cartridge::BattleRun run{start, party, switches, sprites};   // start.cartridgeImage hosted on a machine
//     run.begin();                          // on the host's first frame: the battle's start, to the opening's call
//     // ... on every host frame, after the port's own battle has run its frame:
//     run.spend(frameShown, stateAsTheFrameBegan);
//     if (run.jumpedThisFrame()) { /* the port's step jumped too: its battle is the run's from here */ run.show(); }
//     // ... once shown, the presentation plays the run's requests:
//     for (const battle::BattleRequest& request : run.takeRequests()) presentation.handle(request);
//
// The run is the shipped game's battle program on a machine hosting the player's cartridge, entered as the field
// enters it (cartridge/frame/field_stack.h) and answered as the graphics program answers it (cartridge/battle.h).
// A graphics call whose answer spends frames — the opening ($00), a frame wait ($01), a script ($04), the
// celebration ($08) — parks the machine at the call, and the host's frames spend the answer:
//
//   - the opening: each frame the presentation is still busy spends one of the opening's frames, no look refreshed;
//     the first frame it is idle ends the opening, the battle goes on to the loop's frame wait, and that frame is the
//     wait's;
//   - the loop's frame wait: until the run is shown, the port's state as the frame began is laid first
//     (layTheWait()); once shown, nothing of the port's state is laid; the frame is the wait's own, its look refresh
//     and clock run on the loop's frame; while the presentation is busy after it (a fade), each frame is the graphics
//     program's own; the first idle frame ends the wait, and the battle runs its step on to the next call that spends
//     frames;
//   - a wrap-up's frame wait: one frame, and the battle goes on;
//   - a script and the celebration: each frame is theirs, the first with a look refreshed the script's tail's first;
//     the first idle frame ends them.
//
// Once shown, on every frame, whichever call it belongs to, the actions the player finished choosing on it are laid
// into the player's records as the frame begins, over the machine's records as they stand, and the frame's clock takes
// them in (spend()).
//
// Every other call is answered inside it and the battle goes on at once. Until shown, the run's calls ask nothing of
// the presentation; once shown, every call from the start of the frame it was shown on is handed on as the port's
// requests (requestsOf(), cartridge/read/requests.h), but for an item added once the end has merged the items obtained
// ($05 after the end's $0A: a drop, the colosseum's prize), which the port's end obtains and merges with its message
// alone and so asks nothing for.
//
// The run watches the nine places its end check decides how the battle ends (the special endings' entries, the
// timer's and Zone Eater's marks, the loss's and the win's calls; routines.h), and the first it reaches is the
// battle's ending. When the run closes, its result is what the game keeps, read off the cells as the field takes it
// back (cartridge::resultOn(), cartridge/read/write_back.h) with that ending as its outcome:
//
//     if (run.course() == cartridge::HandedCourse::Ended) party = run.result()->party;
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "battle/battle_requests.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/past_a_table.h"
#include "battle/shown_battle.h"
#include "data/monster_sprites.h"
#include "game/battle_switches.h"
#include "game/character_record.h"

#include "cartridge/battle.h"
#include "cartridge/calls.h"
#include "cartridge/course.h"
#include "cartridge/frame/field_stack.h"
#include "cartridge/lay/script_places.h"
#include "cartridge/lay/state_layer.h"
#include "cartridge/machine.h"
#include "cartridge/machine_cells.h"
#include "cartridge/read/script.h"
#include "cartridge/read/write_back.h"

namespace ostinato::cartridge {

// One host frame as the presentation played it: whether battle time ran, whether it refreshed a party member's look,
// whether it is idle, what the graphics program's interrupt lays on the frame — the party running, a story countdown
// run out, the battlers facing right (one mask, $2F50-$2F51's form) — the byte the presentation's work left below
// the first record (battle::BattleInput::actorLeftBelowTheRecords), and the actions the player finished choosing on
// the frame (battle::BattleInput::playerActions).
struct FrameShown {
    bool timeRunning = true;
    bool lookRefreshed = false;
    bool presentationIdle = true;
    bool partyRuns = false;
    bool countdownRunsOut = false;
    std::uint16_t facings = 0;
    std::optional<std::uint8_t> handedBelowTheRecords;
    std::vector<battle::PlayerAction> playerActions;
};

// A jump past a table the run's battle program took, and the host frame it took it on, counted from the run's first.
struct RunJump {
    battle::JumpPastATable jump;
    std::uint64_t frame = 0;
};

// The battle's cells ($7E:0000-3FFF) as the run's battle program reached a loop frame wait, before anything is laid
// at it and before its frame runs, with the machine's frames run before it, the wait's call's place among the run's
// calls, and, once the calls are handed on as requests (takeRequests()), how many of that taking's requests the calls
// before the wait's made.
struct WaitReached {
    std::array<std::uint8_t, 0x4000> cells{};
    std::uint64_t frame = 0;
    std::size_t call = 0;
    std::size_t requestsBefore = 0;
};

class BattleRun final : private MachineHooks, private BattleHooks {
public:
    // A run of the battle `start` starts, with `party` and `switches`, on a machine hosting `start.cartridgeImage`,
    // its monster scripts' places from `start.aiScriptPointers`; `sprites` lays out the pincer sides. `start`'s image
    // and `sprites` must outlive the run. Throws std::logic_error with no image, and what cartridge::Machine throws
    // for an image whose routines are not where the US cartridges hold them.
    BattleRun(const battle::BattleStart& start, const game::Party& party, const game::BattleSwitches& switches,
              const MonsterSprites& sprites);

    BattleRun(const BattleRun&) = delete;
    BattleRun& operator=(const BattleRun&) = delete;

    // The machine started to its reset code, the field's cells the start reads laid, and the field's call made: the
    // battle's start runs to the opening's call, where the machine parks. Called once, on the host's first frame,
    // before that frame is spent. Throws std::logic_error when called again.
    void begin();
    [[nodiscard]] bool begun() const noexcept { return begun_; }

    // One host frame spent on the call the run is parked at, by the rules above; `asTheFrameBegan` is the port's
    // state as the frame began, laid at the loop's frame wait before the wait's frame until the run is shown. Once
    // shown, `frame`'s player actions are laid into the player's records as the frame begins, whatever call the run is
    // parked at, and the frame's clock takes them in. Does nothing once the run has settled. Throws std::logic_error
    // before begin().
    void spend(const FrameShown& frame, const battle::BattleState& asTheFrameBegan);
    // The port's state laid into the cells at the loop's frame wait the run is parked at: the battle's cells, what
    // lies past the party's records, and the frame interrupt's frame with `handedBelowTheRecords` over $15DB.
    void layTheWait(const battle::BattleState& state, std::optional<std::uint8_t> handedBelowTheRecords);

    // The run's battle is the one shown from now on: its calls from the start of the current frame on are handed on
    // as requests.
    void show();
    [[nodiscard]] bool shown() const noexcept { return shown_; }
    // The run's battle as the picture reads it (battle/shown_battle.h), read off the cells when the run is shown and
    // after every frame spent from then on; a run that has settled keeps the last one read. Before the run is shown
    // it holds nothing of the run's.
    [[nodiscard]] const battle::ShownBattle& shownBattle() const noexcept { return shownBattle_; }
    // The requests of the calls the run made since they were last taken, once shown; none before. Throws
    // std::logic_error for a call with no request (requestsOf()).
    [[nodiscard]] std::vector<battle::BattleRequest> takeRequests();

    // How the run goes, and what the game keeps once it has closed.
    [[nodiscard]] HandedCourse course() const noexcept { return battle_.course(); }
    // A stalled run stalled where the engine's guard abandoned its battle program (a landing that runs on without
    // reaching a graphics call), not at a loop frame wait by rule.
    [[nodiscard]] bool stalledAtTheGuard() const noexcept { return stalledAtTheGuard_; }
    // What the game keeps from the run's battle: read when the run closes (HandedCourse::Ended), and empty while it
    // runs and for a run that stalled or ended in a reset.
    [[nodiscard]] const std::optional<battle::BattleResult>& result() const noexcept { return result_; }
    // The cells the result is read against, as they stood when the battle program began.
    [[nodiscard]] const RunBeginning& beginning() const noexcept { return beginning_; }
    // The ending the battle program decided, once its end check has reached one of the nine places.
    [[nodiscard]] const std::optional<battle::BattleOutcome>& ending() const noexcept { return ending_; }
    // The jumps past a table the run's battle program took, in order, and whether it took one on the current frame.
    [[nodiscard]] const std::vector<RunJump>& jumps() const noexcept { return jumps_; }
    // The loop frame waits the battle program has reached in all, and the cells as it reached each one since they were
    // last taken, oldest first.
    [[nodiscard]] std::size_t waitsReached() const noexcept { return waitsReached_; }
    [[nodiscard]] std::vector<WaitReached> takeWaitsReached() { return std::exchange(waitsSinceTaken_, {}); }
    [[nodiscard]] bool jumpedThisFrame() const noexcept { return !jumps_.empty() && jumps_.back().frame == frame_; }
    // The host frames spent since begin(), and the machine's frames run.
    [[nodiscard]] std::uint64_t framesSpent() const noexcept { return frame_; }
    [[nodiscard]] std::uint64_t framesRun() const { return battle_.framesRun(); }
    // The call the run is parked at, and the answer it spends.
    [[nodiscard]] Battle::Answer parkedAnswer() const { return battle_.answerUnderWay(); }
    // Whether the run's battle program has stopped the party's running for the rest of the battle (Battle::runningStopped()).
    [[nodiscard]] bool runningStopped() const { return battle_.runningStopped(); }

    [[nodiscard]] Machine& machine() noexcept { return machine_; }

private:
    // The machine's hooks.
    std::uint16_t enterTheBattle(std::uint16_t stackPointer) override;
    void battleProgramBegan() override;
    void loopResumed() override;
    void reachedTheFrameWait() override;
    std::uint16_t endTheStep(std::uint16_t stackPointer, bool closed) override;
    std::uint16_t leaveTheStep(std::uint16_t stackPointer) override;
    std::uint16_t graphicsCalled(const GraphicsCall& call) override;
    std::uint16_t resetVectorReached(std::uint16_t stackPointer) override;
    void soundCalled(const SoundCall& call) override;
    // The battle's hooks.
    void atTheLoopsFrameWait(const GraphicsCall& call) override;
    void afterTheLoopsFrame() override;
    void scriptRead(const std::vector<ScriptCommandRead>& script) override;
    void clockRuns(bool running) override;

    // The end check reached the place it decides `ending` at; the first such place is the battle's ending.
    void endingDecided(battle::BattleOutcome ending);
    // The index a jump past a table is about to take, read where `where`'s instruction takes it.
    void indexAboutToBeTaken(battle::PastATable where);
    // The battle goes on from the call it is parked at, to its next park, its close, or a stall.
    void resume();
    // After the battle went on from the field's call or a resume: a command with no answer thrown, and a call that
    // came back neither parked nor settled stalled.
    void afterTheBattleWentOn();
    // One host frame spent on the call parked at (spend()).
    void spendTheFrame(const FrameShown& frame, const battle::BattleState& asTheFrameBegan);
    // The frame the host played, as the answer spends it.
    [[nodiscard]] static Frame frameOf(const FrameShown& shown, bool refreshesALook);
    void settle();

    // A call the run made, with the script it played as the graphics program read it, and whether it is handed on
    // as requests.
    struct Made {
        GraphicsCall call;
        std::vector<ScriptCommandRead> script;
        bool handedOn = true;
        // A name update that drew the names and spent a frame (Battle::Answer::ANamesRedraw).
        bool namesRedrawn = false;
    };

    battle::BattleStart start_;
    game::Party party_;
    game::BattleSwitches switches_;
    Machine machine_;
    MachineCells cells_;
    ScriptPlaces places_;
    StateLayer layer_;
    FieldStack stack_;
    Battle battle_;

    bool begun_ = false;
    bool shown_ = false;
    bool settled_ = false;
    bool stalledAtTheGuard_ = false;
    std::uint64_t frame_ = 0;
    // The frames spent on the call parked at.
    std::uint64_t spentOnTheCall_ = 0;
    // A graphics call's answer is running, and the clock is not running inside it: what the battle program's code
    // reaches then is the graphics program's.
    bool answering_ = false;
    bool answeringBeforeTheClock_ = false;
    // A command the battle program asked for that has no answer (the menu queue's position).
    std::optional<std::uint8_t> unanswered_;
    std::vector<RunJump> jumps_;
    std::size_t waitsReached_ = 0;
    std::vector<WaitReached> waitsSinceTaken_;
    // The cells the result is read against, taken once the start is laid; the ending decided; the result.
    bool begunTheBattleProgram_ = false;
    RunBeginning beginning_;
    std::optional<battle::BattleOutcome> ending_;
    // The end check has decided an ending since the loop's last frame wait, and the end has merged the items obtained
    // since.
    bool inTheEnd_ = false;
    bool mergedInTheEnd_ = false;
    std::optional<battle::BattleResult> result_;
    battle::ShownBattle shownBattle_;
    // The calls made from the start of the current frame, and the ones still to be handed on once shown.
    std::size_t firstCallOfTheFrame_ = 0;
    std::vector<Made> calls_;
    std::size_t handedOn_ = 0;
};

}  // namespace ostinato::cartridge
