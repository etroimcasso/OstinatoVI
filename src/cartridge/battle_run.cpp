// The cartridge's battle program kept running beside the port's battle a host frame at a time
// (cartridge/battle_run.h).

#include "cartridge/battle_run.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "retropp/guest_escape.h"
#include "retropp/memory_region.h"

#include "battle/battle_end.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/lay/laid.h"
#include "cartridge/past_a_table.h"
#include "cartridge/read/requests.h"
#include "cartridge/read/shown_battle.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;

namespace {

std::span<const std::uint8_t> imageOf(const battle::BattleStart& start) {
    if (start.cartridgeImage.empty()) {
        throw std::logic_error("a battle kept running on the cartridge needs the cartridge's image "
                               "(BattleStart::cartridgeImage)");
    }
    return start.cartridgeImage;
}

// The nine places the end check decides the ending at, and their escapes' keys.
constexpr std::array<const char*, 9> kEndingMarkKeys{
    kBattleEnd01Key, kBattleEnd02Key, kBattleEnd03Key, kBattleEnd04Key, kBattleEnd05Key,
    kTimerEndsTheBattleKey, kZoneEaterEndsTheBattleKey, kLoseBattleCallKey, kWinBattleCallKey};

}  // namespace

BattleRun::BattleRun(const battle::BattleStart& start, const game::Party& party, const game::BattleSwitches& switches,
                     const MonsterSprites& sprites)
    : start_(start),
      party_(party),
      switches_(switches),
      machine_(imageOf(start), *this),
      cells_(machine_),
      places_(start.aiScriptPointers),
      layer_(cells_, places_),
      stack_(machine_, cells_,
             [this](std::uint16_t waitStackPointer) { battle_.layTheInterruptsFrameAtAWait(waitStackPointer); }),
      battle_(machine_, cells_, stack_, static_cast<BattleHooks&>(*this), start.danceKeptRun) {
    battle_.useMonsterSprites(sprites);
    // Where the battle program takes an index into one of its two tables, the index is read; one past the table is a
    // jump the run records, and the battle program goes on into what lies past the table as the console's does.
    const auto observe = [this](battle::PastATable where) {
        return [this, where](retropp::Vm&, std::uint32_t) { indexAboutToBeTaken(where); };
    };
    machine_.vm().registerEscapes(retropp::escapes(
        retropp::GuestEscape{.key = kLevelUpBonusIndexKey, .at = kLevelUpBonusIndex,
                             .handler = observe(battle::PastATable::LevelUpBonus), .armed = false},
        retropp::GuestEscape{.key = kCommandIndexKey, .at = kCommandIndex,
                             .handler = observe(battle::PastATable::Command), .armed = false},
        retropp::GuestEscape{.key = kAttacksCommandIndexKey, .at = kAttacksCommandIndex,
                             .handler = observe(battle::PastATable::Command), .armed = false}));
    // Where the end check decides the ending, the decision is recorded and the battle program goes on.
    const auto decides = [this](battle::BattleOutcome ending) {
        return [this, ending](retropp::Vm&, std::uint32_t) { endingDecided(ending); };
    };
    using battle::BattleEndReason;
    machine_.vm().registerEscapes(retropp::escapes(
        retropp::GuestEscape{.key = kBattleEnd01Key, .at = kBattleEnd01,
                             .handler = decides(battle::BattleEnded{.reason = BattleEndReason::RanOutOfTime}),
                             .armed = false},
        retropp::GuestEscape{.key = kBattleEnd02Key, .at = kBattleEnd02,
                             .handler = decides(battle::BattleEnded{.reason = BattleEndReason::GauLeapt}),
                             .armed = false},
        retropp::GuestEscape{.key = kBattleEnd03Key, .at = kBattleEnd03,
                             .handler = decides(battle::BattleLost{.message = battle::kMessageBanonFell}),
                             .armed = false},
        retropp::GuestEscape{.key = kBattleEnd04Key, .at = kBattleEnd04WrapUpCall,
                             .handler = decides(battle::BattleEnded{.reason = BattleEndReason::EndNow}),
                             .armed = false},
        retropp::GuestEscape{.key = kBattleEnd05Key, .at = kBattleEnd05,
                             .handler = decides(battle::BattleEnded{.reason = BattleEndReason::RagesLearned}),
                             .armed = false},
        retropp::GuestEscape{.key = kTimerEndsTheBattleKey, .at = kTimerEndsTheBattle,
                             .handler = decides(battle::BattleEnded{.reason = BattleEndReason::TimerExpired}),
                             .armed = false},
        retropp::GuestEscape{.key = kZoneEaterEndsTheBattleKey, .at = kZoneEaterEndsTheBattle,
                             .handler = decides(battle::BattleEnded{.reason = BattleEndReason::EatenByZoneEater}),
                             .armed = false},
        // The loss shows the annihilated message unless a character fights in the colosseum, which the end check
        // reads at the colosseum cell and passes on as no message (:11918-11921, ShowMsg :15605-15606).
        retropp::GuestEscape{.key = kLoseBattleCallKey, .at = kLoseBattleCall,
                             .handler =
                                 [this](retropp::Vm& vm, std::uint32_t) {
                                     const bool colosseum =
                                         vm.read(retropp::MemoryRegion{.at = kColosseumCell, .size = 1})[0] != 0;
                                     endingDecided(battle::BattleLost{
                                         .message = colosseum ? std::nullopt
                                                              : std::optional<std::uint8_t>(battle::kMessageAnnihilated)});
                                 },
                             .armed = false},
        retropp::GuestEscape{.key = kWinBattleCallKey, .at = kWinBattleCall,
                             .handler = decides(battle::BattleWon{}), .armed = false}));
}

