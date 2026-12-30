// A battler's advance wait ending, its ready stance among it, run on the cartridge over a laid loop step, on the
// loop's own frame (the loop jumps to it, :130), and checked against the port.

#include "oracle/damage_oracle.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "cartridge/routines.h"
#include "scenarios/battle/script_shown.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace cartridge::detail;

namespace {

std::string named(const std::string& what, const std::string& lines) {
    return lines.empty() ? std::string{} : what + ":\n" + lines;
}

}  // namespace

DamageOracle::StanceRun DamageOracle::stance(const StanceCase& c) {
    layer_.byteAboveRngPosition = c.step.byteAboveRngPosition;
    writeBattleState(c.step.state);
    stanceScript_.clear();
    readingStanceScript_ = true;
    machine_.escapes()[kGraphicsKey].armed(true);
    // The loop jumps to the advance wait's end with the battler in X (:130) and the routine jumps back to the
    // loop's head, where the call ends.
    const RoutineOnTheLoopsFrame frame{.to = kGaugeFull,
                                       .belowTheLoop = {},
                                       .in = {.x = static_cast<std::uint8_t>(slotIndex(c.actor))},
                                       .partyZLevel = c.step.state.partyZLevel,
                                       .exitKey = kLoopHeadKey};
    StanceRun run;
    run.cells = runAsItStands([] {}, [&] { callOnItsFrame(frame); });
    machine_.escapes()[kGraphicsKey].armed(false);
    readingStanceScript_ = false;
    layer_.byteAboveRngPosition.reset();
    run.script = std::move(stanceScript_);
    stanceScript_.clear();
    return run;
}

std::string DamageOracle::checkStance(const StanceCase& c) {
    const StanceRun cartridge = stance(c);
    const PortStance port = portStance(c);
    std::string lines = named("the script", scriptDifferences(scriptShown(port.script, text()),
                                                              scriptShown(cartridge.script, text())));
    return lines + stepRoutineDifferences(c.step, port.state, cartridge.cells);
}

}  // namespace ostinato::trace
