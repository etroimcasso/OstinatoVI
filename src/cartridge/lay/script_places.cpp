#include "cartridge/lay/script_places.h"

#include <cstddef>
#include <stdexcept>
#include <string>

#include "data/ai_script_bytes.h"

namespace ostinato::cartridge {

namespace {

// Which script first gave a step its place, for naming both scripts when two disagree.
struct Placed {
    std::uint16_t place;
    std::uint16_t script;
};

}  // namespace

ScriptPlaces::ScriptPlaces(std::span<const std::uint8_t> pointerTable) {
    if (pointerTable.empty()) {
        return;
    }
    if (pointerTable.size() != kAiScriptPointerBytes) {
        throw std::logic_error("a script pointer table of " + std::to_string(pointerTable.size()) + " bytes, not " +
                               std::to_string(kAiScriptPointerBytes));
    }
    std::map<const AiStep*, Placed> placed;
    std::map<std::uint16_t, std::uint16_t> scriptAtPlace;
    const auto place = [&](std::span<const AiStep> part, std::uint16_t start, std::uint16_t script) {
        std::uint16_t at = start;
        for (const AiStep& step : part) {
            const auto [found, added] = placed.try_emplace(&step, Placed{.place = at, .script = script});
            if (!added && found->second.place != at) {
                throw std::logic_error("scripts " + std::to_string(found->second.script) + " and " +
                                       std::to_string(script) + " put one step at " +
                                       std::to_string(found->second.place) + " and " + std::to_string(at));
            }
            const auto [holder, free] = scriptAtPlace.try_emplace(at, script);
            if (!free && steps_.at(at) != &step) {
                throw std::logic_error("scripts " + std::to_string(holder->second) + " and " +
                                       std::to_string(script) + " put two steps at " + std::to_string(at));
            }
            steps_.emplace(at, &step);
            at = static_cast<std::uint16_t>(at + aiStepBytes(step).size());
        }
    };
    const std::span<const AiScript> scripts = aiScripts();
    for (std::size_t number = 0; number < scripts.size(); ++number) {
        const AiScript& script = scripts[number];
        const auto index = static_cast<std::uint16_t>(number);
        const auto turn = static_cast<std::uint16_t>(pointerTable[2 * number] | pointerTable[2 * number + 1] << 8);
        turnStarts_.emplace(turn, index);
        place(script.turn, turn, index);
        place(script.counter, static_cast<std::uint16_t>(turn + aiPartBytes(script.turn).size()), index);
    }
    for (const auto& [step, where] : placed) {
        places_.emplace(step, where.place);
    }
}

void ScriptPlaces::requireKnown() const {
    if (!known()) {
        throw std::logic_error("the places of the cartridge's monster scripts are not known: no pointer table");
    }
}

std::uint16_t ScriptPlaces::of(const AiStep& step) const {
    requireKnown();
    const auto found = places_.find(&step);
    if (found == places_.end()) {
        throw std::logic_error("a script place asked of a step of no script");
    }
    return found->second;
}

const AiStep* ScriptPlaces::stepAt(std::uint16_t place) const {
    requireKnown();
    if (place == 0) {
        return nullptr;
    }
    const auto found = steps_.find(place);
    if (found == steps_.end()) {
        throw std::logic_error("a script place, " + std::to_string(place) + ", that is no step of the scripts");
    }
    return found->second;
}

std::optional<std::uint16_t> ScriptPlaces::scriptWithTurnAt(std::uint16_t place) const {
    requireKnown();
    const auto found = turnStarts_.find(place);
    if (found == turnStarts_.end()) {
        return std::nullopt;
    }
    return found->second;
}

}  // namespace ostinato::cartridge
