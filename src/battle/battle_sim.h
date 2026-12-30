// A battle driven from a frame tick, from its start to the party being handed back.
//
// BattleSim owns one battle and runs both of its clocks from the host's frame. Each frame the host
// first hands its presentation the requests the battle has made, then passes the battle what the
// presentation knows — whether battle time runs this frame (an attack animation lets it run; a battle
// event or the opening animation stops it), whether the presentation is idle (no battle script still
// playing), any commands the player finished choosing, the bytes past the party's records when
// the first party member's sprite sheet changed them this frame, and the byte the frame's work left
// below the first record when it wrote one there after the frame interrupt:
//
//     BattleSim battle(start, party, switches, cartridge.text, cartridge.monsterSprites, executor);
//     while (!battle.result()) {
//         for (const BattleRequest& request : battle.takeRequests()) presentation.handle(request);
//         battle.tick({.timeRunning = presentation.timeRuns(),
//                      .presentationIdle = presentation.idle(),
//                      .playerActions = menu.finishedActions(),
//                      .actorLeftBelowTheRecords = battleInput(shown).actorLeftBelowTheRecords});
//     }
//     for (const BattleRequest& request : battle.takeRequests()) presentation.handle(request);  // the close
//     party = battle.result()->party;
//
// The requests a tick makes are taken on the next frame, before that frame's tick. The battle is built
// with its first request made — the scene's opening — so the first frame's presentation opens the
// scene before the battle's first step.
//
// A tick first takes in the bytes the sheet left, the byte the frame's work left and the player's
// commands. The first tick the presentation is idle enters the loop (enterTheLoop()), before its battle
// time, so the opening's ticks draw random numbers from where the start's rolls left them. Battle time
// then advances on every tick; the battle loop takes its step only on a tick the presentation is idle.
// Once the battle has an outcome the loop takes no more steps: on that tick and
// on every idle tick after it, the executor plays the battle's end on to the next script it asks for
// (ActionExecutor::continueBattleEnd()), so the end's scripts take their frames with battle time
// running through them. When the end has nothing left to play, the party is handed back and the scene
// closes — except for a won stage of the final battle, which scrolls on to the next stage, its play
// clock and frame count counting on from where the end left them, and keeps going. result() stays
// empty until then.
//
// A battle that can reach a jump past one of the battle's tables (jumpsArePossible() in battle/past_a_table.h) is
// run on the cartridge's own battle program beside the port's, when the start hands over the cartridge's image
// (BattleStart::cartridgeImage): the run begins on the first tick, and every tick spends its frame on the run after
// the port's own (cartridge/battle_run.h), the port's state laid into the run's cells at the loop's frame wait. Where
// the port's step jumps past a table — or a win's level-up will, found by playing the end on a copy as the win is
// found — the step is undone to where it began and the run is the battle shown from then on: tick() spends frames on
// it, takeRequests() hands on its requests, state() stays the port's as the step began, and result() is the run's once
// it closes (cartridge::BattleRun::result()); a run that stalls or ends in a reset leaves result() empty, and
// handedCourse() names which. shown() answers with the battle shown either way, the picture's view of it. One side
// jumping where the other does not throws std::logic_error naming the side and the frame. A battle that jumps with
// no run — one given no image, or one that jumps where jumpsArePossible() said it could not — throws
// std::logic_error.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "battle/action_executor.h"
#include "battle/battle_requests.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/past_the_records.h"
#include "battle/player_intake.h"
#include "battle/shown_battle.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"

#include "battle/past_a_table.h"
#include "cartridge/course.h"

namespace ostinato::cartridge {
class BattleRun;
}

