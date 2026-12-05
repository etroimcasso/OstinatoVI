// A battler's advance wait ending, its ready stance among it, run on the cartridge over a laid loop step and
// checked against the port.

#include "oracle/damage_oracle.h"

#include <string>
#include <utility>
#include <vector>

#include "oracle/routines.h"
#include "scenarios/battle/script_shown.h"
#include "scenarios/common/bytes.h"

namespace ostinato::trace {

using namespace cells;
using namespace routines;
using namespace detail;

namespace {

std::string named(const std::string& what, const std::string& lines) {
    return lines.empty() ? std::string{} : what + ":\n" + lines;
}

}  // namespace

DamageOracle::StanceRun DamageOracle::stance(const StanceCase& c) {
    byteAboveRngPosition_ = c.step.byteAboveRngPosition;
    writeBattleState(c.step.state, c.step.boosts);
    stanceScript_.clear();
    readingStanceScript_ = true;
    machine_.escapes()[kGraphicsKey].armed(true);
    machine_.escapes()[kLoopHeadKey].armed(true);
    StanceRun run;
    run.cells = runAsItStands([] {}, [&] {
        gaugeFull_(slotIndex(c.actor), kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    });
    machine_.escapes()[kGraphicsKey].armed(false);
    machine_.escapes()[kLoopHeadKey].armed(false);
    readingStanceScript_ = false;
    byteAboveRngPosition_.reset();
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
