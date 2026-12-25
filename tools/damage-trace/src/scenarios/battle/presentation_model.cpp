// A whole battle's frames: the opening's and each script's, drawn from the model's seed.

#include "scenarios/battle/presentation_model.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <vector>

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"

namespace ostinato::trace {

namespace {

// One battle in this many has a story countdown.
constexpr std::uint64_t kBattlesPerCountdown = 8;

// A generator for one draw: the seed and the place of what is drawn, mixed so neighboring places differ.
std::mt19937_64 generator(std::uint64_t seed, std::uint64_t place) {
    std::seed_seq mixed{static_cast<std::uint32_t>(seed), static_cast<std::uint32_t>(seed >> 32),
                        static_cast<std::uint32_t>(place), static_cast<std::uint32_t>(place >> 32)};
    return std::mt19937_64{mixed};
}

int drawnUpTo(std::mt19937_64& random, int most) {
    return std::uniform_int_distribution<int>{0, most}(random);
}

}  // namespace

std::vector<Frame> PresentationModel::openingFrames() const {
    std::vector<Frame> frames(static_cast<std::size_t>(openingFramesBeforeClock), Frame{.clockCalled = false});
    // The waits that took two frames fall evenly among the clock calls: the frame with no clock comes
    // before the call it delayed, never before the first.
    const int calls = openingClockCalls;
    const int missed = std::min(openingWaitsMissed, std::max(0, calls - 1));
    int nextMissed = 1;
    for (int call = 0; call < calls; ++call) {
        if (nextMissed <= missed && call == nextMissed * calls / (missed + 1)) {
            frames.push_back(Frame{.clockCalled = false});
            ++nextMissed;
        }
        frames.push_back(Frame{.clockCalled = true});
    }
    return frames;
}

std::vector<Frame> PresentationModel::scriptFrames(std::size_t index, ScriptTime time) const {
    std::mt19937_64 random = generator(seed, index);
    std::vector<Frame> frames;
    // The script's own frames, the clock called while battle time runs: for the script after the final
    // battle's scroll, the scroll's with time stopped and then the monsters' exit and entry with it running.
    const int own = drawnUpTo(random, kScriptOwnFramesAtMost);
    frames.insert(frames.end(), static_cast<std::size_t>(own), Frame{.clockCalled = time == ScriptTime::Running});
    if (time == ScriptTime::StoppedThenRunning) {
        const int running = drawnUpTo(random, kScriptOwnFramesAtMost);
        frames.insert(frames.end(), static_cast<std::size_t>(running), Frame{.clockCalled = true});
    }
    // The tail: whole frames of the graphics program, each with a look refresh and the clock.
    frames.insert(frames.end(), static_cast<std::size_t>(battle::kScriptTailFrames),
                  Frame{.clockCalled = true, .refreshesALook = true});
    return frames;
}

std::vector<Frame> PresentationModel::celebrationMenuFrames() const {
    return std::vector<Frame>(static_cast<std::size_t>(celebrationMenuCloseFrames), Frame{.clockCalled = true});
}

std::vector<Frame> PresentationModel::celebrationFanfareFrames() const {
    return std::vector<Frame>(static_cast<std::size_t>(kCelebrationFanfareFrames), Frame{.clockCalled = true});
}

PresentationModel measuredPresentationModel(std::uint64_t seed) {
    return PresentationModel{.seed = seed,
                             .openingFramesBeforeClock = kMeasuredFramesBeforeClock,
                             .openingClockCalls = kMeasuredClockCalls,
                             .openingWaitsMissed = kMeasuredWaitsMissed,
                             .celebrationMenuCloseFrames = 1,
                             .timerRunsOutAt = std::nullopt,
                             .runButtonsHeldFrom = std::nullopt};
}

PresentationModel drawPresentationModel(std::uint64_t seed, std::uint64_t framesAtMost) {
    // The opening's counts are drawn from a place no script takes, and the celebration's from another.
    std::mt19937_64 random = generator(seed, ~std::uint64_t{0});
    std::mt19937_64 celebration = generator(seed, ~std::uint64_t{1});
    PresentationModel model{.seed = seed,
                            .openingFramesBeforeClock = drawnUpTo(random, 2 * kMeasuredFramesBeforeClock),
                            .openingClockCalls = drawnUpTo(random, 2 * kMeasuredClockCalls),
                            .openingWaitsMissed = drawnUpTo(random, 2 * kMeasuredWaitsMissed),
                            .celebrationMenuCloseFrames = 1 + drawnUpTo(celebration, kLongestMenuClose - 1),
                            .timerRunsOutAt = std::nullopt,
                            .runButtonsHeldFrom = std::nullopt};
    if (random() % kBattlesPerCountdown == 0 && framesAtMost > 0) {
        model.timerRunsOutAt = random() % framesAtMost;
    }
    return model;
}

std::optional<std::uint16_t> ModelFrames::facingsOn(std::uint64_t frame) const {
    if (facings_.empty()) {
        return std::nullopt;
    }
    return facings_[std::min<std::size_t>(frame, facings_.size() - 1)];
}

std::optional<battle::PlayerAction> pressedA(battle::BattlerSlot member, std::span<const std::uint8_t> battleCells,
                                             battle::BattlerSet monstersStanding) {
    using namespace cartridge::cells;
    // A row's first byte is its command; the start's fill and a removed row hold $FF.
    constexpr std::uint8_t kNoCommandBit = 0x80;
    constexpr std::uint32_t kRows = kCommandMenuSize / kCommandRowSize;
    const std::uint32_t menu = kCommandMenus - kWorkRam + static_cast<std::uint32_t>(member.position()) * kCommandMenuSize;
    for (std::uint32_t row = 0; row < kRows; ++row) {
        const std::uint8_t command = battleCells[menu + row * kCommandRowSize];
        if ((command & kNoCommandBit) != 0) {
            continue;
        }
        battle::BattlerSet targets;
        for (int monster = 0; monster < battle::kMonsterSlots; ++monster) {
            if (monstersStanding.has(battle::BattlerSlot::monster(monster))) {
                targets = battle::BattlerSet::of(battle::BattlerSlot::monster(monster));
                break;
            }
        }
        return battle::PlayerAction{.character = member,
                                    .command = static_cast<BattleCommandId>(command),
                                    .attack = AttackId{0},
                                    .targets = targets};
    }
    return std::nullopt;
}

}  // namespace ostinato::trace
