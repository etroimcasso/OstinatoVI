// A battle command's body run on the cartridge over a laid loop step, on the frame ExecCmd gives it (:3113), and
// checked against the port.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_state.h"

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "oracle/battle/script_read.h"
#include "cartridge/routines.h"
#include "scenarios/battle/script_shown.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;
using namespace cartridge::detail;

namespace {

// The low byte of the action's cost, which InitPlayerAction takes from the queue (:408-409).
constexpr std::uint32_t kActionCost = kWorkRam + 0x3A4C;
// The message variables, three bytes each: a battle message's two numbers are the first two.
constexpr std::uint32_t kMessageVariables = kWorkRam + 0x2F35;
// The command that ends a battle script, which the command call adds once the body returns (ExecCmd
// :3114-3116).
constexpr std::uint8_t kEndOfScript = 0xFF;

std::string named(const std::string& what, const std::string& lines) {
    return lines.empty() ? std::string{} : what + ":\n" + lines;
}

}  // namespace

DamageOracle::CommandRun DamageOracle::command(const CommandCase& c) {
    layer_.byteAboveRngPosition = c.step.byteAboveRngPosition;
    writeBattleState(c.step.state);
    CommandRun run = commandAsItStands(c.actor, c.command, c.step.state.partyZLevel);
    layer_.byteAboveRngPosition.reset();
    return run;
}

DamageOracle::CommandRun DamageOracle::commandAsItStands(battle::BattlerSlot actor, const battle::CommandAction& made,
                                                       std::uint8_t partyZLevel) {
    const auto command = static_cast<std::uint8_t>(made.command);
    const auto attack = static_cast<std::uint8_t>(made.attack);
    // The body runs where ExecCmd calls it (:3113), the actor in X and in Y (`txy`, :3102), its return landing
    // past ExecCmd's `lda #$ff`.
    const auto offset = static_cast<std::uint8_t>(slotIndex(actor));
    const RoutineOnTheLoopsFrame body{.to = kBattleProgramBank | kCommandBodies[command],
                                      .belowTheLoop = frameOf({execCmdsFrame(offset), returnBytes(kCommandCall)}),
                                      .in = {.x = offset, .y = offset},
                                      .partyZLevel = partyZLevel,
                                      .exitKey = kAfterTheCommandBodyKey};
    CommandRun run;
    run.cells = runAsItStands(
        [&] {
            writeCommandStart();
            writeByte(kCommand, command);
            writeByte(kCommandAttack, attack);
            writeByte(kQueuedCommand, command);
            writeByte(kQueuedAttack, attack);
            writeWord(kCommandTargets, maskOf(made.targets));
            writeByte(kActionCost, made.mpCost);
        },
        [&] { callOnItsFrame(body); });
    const auto cell = [&](std::uint32_t at) { return run.cells.after[at - kWorkRam]; };
    std::vector<std::uint8_t> queue(run.cells.after.begin() + (kQueue - kWorkRam),
                                    run.cells.after.begin() + (kQueue - kWorkRam) + cell(kQueueEnd));
    queue.push_back(kEndOfScript);
    const auto span = [&](std::uint32_t at, std::uint32_t size) {
        return std::span<const std::uint8_t>{run.cells.after.data() + (at - kWorkRam), size};
    };
    ScriptBytes bytes{.queue = queue,
                      .paramsBlocks = span(kParamsBlocks, kParamsBlocksSpan),
                      .numeralBuffers = span(kNumeralBuffer, kNumeralBuffersSpan)};
    for (std::size_t i = 0; i < bytes.messageVariables.size(); ++i) {
        bytes.messageVariables[i] = cell(kMessageVariables + static_cast<std::uint32_t>(i));
    }
    run.script = readScript(bytes);
    return run;
}

std::string DamageOracle::commandDifferences(const LoopStep& step, const CommandRun& cartridge, const PortCommand& port) {
    std::string lines = named("the script", scriptDifferences(scriptShown(port.script, text()),
                                                              scriptShown(cartridge.script, text())));
    return lines + stepRoutineDifferences(step, port.state, cartridge.cells);
}

std::string DamageOracle::checkCommand(const CommandCase& c) {
    const CommandRun cartridge = command(c);
    return commandDifferences(c.step, cartridge, portCommand(c));
}

}  // namespace ostinato::trace
