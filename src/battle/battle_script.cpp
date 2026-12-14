#include "battle/battle_script.h"

#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <variant>

#include "battle/battle_requests.h"

namespace ostinato::battle {

namespace {

// The party slot whose entry in a bounce's params block sits in the block's attacker's place.
constexpr BattlerSlot kBounceEntryInTheAttackersPlace = BattlerSlot::character(1);

}  // namespace

void BattleScriptBuilder::add(BattleScriptCommand command) {
    if (const auto* bounce = std::get_if<ReflectedAttackShown>(&command)) {
        lastParamsAttacker_ = bounce->bouncedTo[static_cast<std::size_t>(kBounceEntryInTheAttackersPlace.index())];
    }
    commands_.push_back(std::move(command));
}

void BattleScriptBuilder::addAnimation(AttackAnimation animation) {
    animationSlot_ = commands_.size();
    commands_.emplace_back(std::move(animation));
}

void BattleScriptBuilder::replaceAnimation(BattleScriptCommand command) {
    if (animationSlot_) {
        commands_[*animationSlot_] = std::move(command);
    }
}

void BattleScriptBuilder::addParams(const AttackAnimationParams& params) {
    params_.push_back(params);
    lastParamsAttacker_ = params.attacker;
}

std::vector<BattleScriptCommand> BattleScriptBuilder::take() {
    for (BattleScriptCommand& command : commands_) {
        auto* animation = std::get_if<AttackAnimation>(&command);
        if (animation == nullptr || params_.empty()) {
            continue;
        }
        animation->params = params_.front();
        params_.pop_front();
    }
    params_.clear();
    animationSlot_.reset();
    lastParamsAttacker_.reset();
    return std::exchange(commands_, {});
}

std::optional<OnlyAWait> onlyAWait(std::span<const BattleScriptCommand> script) {
    if (script.size() != 1) {
        return std::nullopt;
    }
    if (const auto* wait = std::get_if<Wait>(&script.front())) {
        return OnlyAWait{.frames = wait->frames, .theBattlesOwn = false};
    }
    if (const auto* wait = std::get_if<BattleWait>(&script.front())) {
        return OnlyAWait{.frames = wait->frames, .theBattlesOwn = true};
    }
    return std::nullopt;
}

std::optional<OnlyAWait> onlyAWait(const RunBattleScript& script) {
    return onlyAWait(std::span<const BattleScriptCommand>(script.commands));
}

}  // namespace ostinato::battle
