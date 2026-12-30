// The cartridge's battle script walked command by command, each read by its family.

#include "cartridge/read/script.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "cartridge/cells/damage/per_target.h"
#include "cartridge/read/script_families.h"

namespace ostinato::cartridge {

using namespace detail;

std::vector<ScriptCommandRead> readScript(const ScriptBytes& bytes) {
    std::vector<ScriptCommandRead> script;
    std::size_t nextBlock = 0;
    std::size_t nextBuffer = 0;
    const auto block = [&](std::size_t index) -> std::optional<std::span<const std::uint8_t>> {
        const std::size_t at = index * cells::kParamsBlockSize;
        if (at + cells::kParamsBlockSize > bytes.paramsBlocks.size()) {
            return std::nullopt;
        }
        return bytes.paramsBlocks.subspan(at, cells::kParamsBlockSize);
    };
    const auto buffer = [&](std::size_t index) -> std::optional<std::span<const std::uint8_t>> {
        const std::size_t at = index * cells::kNumeralBufferSize;
        if (at + cells::kNumeralBufferSize > bytes.numeralBuffers.size()) {
            return std::nullopt;
        }
        return bytes.numeralBuffers.subspan(at, cells::kNumeralBufferSize);
    };
    const std::span<const std::uint8_t, 6> variables{bytes.messageVariables};
    for (std::size_t at = 0; at + cells::kQueueCommandSize <= bytes.queue.size(); at += cells::kQueueCommandSize) {
        ScriptCommandRead read;
        for (std::size_t i = 0; i < cells::kQueueCommandSize; ++i) {
            read.bytes[i] = bytes.queue[at + i];
        }
        if (read.bytes[0] == kScriptEnd) {
            break;
        }
        // The families read the slot the byte runs; the raw bytes stay in the read.
        QueueCommand command = read.bytes;
        command[0] = scriptSlotOf(read.bytes[0]);
        switch (command[0]) {
        case kNameScriptCommand:
        case kMonsterNameScriptCommand:
            read.command = nameRead(command);
            break;
        case kMessageScriptCommand:
            read.command = messageRead(command, variables);
            break;
        case kNumeralsTogetherScriptCommand:
            if (const auto numerals = buffer(nextBuffer++)) {
                read.command = numeralsTogetherRead(*numerals);
            }
            break;
        case kOneNumeralScriptCommand:
            read.command = numeralRead(command);
            break;
        case kAnimationScriptCommand:
            if (const auto params = block(nextBlock++)) {
                read.command = animationRead(command, *params);
            }
            break;
        case kReflectedScriptCommand:
        case kScatteredScriptCommand:
            if (const auto params = block(nextBlock++)) {
                read.command = bounceRead(command, *params);
            }
            break;
        case kParamsStepScriptCommand:
            ++nextBlock;
            break;
        case kReadyStanceScriptCommand:
            if (const auto params = block(nextBlock)) {
                read.command = partyRead(command, *params);
            }
            break;
        case kStepBackScriptCommand:
        case kPoseResetScriptCommand:
            read.command = partyRead(command, {});
            break;
        case kBattleEventScriptCommand:
        case kMonsterDialogScriptCommand:
        case kFormationScriptCommand:
        case kEntranceScriptCommand:
        case kMonsterAnimationScriptCommand:
            read.command = monstersRead(command);
            break;
        default:
            if (command[0] >= kFirstPoseResetRow && command[0] <= kLastPoseResetRow) {
                read.command = partyRead(command, {});
            }
            break;
        }
        script.push_back(read);
    }
    return script;
}

namespace {

// The battle events that leave battle time running: Gau's arrival and Wrexsoul's.
constexpr std::uint8_t kGauEvent = 0x1B;
constexpr std::uint8_t kWrexsoulEvent = 0x1F;

}  // namespace

bool battleEventStopsTime(std::uint8_t event) {
    return event != kGauEvent && event != kWrexsoulEvent;
}

bool scriptStopsTime(std::span<const std::uint8_t> queue) {
    for (std::size_t at = 0; at + 1 < queue.size() && queue[at] != kScriptEnd; at += cells::kQueueCommandSize) {
        if (scriptSlotOf(queue[at]) == kBattleEventScriptCommand && battleEventStopsTime(queue[at + 1])) {
            return true;
        }
    }
    return false;
}

}  // namespace ostinato::cartridge