void BattleRun::begin() {
    if (begun_) {
        throw std::logic_error("a battle run on the cartridge begins once");
    }
    begun_ = true;
    machine_.start();
    retropp::Vm::SNES& vm = machine_.vm();
    for (const char* key : {kGraphicsKey, kSoundKey, kLoopFrameWaitKey, kJmpResetKey, kLevelUpBonusIndexKey,
                            kCommandIndexKey, kAttacksCommandIndexKey}) {
        vm.escapes()[key].armed(true);
    }
    for (const char* key : kEndingMarkKeys) {
        vm.escapes()[key].armed(true);
    }
    // The run's steps go on through the loop's head: a step ends where the battle parks at the loop's frame wait.
    vm.escapes()[kLoopHeadKey].armed(false);
    cells_.beginALay();
    layer_.writeStartScenario(StartScenario{.start = start_,
                                            .cells = PartyCells{.party = party_},
                                            .switches = switches_,
                                            .byteAboveRngPosition = start_.byteAboveRngPosition});
    layer_.byteAboveRngPosition = start_.byteAboveRngPosition;
    battle_.begin();
    stack_.beginOnTheFieldsStack();
    stack_.stepOnTheFieldsStack();
    afterTheBattleWentOn();
}

Frame BattleRun::frameOf(const FrameShown& shown, bool refreshesALook) {
    return Frame{.clockCalled = shown.timeRunning,
                 .refreshesALook = refreshesALook,
                 .partyRuns = shown.partyRuns,
                 .countdownRunsOut = shown.countdownRunsOut,
                 .facings = shown.facings};
}

void BattleRun::layTheWait(const battle::BattleState& state, std::optional<std::uint8_t> handedBelowTheRecords) {
    cells_.beginALay();
    layer_.writeBattleState(state);
    layer_.writePastTheRecords(state.pastTheRecords);
    // The interrupt's frame laid again over what the state's cells wrote, with this frame's byte over $15DB.
    battle_.handedBelowTheRecords() = handedBelowTheRecords;
    if (stack_.parked()) {
        battle_.layWhatTheInterruptLeavesAtTheWait(*stack_.run()->parkedCall, true);
    }
}

void BattleRun::show() {
    shown_ = true;
    handedOn_ = std::min(handedOn_, firstCallOfTheFrame_);
    shownBattle_ = shownBattleFrom(machine_, start_.version, ending_);
}

void BattleRun::spend(const FrameShown& frame, const battle::BattleState& asTheFrameBegan) {
    spendTheFrame(frame, asTheFrameBegan);
    if (shown_) {
        shownBattle_ = shownBattleFrom(machine_, start_.version, ending_);
    }
}

