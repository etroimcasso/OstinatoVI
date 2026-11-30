// The player's records taken in, and a command's advance wait and aim at choice, each run on the cartridge
// over a laid loop step and checked against the port.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_state.h"

#include "cells/battle/state.h"
#include "cells/damage/per_target.h"
#include "oracle/routines.h"
#include "scenarios/common/bytes.h"

namespace ostinato::trace {

using namespace cells;
using namespace routines;
using namespace detail;

namespace {

// The command and the attack a command is being made with, which CalcCmdDelay sets first (:617-619).
constexpr std::uint32_t kCommandBeingMade = kWorkRam + 0x3A7A;
constexpr std::uint32_t kAttackBeingMade = kWorkRam + 0x3A7B;

std::string named(const std::string& what, const std::string& lines) {
    return lines.empty() ? std::string{} : what + ":\n" + lines;
}

std::string byteDifference(const char* what, unsigned port, unsigned cartridge) {
    if (port == cartridge) {
        return {};
    }
    char text[96];
    std::snprintf(text, sizeof text, "%s: port %04X cartridge %04X\n", what, port, cartridge);
    return text;
}

}  // namespace

RoutineOnAStep DamageOracle::runOnALaidStep(const LoopStep& step, const std::function<void()>& inFlight,
                                            const std::function<void()>& routine) {
    byteAboveRngPosition_ = step.byteAboveRngPosition;
    writeBattleState(step.state, step.boosts);
    RoutineOnAStep run = runAsItStands(inFlight, routine);
    byteAboveRngPosition_.reset();
    return run;
}

RoutineOnAStep DamageOracle::runAsItStands(const std::function<void()>& inFlight, const std::function<void()>& routine) {
    inFlight();
    RoutineOnAStep run;
    const retropp::MemoryRegion cells{.at = kWorkRam, .size = static_cast<std::uint32_t>(run.before.size())};
    const std::vector<std::uint8_t> before = machine_.read(cells);
    std::copy(before.begin(), before.end(), run.before.begin());
    writtenSincePoint_.clear();
    onALaidStep_ = true;
    call(routine);
    onALaidStep_ = false;
    run.writes = std::exchange(writtenSincePoint_, {});
    run.reads = unwrittenReads();
    const std::vector<std::uint8_t> after = machine_.read(cells);
    std::copy(after.begin(), after.end(), run.after.begin());
    return run;
}

std::string DamageOracle::stepRoutineDifferences(const LoopStep& step, const battle::BattleState& after,
                                                 const RoutineOnAStep& run) {
    byteAboveRngPosition_ = step.byteAboveRngPosition;
    std::string lines = named("the state", compareBattleState(after, step.boosts, run.after));
    lines += named("write-set gate", uncoveredWrites(after, step.boosts, run.writes, &run.after));
    lines += named("carried-read gate",
                   carriedReads(step.state, step.boosts, run.reads, &run.before, CarriedFrom::AStep));
    byteAboveRngPosition_.reset();
    return lines;
}

RoutineOnAStep DamageOracle::intake(const IntakeCase& c) {
    // The ring is laid from the place the machine holds (layBattleAsTheCartridgeHoldsIt()).
    writeByte(kRecordsNext, c.recordsNext);
    return runOnALaidStep(c.step, [] {}, [&] {
        getPlayerAction_(0, kByteWideStatus, kBattleDataBank, kBattleDirectPage);
    });
}

RoutineOnAStep DamageOracle::aim(const AimCase& c) {
    const auto command = static_cast<std::uint16_t>(static_cast<std::uint8_t>(c.command.command) |
                                                    static_cast<std::uint8_t>(c.command.attack) << 8);
    return runOnALaidStep(
        c.step, [&] { writeInFlightWord(kTargets, maskOf(c.command.targets)); },
        [&] { calcCmdDelay_(command, slotIndex(c.actor), kByteWideStatus, kBattleDataBank, kBattleDirectPage); });
}

std::string DamageOracle::checkIntake(const IntakeCase& c) {
    const RoutineOnAStep cartridge = intake(c);
    return stepRoutineDifferences(c.step, portIntake(c), cartridge);
}

std::string DamageOracle::checkAim(const AimCase& c) {
    const RoutineOnAStep cartridge = aim(c);
    const PortAim port = portAim(c);
    const auto cell = [&](std::uint32_t at) { return cartridge.after[at - kWorkRam]; };
    std::string lines = byteDifference("the command being made", static_cast<std::uint8_t>(port.command.command),
                                       cell(kCommandBeingMade));
    lines += byteDifference("the attack being made", static_cast<std::uint8_t>(port.command.attack),
                            cell(kAttackBeingMade));
    lines += byteDifference("the targets", maskOf(port.command.targets),
                            static_cast<unsigned>(cell(kTargets) | cell(kTargets + 1) << 8));
    return lines + stepRoutineDifferences(c.step, port.state, cartridge);
}

}  // namespace ostinato::trace
