// A battle run on the field's stack, and one routine of the battle run on the frame its callers give it below the
// loop's: the oracle's calls of the runner (cartridge/frame/field_stack.h).

#include "oracle/damage_oracle.h"

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace ostinato::trace {

void DamageOracle::runOnTheFieldsStack(const std::function<void()>& work) { frames_.runOnTheFieldsStack(work); }

void DamageOracle::callOnItsFrame(const RoutineOnTheLoopsFrame& routine) { frames_.callOnItsFrame(routine); }

DamageOracle::RoutineOnTheLoopsFrame DamageOracle::frameWorkOnTheLoopsFrame(const GraphicsCall& call,
                                                                            const std::vector<std::uint8_t>& routineCall,
                                                                            std::uint32_t to, const char* exitKey) {
    return frames_.frameWorkOnTheLoopsFrame(call, routineCall, to, exitKey);
}

void DamageOracle::runTheFrameWork(RoutineOnTheLoopsFrame routine, std::uint8_t status) {
    frames_.runTheFrameWork(std::move(routine), status);
}

void DamageOracle::runOnTheLoopsFrame(RoutineOnTheLoopsFrame routine, const std::function<void()>& work) {
    frames_.runOnTheLoopsFrame(std::move(routine), work);
}

void DamageOracle::stepOnTheFieldsStack() { frames_.stepOnTheFieldsStack(); }

std::uint16_t DamageOracle::enterTheBattle(std::uint16_t stackPointer) { return frames_.enterTheBattle(stackPointer); }

std::uint16_t DamageOracle::leaveTheStep(std::uint16_t stackPointer) { return frames_.leaveTheStep(stackPointer); }

}  // namespace ostinato::trace