void BattleRun::spendTheFrame(const FrameShown& frame, const battle::BattleState& asTheFrameBegan) {
    if (!begun_) {
        throw std::logic_error("a battle run on the cartridge spends frames once begun");
    }
    if (settled_) {
        return;
    }
    ++frame_;
    // Until shown, the calls of the frames before this one are never handed on.
    if (!shown_) {
        calls_.clear();
        handedOn_ = 0;
    }
    firstCallOfTheFrame_ = calls_.size();
    // The frame as the run spends it: once shown, with the actions the player finished on it, which the battle lays as
    // the frame begins over the machine's records as they stand.
    const auto spent = [&](bool refreshesALook) {
        Frame played = frameOf(frame, refreshesALook);
        if (shown_ && !frame.playerActions.empty()) {
            cells_.beginALay();
            played.playerActions = frame.playerActions;
        }
        return played;
    };
    for (;;) {
        switch (battle_.answerUnderWay()) {
            case Battle::Answer::TheOpening:
                if (!frame.presentationIdle) {
                    battle_.spend(spent(false));
                    ++spentOnTheCall_;
                    return;
                }
                // The opening ends before the first idle frame, which is the loop's first frame wait's.
                battle_.finish();
                resume();
                if (settled_) {
                    return;
                }
                continue;
            case Battle::Answer::TheLoopsWait: {
                // Once shown, the battle is the run's own: nothing of the port's is laid but the player's actions.
                if (spentOnTheCall_ == 0 && !shown_) {
                    layTheWait(asTheFrameBegan, frame.handedBelowTheRecords);
                }
                battle_.spend(spent(frame.lookRefreshed));
                ++spentOnTheCall_;
                if (frame.presentationIdle) {
                    battle_.finish();
                    resume();
                }
                return;
            }
            case Battle::Answer::AWrapUpWait:
                battle_.spend(spent(frame.lookRefreshed));
                battle_.finish();
                resume();
                return;
            case Battle::Answer::AScript:
            case Battle::Answer::TheCelebration:
                battle_.spend(spent(frame.lookRefreshed));
                ++spentOnTheCall_;
                if (frame.presentationIdle) {
                    battle_.finish();
                    resume();
                }
                return;
            case Battle::Answer::ANamesRedraw:
                // A name update that draws spends one frame of the graphics program's own, with no look step
                // (UpdateMonsterNames btlgfx_main.asm:331-336), whatever the presentation shows.
                battle_.spend(spent(false));
                battle_.finish();
                resume();
                return;
            case Battle::Answer::TheScroll:
                // The scroll's frames are its own count, whatever the presentation shows: the next stage's start runs
                // as the last of them ends, the port's battle starting its own on the same tick.
                battle_.spend(spent(false));
                if (++spentOnTheCall_ == static_cast<std::uint64_t>(battle::kFramesFromTheScrollToTheNextStage)) {
                    battle_.finish();
                    resume();
                }
                return;
            case Battle::Answer::None:
                return;
        }
    }
}

void BattleRun::resume() {
    spentOnTheCall_ = 0;
    stack_.resumeTheCall();
    afterTheBattleWentOn();
}

void BattleRun::afterTheBattleWentOn() {
    if (unanswered_) {
        settle();
        throw std::logic_error("the battle program asked the graphics program for command " +
                               std::to_string(*unanswered_) + ", slot " + std::to_string(graphics::slotOf(*unanswered_)) +
                               ", which has no answer");
    }
    // A call that comes back neither parked nor settled was abandoned at the engine's guard.
    if (!stack_.parked() && battle_.course() == HandedCourse::Running) {
        battle_.stall();
        stalledAtTheGuard_ = true;
    }
    if (battle_.course() != HandedCourse::Running) {
        settle();
    }
}

void BattleRun::settle() {
    settled_ = true;
    retropp::Vm::SNES& vm = machine_.vm();
    for (const char* key : {kGraphicsKey, kSoundKey, kLoopFrameWaitKey, kJmpResetKey, kLevelUpBonusIndexKey,
                            kCommandIndexKey, kAttacksCommandIndexKey}) {
        vm.escapes()[key].armed(false);
    }
    for (const char* key : kEndingMarkKeys) {
        vm.escapes()[key].armed(false);
    }
    stack_.endOnTheFieldsStack();
    battle_.end();
    if (battle_.course() == HandedCourse::Ended) {
        result_ = resultOn(vm, beginning_, ending_);
    }
}

void BattleRun::endingDecided(battle::BattleOutcome ending) {
    inTheEnd_ = true;
    if (!ending_) {
        ending_ = std::move(ending);
    }
}

std::vector<battle::BattleRequest> BattleRun::takeRequests() {
    std::vector<battle::BattleRequest> requests;
    if (!shown_) {
        handedOn_ = calls_.size();
        return requests;
    }
    for (; handedOn_ < calls_.size(); ++handedOn_) {
        for (WaitReached& wait : waitsSinceTaken_) {
            if (wait.call == handedOn_) {
                wait.requestsBefore = requests.size();
            }
        }
        if (!calls_[handedOn_].handedOn) {
            continue;
        }
        for (battle::BattleRequest& request : requestsOf(calls_[handedOn_].call, calls_[handedOn_].script)) {
            if (auto* names = std::get_if<battle::RefreshMonsterNames>(&request)) {
                names->takesAFrame = calls_[handedOn_].namesRedrawn;
            }
            requests.push_back(std::move(request));
        }
    }
    return requests;
}