namespace ostinato::battle {

// What the presentation tells the battle each frame.
struct BattleInput {
    bool timeRunning = true;
    bool presentationIdle = true;
    // The presentation refreshed a party member's look this frame: a frame the battle waits on, or one of a script's
    // tail. A script's own frames and a fade's refresh none.
    bool lookRefreshed = false;
    std::vector<PlayerAction> playerActions;
    // The bytes past the party's records as the first party member's sprite sheet left them this frame,
    // when a load or a redraw of that sheet changed them (battle/party_looks.h): the battle takes them
    // in place of its own. Empty when the sheet changed nothing.
    std::optional<PastTheRecords> pastTheRecords;
    // The actor of the record below the first (RecordBelowTheFirst::actor) as the presentation's work this frame
    // left it: the data bank a look refresh's sheet load saved (kActorASheetLoadLeaves). Empty when that
    // work left the frame interrupt's byte standing. The battle's own work in the tick (a command taken in, a run
    // roll, a damage-over-time action queued, a menu opened) writes over it, and a refresh this tick of a party
    // slot whose record index is none reads what was written last (BattleState::actorLeftBelowTheRecords).
    std::optional<std::uint8_t> actorLeftBelowTheRecords;
};

class BattleSim {
public:
    // `text`, `sprites` and `executor` must outlive the BattleSim.
    BattleSim(const BattleStart& start, game::Party party, game::BattleSwitches switches, const TextCorpus& text,
              const MonsterSprites& sprites, ActionExecutor& executor);
    ~BattleSim();
    BattleSim(BattleSim&&) noexcept;

    // Run one frame. Does nothing once the battle is over.
    void tick(const BattleInput& input);

    // The requests made since they were last taken, in order.
    std::vector<BattleRequest> takeRequests();

    BattleState& state() { return state_; }
    const BattleState& state() const { return state_; }

    // The battle as the picture reads it this frame (battle/shown_battle.h): the port's own state, or, once the run is
    // the battle shown, the run's cells as its last frame left them.
    [[nodiscard]] ShownBattle shown() const;

    // What the game keeps from the battle, once it is over: empty until the battle's end has played its
    // last script.
    const std::optional<BattleResult>& result() const { return result_; }

    // The run on the cartridge kept beside the battle, when there is one, and whether it is the battle shown.
    [[nodiscard]] const cartridge::BattleRun* run() const noexcept { return run_.get(); }
    [[nodiscard]] cartridge::BattleRun* run() noexcept { return run_.get(); }
    [[nodiscard]] bool shownFromTheCartridge() const noexcept { return shownFromTheRun_; }
    // The run is the battle shown from the first tick: the port's own battle takes no step, and the run's calls are
    // handed on from its opening. Throws std::logic_error with no run, or once a tick has run.
    void showTheRunFromTheFirstTick();
    // The loop has been entered: a tick the presentation was idle on has run (battle::enterTheLoop()).
    [[nodiscard]] bool loopEntered() const noexcept { return loopEntered_; }
    // How the run shown goes; none while the port's battle is shown.
    [[nodiscard]] std::optional<cartridge::HandedCourse> handedCourse() const;

private:
    void finish(const BattleOutcome& outcome);
    void gatherRequests();
    // The run spends this tick's frame, and the jumps the two sides took are matched.
    void spendTheRunsFrame(const BattleInput& input, const BattleState& asTheTickBegan,
                           std::optional<JumpPastATable> portsJump);
    // What the game keeps from the run shown, once it has closed; a run that stalled or ended in a reset hands back
    // nothing.
    void takeTheRunsResult();
    // The step undone to `asTheTickBegan` and the run shown from here.
    void showTheRun(const BattleState& asTheTickBegan);

    BattleStart start_;
    const TextCorpus& text_;
    const MonsterSprites& sprites_;
    ActionExecutor& executor_;
    BattleState state_;
    std::vector<BattleRequest> requests_;
    std::optional<BattleResult> result_;
    // A won final-battle stage's hand-back, held through the scroll: the next stage starts on the tick
    // kFramesFromTheScrollToTheNextStage ticks after the stage's end, with the clocks stepped first.
    struct NextStagePending {
        BattleResult handedBack;
        int ticksLeft = 0;
    };
    std::optional<NextStagePending> nextStage_;
    // The battle can reach a jump past a table, and the run on the cartridge kept beside it.
    // The loop has been entered: the first idle tick has made the loop's first advance.
    bool loopEntered_ = false;
    bool jumpsPossible_ = false;
    std::unique_ptr<cartridge::BattleRun> run_;
    bool shownFromTheRun_ = false;
    // A win's level-up the port's end will jump at, found on a copy: the run's battle program is shown until it
    // takes the same jump.
    std::optional<JumpPastATable> levelUpJumpAhead_;
};

}  // namespace ostinato::battle
