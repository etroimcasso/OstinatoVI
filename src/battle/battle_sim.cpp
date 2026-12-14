#include "battle/battle_sim.h"

#include <iterator>
#include <utility>
#include <variant>

#include "battle/battle_core.h"

namespace ostinato::battle {

BattleSim::BattleSim(const BattleStart& start, game::Party party, game::BattleSwitches switches,
                     const TextCorpus& text, const MonsterSprites& sprites, ActionExecutor& executor)
    : start_(start),
      text_(text),
      sprites_(sprites),
      executor_(executor),
      state_(startBattle(start, std::move(party), switches, text, sprites, executor)) {}

void BattleSim::tick(const BattleInput& input) {
    if (result_) {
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
    tickBattleTime(state_, input.timeRunning, executor_);
    if (!input.presentationIdle) {
        return;
    }
    // Once the battle has an outcome, stepBattle() hands it back on every call: from then on each idle
    // tick plays the end on, to the next script it asks for.
    if (const auto outcome = stepBattle(state_, executor_)) {
        if (executor_.continueBattleEnd(state_, *outcome)) {
            finish(*outcome);
        }
    }
}

std::vector<BattleRequest> BattleSim::takeRequests() {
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
        state_ = startNextFinalBattleStage(state_, handedBack, start_, text_, sprites_, executor_);
        return;
    }
    state_.requests.push_back(CloseBattleScene{});
    result_ = std::move(handedBack);
}

}  // namespace ostinato::battle
