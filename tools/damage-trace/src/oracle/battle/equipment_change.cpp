// The equipment refresh and the command after it, and a party member's command rows and spells enabled or
// grayed, each run on the cartridge over a laid loop step and checked against the port. Each runs on the frame
// its callers give it: the refresh on the loop's (BattleLoop :74), the command's body on ExecCmd's (:3113), and the
// rows and spells on AfterAction2's (:1360, :1344).

#include "oracle/damage_oracle.h"

#include <cstdint>
#include <optional>
#include <string>

#include "battle/battle_state.h"
#include "battle/battler_set.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"
#include "scenarios/common/report_text.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace detail;
using namespace cartridge::detail;

namespace {

std::string named(const std::string& what, const std::string& lines) {
    return lines.empty() ? std::string{} : what + ":\n" + lines;
}

}  // namespace

DamageOracle::EquipmentChangeRun DamageOracle::equipmentChange(const EquipmentChangeCase& c) {
    EquipmentChangeRun run;
    // The refresh runs on the frame the loop calls it from (BattleLoop :74): an empty slot's refresh reads the
    // record below the first out of that frame.
    // The byte the case's frame work left below the first record lies over the interrupt's.
    const RoutineOnTheLoopsFrame refresh = theRefreshOnTheLoopsFrame(c.step.state.partyZLevel);
    actorLeftByTheFrame_ = c.actorLeftByTheFrame;
    struct Done {
        std::optional<std::uint8_t>& handed;
        ~Done() { handed.reset(); }
    } done{actorLeftByTheFrame_};
    run.refresh = runOnALaidStep(c.step, [] {}, [&] { callOnItsFrame(refresh); });
    // The command after it reads the cells as the refresh left them: what the laying wrote is held as the
    // command check holds it, and a read of a cell the refresh wrote is carried from the refresh, for the
    // carried-read gate to hold against the state the port's refresh left.
    gateFresh_ = false;
    for (const std::uint32_t cell : run.refresh.writes) {
        gateWritten_.erase(cell);
    }
    // Magic's read of $11A4 after its battle event reaches nothing, as in a whole battle
    // (magicEventUndodgeableNext()).
    commandAfterARefresh_ = true;
    magicEventUndodgeablePending_ = false;
    machine_.escapes()[kMagicEventUndodgeableKey].armed(true);
    run.command = commandAsItStands(c.actor, c.command, c.step.state.partyZLevel);
    machine_.escapes()[kMagicEventUndodgeableKey].armed(false);
    magicEventUndodgeablePending_ = false;
    commandAfterARefresh_ = false;
    return run;
}

std::string DamageOracle::checkEquipmentChange(const EquipmentChangeCase& c) {
    const EquipmentChangeRun cartridge = equipmentChange(c);
    const PortEquipmentChange port = portEquipmentChange(c);
    std::string lines = named("the refresh", stepRoutineDifferences(c.step, port.refreshed, cartridge.refresh));
    const LoopStep refreshed{.state = port.refreshed,
                             .byteAboveRngPosition = c.step.byteAboveRngPosition};
    lines += named("the command after it", commandDifferences(refreshed, cartridge.command, port.command));
    return lines;
}

RoutineOnAStep DamageOracle::commandList(const CommandListsCase& c, battle::BattlerSlot member) {
    // AfterAction2 works out the member's rows (:1360) after the action ExecCmd made (:3124).
    const auto offset = static_cast<std::uint8_t>(slotIndex(member));
    const RoutineOnTheLoopsFrame frame{
        .to = kUpdateCmdList,
        .belowTheLoop = frameOf({execCmdsFrame(offset), returnBytes(kExecCmdAfterActionCall),
                                 returnBytes(kAfterAction2CommandListCall)}),
        .in = {.x = offset},
        .partyZLevel = c.step.state.partyZLevel,
        .exitKey = kAfterTheCommandListKey};
    return runOnALaidStep(c.step, [] {}, [&] { callOnItsFrame(frame); });
}

RoutineOnAStep DamageOracle::enabledMagic(const CommandListsCase& c, battle::BattlerSlot member) {
    // AfterAction2 works out the member's spells (:1344) after the action ExecCmd made (:3124).
    const auto offset = static_cast<std::uint8_t>(slotIndex(member));
    const RoutineOnTheLoopsFrame frame{
        .to = kUpdateEnabledMagic,
        .belowTheLoop = frameOf({execCmdsFrame(offset), returnBytes(kExecCmdAfterActionCall),
                                 returnBytes(kAfterAction2EnabledMagicCall)}),
        .in = {.x = offset},
        .partyZLevel = c.step.state.partyZLevel,
        .exitKey = kAfterTheEnabledMagicKey};
    return runOnALaidStep(c.step, [] {}, [&] { callOnItsFrame(frame); });
}

std::string DamageOracle::checkCommandLists(const CommandListsCase& c) {
    std::string lines;
    for (const battle::BattlerSlot member : listedMembers(c)) {
        const RoutineOnAStep rows = commandList(c, member);
        lines += named("the command rows of " + slotText(member),
                       stepRoutineDifferences(c.step, portCommandList(c, member), rows));
        const RoutineOnAStep spells = enabledMagic(c, member);
        lines += named("the spells of " + slotText(member),
                       stepRoutineDifferences(c.step, portEnabledMagic(c, member), spells));
    }
    return lines;
}

}  // namespace ostinato::trace
