// The player's records taken in, and a command's advance wait and aim at choice, each run on the cartridge
// over a laid loop step, on the frame its callers give it, and checked against the port. The advance wait runs on
// three of its callers' frames: a party member's command from QueueAction's routines (battle_main.asm:567), Rage,
// Dance and Magitek from their random choosers (:607), and a monster's from its script (:4442). Its other callers'
// frames are not laid, and no case stands for them: X-Magic's second spell (:559), a pending action's delay
// (:524) and a Muddled monster's command (RandMonsterAction :1054).

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_state.h"
#include "ostinato/battle_command_id.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/routines.h"
#include "scenarios/battle/battle_cells.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace cartridge::detail;

namespace {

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

// A line naming `side`'s byte where it is not the listing's reading of it.
std::string listingDifference(const char* what, const char* side, std::uint8_t found, std::uint8_t listing) {
    if (found == listing) {
        return {};
    }
    char text[128];
    std::snprintf(text, sizeof text, "%s: %s %02X listing %02X\n", what, side, found, listing);
    return text;
}

}  // namespace

RoutineOnAStep DamageOracle::runOnALaidStep(const LoopStep& step, const std::function<void()>& inFlight,
                                            const std::function<void()>& routine) {
    layer_.byteAboveRngPosition = step.byteAboveRngPosition;
    writeBattleState(step.state);
    RoutineOnAStep run = runAsItStands(inFlight, routine);
    layer_.byteAboveRngPosition.reset();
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
    lastFrameBottom_.reset();
    call(routine);
    onALaidStep_ = false;
    run.frameBottom = std::exchange(lastFrameBottom_, std::nullopt);
    run.writes = std::exchange(writtenSincePoint_, {});
    run.reads = unwrittenReads();
    const std::vector<std::uint8_t> after = machine_.read(cells);
    std::copy(after.begin(), after.end(), run.after.begin());
    return run;
}

std::string DamageOracle::stepRoutineDifferences(const LoopStep& step, const battle::BattleState& after,
                                                 const RoutineOnAStep& run) {
    layer_.byteAboveRngPosition = step.byteAboveRngPosition;
    // The graphics program's cells, which no routine of the battle program writes, are held to what the routine
    // found; the rest is held to the port's state after its side of the routine.
    std::string lines = named("the state", compareBattleState(after, run.after, &run.before));
    lines += named("write-set gate", uncoveredWrites(after, run.writes, &run.after));
    lines += named("carried-read gate",
                   carriedReads(step.state, run.reads, &run.before, CarriedFrom::AStep));
    lines += named("below-the-frame gate", readsBelowTheFrame(run));
    layer_.byteAboveRngPosition.reset();
    return lines;
}

std::string DamageOracle::readsBelowTheFrame(const RoutineOnAStep& run) {
    if (!run.frameBottom) {
        return {};
    }
    std::string lines;
    char text[80];
    for (const UnwrittenRead& read : run.reads) {
        if (onTheStackBelow(read.at, *run.frameBottom)) {
            std::snprintf(text, sizeof text, "$7E:%04X read below the frame, %02X\n", read.at & 0xFFFF, read.value);
            lines += text;
        }
    }
    return lines;
}

RoutineOnAStep DamageOracle::intake(const IntakeCase& c) {
    // The ring is laid from the place the machine holds (layBattleAsTheCartridgeHoldsIt()).
    writeByte(kRecordsNext, c.recordsNext);
    // The clock takes the records in from the loop's frame wait: the loop's call of the graphics program, its
    // narrow index registers and status, BtlGfx_01's wide ones (X the frame wait's place in the command table, Y the
    // loop's), the clock's call and status, and the clock's call of the intake.
    const RoutineOnTheLoopsFrame frame{
        .to = kGetPlayerAction,
        .belowTheLoop = frameOf({returnBytes(kLoopFrameWaitCall),
                                 {c.loopsX, c.loopsY, kByteWideStatus},
                                 longReturnBytes(kExecBtlGfxExtCall),
                                 {static_cast<std::uint8_t>(kIndexAtTheFrameWait >> 8),
                                  static_cast<std::uint8_t>(kIndexAtTheFrameWait & 0xFF), 0, c.loopsY},
                                 longReturnBytes(kBtlGfx01ClockCall),
                                 {kByteWideStatus},
                                 returnBytes(kUpdateBattleTimeIntakeCall)}),
        .in = {},
        .partyZLevel = c.step.state.partyZLevel,
        .exitKey = kAfterTheIntakeKey};
    return runOnALaidStep(c.step, [] {}, [&] { callOnItsFrame(frame); });
}

RoutineOnAStep DamageOracle::aim(const AimCase& c) {
    const auto command = static_cast<std::uint16_t>(static_cast<std::uint8_t>(c.command.command) |
                                                    static_cast<std::uint8_t>(c.command.attack) << 8);
    const auto offset = static_cast<std::uint8_t>(slotIndex(c.actor));
    RoutineOnTheLoopsFrame frame{.to = kCalcCmdDelay,
                                 .in = {.a = command, .x = offset},
                                 .partyZLevel = c.step.state.partyZLevel};
    if (c.actor.isCharacter()) {
        // A party member's command as its random chooser picks it: Rage, Dance and Magitek through the call their
        // choosers share (:607), every other through QueueAction's routines' own (:567).
        const BattleCommandId id = c.command.command;
        const bool sharedCall =
            id == BattleCommandId::RAGE || id == BattleCommandId::DANCE || id == BattleCommandId::MAGITEK;
        frame.belowTheLoop = frameOf({returnBytes(kQueueActionCall),
                                      returnBytes(sharedCall ? kQueueActionRandomDelayCall : kQueueActionDelayCall)});
        frame.exitKey = sharedCall ? kAfterTheRandomDelayKey : kAfterTheMembersDelayKey;
    } else {
        // A monster's command from its script: ExecMonsterAction's call of the script, ExecAI's saved index and
        // status, and the script command's call.
        frame.belowTheLoop = frameOf({returnBytes(kQueueActionCall), returnBytes(kExecMonsterActionAiCall),
                                      {offset, kByteWideStatus}, returnBytes(kExecAiCommandCall),
                                      returnBytes(kAiCommandDelayCall)});
        frame.exitKey = kAfterTheScriptsDelayKey;
    }
    return runOnALaidStep(
        c.step, [&] { writeInFlightWord(kTargets, maskOf(c.command.targets)); }, [&] { callOnItsFrame(frame); });
}

std::string DamageOracle::checkIntake(const IntakeCase& c) {
    const RoutineOnAStep cartridge = intake(c);
    const battle::BattleState port = portIntake(c);
    // The byte below the records the intake left (actorTheIntakeLeaves()): the port's own once it took a command in,
    // the frame interrupt's at the loop's wait when it took none.
    const std::uint8_t portsActor = port.actorLeftBelowTheRecords.value_or(
        cartridge::byteTheInterruptLeaves(kBelowTheRecordsActor, kLoopsFrameWaitStackPointer));
    const std::uint8_t cartridgesActor = cartridge.after[kBelowTheRecordsActor - kWorkRam];
    std::string lines = byteDifference("below the party's records", portsActor, cartridgesActor);
    if (c.leftBelowTheRecords) {
        lines += listingDifference("below the party's records", "port", portsActor, *c.leftBelowTheRecords);
        lines += listingDifference("below the party's records", "cartridge", cartridgesActor, *c.leftBelowTheRecords);
    }
    return lines + stepRoutineDifferences(c.step, port, cartridge);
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
