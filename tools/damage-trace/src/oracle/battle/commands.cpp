// A battle command's body run on the cartridge over a laid loop step and checked against the port.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_state.h"

#include "cells/ai/ai.h"
#include "cells/damage/frame.h"
#include "cells/damage/per_target.h"
#include "oracle/battle/script_read.h"
#include "oracle/routines.h"
#include "scenarios/battle/script_shown.h"
#include "scenarios/common/bytes.h"

namespace ostinato::trace {

using namespace cells;
using namespace routines;
using namespace detail;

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

std::string scriptDifferences(const std::vector<std::string>& port, const std::vector<std::string>& cartridge) {
    std::string lines;
    const std::size_t longer = std::max(port.size(), cartridge.size());
    for (std::size_t i = 0; i < longer; ++i) {
        const std::string ours = i < port.size() ? port[i] : std::string{"nothing"};
        const std::string theirs = i < cartridge.size() ? cartridge[i] : std::string{"nothing"};
        if (ours != theirs) {
            lines += "command " + std::to_string(i) + ": port " + ours + "; cartridge " + theirs + "\n";
        }
    }
    return lines;
}

}  // namespace

DamageOracle::CommandRun DamageOracle::command(const CommandCase& c) {
    const auto command = static_cast<std::uint8_t>(c.command.command);
    const auto attack = static_cast<std::uint8_t>(c.command.attack);
    CommandRun run;
    run.cells = runOnALaidStep(
        c.step,
        [&] {
            writeCommandStart();
            writeByte(kCommand, command);
            writeByte(kCommandAttack, attack);
            writeByte(kQueuedCommand, command);
            writeByte(kQueuedAttack, attack);
            writeWord(kCommandTargets, maskOf(c.command.targets));
            writeByte(kActionCost, c.command.mpCost);
        },
        [&] { commandBodies_[command](slotIndex(c.actor), kByteWideStatus, kBattleDataBank, kBattleDirectPage); });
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

std::string DamageOracle::checkCommand(const CommandCase& c) {
    const CommandRun cartridge = command(c);
    const PortCommand port = portCommand(c);
    std::string lines = named("the script", scriptDifferences(scriptShown(port.script, text()),
                                                              scriptShown(cartridge.script, text())));
    return lines + stepRoutineDifferences(c.step, port.state, cartridge.cells);
}

}  // namespace ostinato::trace