std::uint16_t BattleRun::enterTheBattle(std::uint16_t stackPointer) { return stack_.enterTheBattle(stackPointer); }

void BattleRun::battleProgramBegan() {
    if (stack_.run()) {
        stack_.run()->inTheField = false;
    }
    // The field has saved its page and nothing of the battle has run: the cells the result is read against.
    if (!begunTheBattleProgram_) {
        begunTheBattleProgram_ = true;
        beginning_ = beginningOn(machine_.vm());
    }
}

void BattleRun::loopResumed() {
    if (stack_.run() && stack_.run()->loopStack) {
        const auto top = static_cast<std::uint32_t>(*stack_.run()->loopStack);
        machine_.vm().write(retropp::MemoryRegion{.at = kWorkRam + top - 2, .size = 3}, stack_.run()->underTheResume);
    }
}

void BattleRun::reachedTheFrameWait() { battle_.reachedTheLoopsFrameWait(); }

std::uint16_t BattleRun::endTheStep(std::uint16_t stackPointer, bool closed) {
    if (closed) {
        battle_.close();
    }
    return stack_.leaveTheStep(stackPointer);
}

std::uint16_t BattleRun::leaveTheStep(std::uint16_t stackPointer) { return stack_.leaveTheStep(stackPointer); }

std::uint16_t BattleRun::graphicsCalled(const GraphicsCall& call) {
    // An item added once the end has merged the items obtained is merged at once, and asks nothing of the presentation.
    calls_.push_back(Made{.call = call, .handedOn = !(mergedInTheEnd_ && call.command == graphics::kAddItemObtained)});
    if (inTheEnd_ && call.command == graphics::kMergeItemsObtained) {
        mergedInTheEnd_ = true;
    }
    const bool outer = !battle_.answering();
    answering_ = true;
    struct Answered {
        bool& answering;
        ~Answered() { answering = false; }
    } answered{answering_};
    // A call the clock makes from inside another call's frame is answered whole; one the battle program makes itself
    // is taken, and parks the battle where its answer spends frames.
    const Battle::Answer answer = outer ? battle_.take(call) : Battle::Answer::None;
    if (!outer) {
        battle_.answer(call);
    }
    calls_.back().namesRedrawn = answer == Battle::Answer::ANamesRedraw;
    // A command with no answer ends the run where the bound call has returned: a throw stays out of the machine.
    if (!battle_.runTheCommandsRoutine(call)) {
        unanswered_ = call.command;
        return stack_.leaveByALongReturn();
    }
    if (battle_.course() == HandedCourse::Stalled) {
        return stack_.leaveByALongReturn();
    }
    if (answer != Battle::Answer::None) {
        return stack_.parkAtTheCall(call);
    }
    return call.stackPointer;
}

std::uint16_t BattleRun::resetVectorReached(std::uint16_t) {
    battle_.endInAReset();
    return stack_.leaveByALongReturn();
}

void BattleRun::soundCalled(const SoundCall&) {
    // The sound program's command cell cleared, as its entry clears it once the command is taken.
    const std::array<std::uint8_t, 1> taken{0};
    cells_.write(kWorkRam | kSoundCommandCell, taken, CellWrite::State);
}

void BattleRun::atTheLoopsFrameWait(const GraphicsCall&) {
    // A final battle's next stage is in its loop again.
    inTheEnd_ = mergedInTheEnd_ = false;
    // The cells as the battle program reached the wait: what a host compares with another run of the same battle.
    ++waitsReached_;
    WaitReached wait{.frame = battle_.framesRun(), .call = calls_.size() - 1};
    const std::vector<std::uint8_t> cells =
        machine_.vm().read(retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(wait.cells.size())});
    std::copy(cells.begin(), cells.end(), wait.cells.begin());
    waitsSinceTaken_.push_back(std::move(wait));
}

void BattleRun::afterTheLoopsFrame() {}

void BattleRun::scriptRead(const std::vector<ScriptCommandRead>& script) {
    if (!calls_.empty()) {
        calls_.back().script = script;
    }
}

void BattleRun::clockRuns(bool running) {
    if (running) {
        answeringBeforeTheClock_ = std::exchange(answering_, false);
    } else {
        answering_ = answeringBeforeTheClock_;
    }
}

void BattleRun::indexAboutToBeTaken(battle::PastATable where) {
    if (answering_) {
        return;
    }
    if (const std::optional<std::uint8_t> past = indexPastTheTable(machine_, where)) {
        jumps_.push_back(RunJump{.jump = battle::JumpPastATable{.where = where, .index = *past}, .frame = frame_});
    }
}

}  // namespace ostinato::cartridge
