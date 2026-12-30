// The AI's routines among the trace's traced routines (trace/trace_log.h), each proved to be the routine the
// cartridge holds at the address the oracle binds and to return where the oracle's calls of it land.
#pragma once

#include <array>
#include <functional>

#include "cartridge/routines.h"
#include "trace/trace_log.h"

namespace ostinato::trace {

using namespace cartridge::routines;

inline constexpr const TracedRoutine& kTracedInitAi = kTracedRoutines[9];
inline constexpr const TracedRoutine& kTracedExecMonsterAction = kTracedRoutines[10];
inline constexpr const TracedRoutine& kTracedExecAiRetal = kTracedRoutines[11];
inline constexpr std::array<std::reference_wrapper<const TracedRoutine>, 3> kTracedAiCommands{
    kTracedRoutines[12], kTracedRoutines[13], kTracedRoutines[14]};
// Each returns to the instruction after the calls proved below (kOpenings), three bytes on.
static_assert(kTracedInitAi.entry == kInitAi && kTracedInitAi.frameReturn == kInitAiCall + 3 &&
              kTracedInitAi.otherReturns[0] == kSeatedInitAiCall + 3);
static_assert(kTracedExecMonsterAction.entry == kExecMonsterAction &&
              kTracedExecMonsterAction.frameReturn == kExecMonsterActionCall + 3 &&
              kTracedExecMonsterAction.otherReturns[0] == kQueueActionCall + 3);
static_assert(kTracedExecAiRetal.entry == kExecAiRetal && kTracedExecAiRetal.frameReturn == kExecAiRetalCall + 3);
static_assert(kTracedRoutines[12].entry == kAiCommands[0] && kTracedRoutines[13].entry == kAiCommands[1] &&
              kTracedRoutines[14].entry == kAiCommands[2] && kTracedRoutines[12].frameReturn == kCommandCall + 3 &&
              kTracedRoutines[13].frameReturn == kCommandCall + 3 && kTracedRoutines[14].frameReturn == kCommandCall + 3);

}  // namespace ostinato::trace
