#include "battle/battle_sim.h"

#include <iterator>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "battle/battle_core.h"
#include "battle/battle_end.h"

#include "cartridge/battle_run.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::battle {

namespace {

std::string jumpNamed(const JumpPastATable& jump) {
    return std::string{jump.where == PastATable::LevelUpBonus ? "a level-up's bonus" : "a command"} + " " +
           std::to_string(jump.index);
}

}  // namespace

BattleSim::BattleSim(const BattleStart& start, game::Party party, game::BattleSwitches switches,
                     const TextCorpus& text, const MonsterSprites& sprites, ActionExecutor& executor)
    : start_(start),
      text_(text),
      sprites_(sprites),
      executor_(executor),
      state_(startBattle(start, party, switches, text, sprites, executor)) {
    jumpsPossible_ = jumpsArePossible(state_);
    if (jumpsPossible_ && !start.cartridgeImage.empty()) {
        run_ = std::make_unique<cartridge::BattleRun>(start, party, switches, sprites);
    }
}

BattleSim::~BattleSim() = default;
BattleSim::BattleSim(BattleSim&&) noexcept = default;

void BattleSim::showTheRunFromTheFirstTick() {
    if (!run_) {
        throw std::logic_error("a battle with no run on the cartridge cannot be shown from it");
    }
    if (run_->begun()) {
        throw std::logic_error("a battle is shown from the cartridge's run from its first tick before any tick has run");
    }
    shownFromTheRun_ = true;
}

void BattleSim::tick(const BattleInput& input) {
    if (result_) {
        return;
    }
    // The run begins on the first tick, before that tick's frame: the battle's start, to the opening's call.
    if (run_ && !run_->begun()) {
        run_->begin();
        if (shownFromTheRun_) {
            // The run's opening call is the scene's opening the battle asked for as it was built: shown from here, its
            // calls after that one are handed on.
            run_->show();
            (void)run_->takeRequests();
        }
    }
    if (shownFromTheRun_) {
        spendTheRunsFrame(input, state_, std::nullopt);
        takeTheRunsResult();
        return;
    }
    // What the first party member's sheet left past the records this frame, in the presentation's tick
    // before this one, and the byte its look refresh left below the first record come before anything the
    // tick does: the graphics program's frame precedes the loop's body (battle_main.asm:72-73). The battle's
    // own work in the tick writes that byte over as it runs, before the step's refresh reads it.
    if (input.pastTheRecords) {
        state_.pastTheRecords = *input.pastTheRecords;
    }
    state_.actorLeftBelowTheRecords = input.actorLeftBelowTheRecords;
    state_.chosenActions.insert(state_.chosenActions.end(), input.playerActions.begin(), input.playerActions.end());
    // From a won stage's end to the next stage's start, battle time is stopped by the scroll (BtlGfx_0c
    // btlgfx_main.asm:135) and the loop takes no step: the play clock and the frame count step on each frame. The
    // stage starts on the frame after the scroll's last, the start's fills having crossed that frame's interrupt
    // before the start seeds its random numbers from the play clock (InitBattle :6056-6067, :6088-6090).
    if (nextStage_) {
        tickBattleTime(state_, false, executor_);
        if (--nextStage_->ticksLeft == 0) {
            state_ = startNextFinalBattleStage(state_, nextStage_->handedBack, start_, text_, sprites_, executor_);
            nextStage_.reset();
        }
        if (run_) {
            spendTheRunsFrame(input, state_, std::nullopt);
        }
        return;
    }
    // The first tick the presentation is idle is the loop's first frame wait, and the loop is entered before it
    // (battle_main.asm:67-68, ahead of the wait at :72-73): the position moves on before that frame's battle time
    // and before the state the run lays. The opening's ticks before it read the numbers where the start left them.
    if (input.presentationIdle && !loopEntered_) {
        loopEntered_ = true;
        enterTheLoop(state_);
    }
    // The state as the step begins, before the clock: what a step that jumps past a table is undone to, and what the
    // run lays at the loop's frame wait.
    std::optional<BattleState> before;
    if (jumpsPossible_ && (input.presentationIdle ||
                           (run_ && run_->parkedAnswer() == cartridge::Battle::Answer::TheLoopsWait))) {
        before = state_;
    }
    const bool hadAnOutcome = state_.outcome.has_value();
    tickBattleTime(state_, input.timeRunning, executor_);
    if (input.presentationIdle) {
        // Once the battle has an outcome, stepBattle() hands it back on every call: from then on each idle
        // tick plays the end on, to the next script it asks for.
        if (const auto outcome = stepBattle(state_, executor_)) {
            // A win whose level-up will jump past the bonuses is found before any of the end plays.
            if (jumpsPossible_ && !hadAnOutcome && std::holds_alternative<BattleWon>(*outcome)) {
                BattleState copy = state_;
                playBattleEnd(copy, executor_, *outcome);
                if (copy.handedToTheCartridge) {
                    levelUpJumpAhead_ = copy.handedToTheCartridge;
                }
            }
            if (!levelUpJumpAhead_ && !state_.handedToTheCartridge &&
                executor_.continueBattleEnd(state_, *outcome)) {
                finish(*outcome);
            }
        }
    }
    const std::optional<JumpPastATable> portsJump = state_.handedToTheCartridge;
    if (!run_ && (portsJump || levelUpJumpAhead_)) {
        const std::string at = jumpNamed(portsJump ? *portsJump : *levelUpJumpAhead_);
        throw std::logic_error(
            jumpsPossible_ ? "the battle jumps past a table at " + at +
                                 ", and the battle program that runs on from there is the cartridge's, whose image the "
                                 "battle was not given (BattleStart::cartridgeImage)"
                           : "the battle jumps past a table at " + at +
                                 ", which a battle that starts as this one did cannot reach (jumpsArePossible())");
    }
    if (run_) {
        spendTheRunsFrame(input, before ? *before : state_, portsJump);
        if (portsJump || levelUpJumpAhead_) {
            showTheRun(*before);
        }
    }
}

void BattleSim::spendTheRunsFrame(const BattleInput& input, const BattleState& asTheTickBegan,
                                  std::optional<JumpPastATable> portsJump) {
    const cartridge::FrameShown frame{.timeRunning = input.timeRunning,
                                      .lookRefreshed = input.lookRefreshed,
                                      .presentationIdle = input.presentationIdle,
                                      .partyRuns = asTheTickBegan.partyRunning,
                                      .countdownRunsOut = asTheTickBegan.eventTimerExpired,
                                      .facings = cartridge::detail::maskOf(asTheTickBegan.facingRight),
                                      .handedBelowTheRecords = input.actorLeftBelowTheRecords,
                                      // Once shown, the player plays the run's battle: until then the state laid at
                                      // the run's loop frame wait carries them.
                                      .playerActions = shownFromTheRun_ ? input.playerActions
                                                                        : std::vector<PlayerAction>{}};
    run_->spend(frame, asTheTickBegan);
    const std::optional<JumpPastATable> runsJump =
        run_->jumpedThisFrame() ? std::optional<JumpPastATable>{run_->jumps().back().jump} : std::nullopt;
    const std::string onTheFrame = " on frame " + std::to_string(run_->framesSpent());
    if (shownFromTheRun_) {
        // The level-up the port's end found ahead is the jump the run's battle program takes.
        if (runsJump && levelUpJumpAhead_) {
            if (*runsJump != *levelUpJumpAhead_) {
                throw std::logic_error("the cartridge's battle program jumps past a table at " + jumpNamed(*runsJump) +
                                       onTheFrame + ", where the port's end jumps at " + jumpNamed(*levelUpJumpAhead_));
            }
            levelUpJumpAhead_.reset();
        }
        return;
    }
    if (portsJump && runsJump != portsJump) {
        throw std::logic_error("the port's battle jumps past a table at " + jumpNamed(*portsJump) + onTheFrame +
                               (runsJump ? ", the cartridge's at " + jumpNamed(*runsJump) : ", the cartridge's not"));
    }
    if (runsJump && !portsJump) {
        throw std::logic_error("the cartridge's battle program jumps past a table at " + jumpNamed(*runsJump) +
                               onTheFrame + ", the port's battle not");
    }
}

void BattleSim::takeTheRunsResult() {
    if (run_->course() == cartridge::HandedCourse::Ended) {
        result_ = run_->result();
    }
}

void BattleSim::showTheRun(const BattleState& asTheTickBegan) {
    state_ = asTheTickBegan;
    shownFromTheRun_ = true;
    run_->show();
}

ShownBattle BattleSim::shown() const {
    if (shownFromTheRun_) {
        return run_->shownBattle();
    }
    return shownBattleOf(state_);
}

std::optional<cartridge::HandedCourse> BattleSim::handedCourse() const {
    if (!shownFromTheRun_) {
        return std::nullopt;
    }
    return run_->course();
}

std::vector<BattleRequest> BattleSim::takeRequests() {
    if (shownFromTheRun_ && run_->begun()) {
        return run_->takeRequests();
    }
    if (run_) {
        (void)run_->takeRequests();
    }
    gatherRequests();
    return std::exchange(requests_, {});
}

void BattleSim::gatherRequests() {
    requests_.insert(requests_.end(), std::make_move_iterator(state_.requests.begin()),
                     std::make_move_iterator(state_.requests.end()));
    state_.requests.clear();
}

void BattleSim::finish(const BattleOutcome& outcome) {
    BattleResult handedBack = writeBack(state_);
    const auto* ended = std::get_if<BattleEnded>(&outcome);
    if (ended != nullptr && ended->reason == BattleEndReason::FinalBattleNextStage && ended->nextFormation) {
        state_.requests.push_back(ScrollFinalBattleBackground{});
        gatherRequests();  // this stage's requests stay ahead of the next stage's
        nextStage_ = NextStagePending{.handedBack = std::move(handedBack), .ticksLeft = kFramesFromTheScrollToTheNextStage};
        return;
    }
    state_.requests.push_back(CloseBattleScene{});
    result_ = std::move(handedBack);
}

}  // namespace ostinato::battle
