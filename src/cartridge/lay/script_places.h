// Where the cartridge keeps each monster script step: its place in the cartridge's script block, the offset the
// battle program holds in a script's place cells ($3254, $3268 and their resumes).
//
//     const cartridge::ScriptPlaces places{start.aiScriptPointers};
//     const std::uint16_t turn = places.of(aiScript(MonsterId::LOBO).turn.front());   // Lobo's pointer word
//     const AiStep* step = places.stepAt(turn);                                         // Lobo's first step
//
// The places are worked out of the cartridge's pointer table (RomAsset::AI_SCRIPT_PTRS, read in place) and the
// port's own steps: a script's turn part starts at its pointer word, each step after the one before plus that
// step's bytes (aiStepBytes()), and the counterattack part starts where the turn part's bytes end, its end byte
// among them. The fourth Mag Roader's counterattack part is Wild Cat's turn part, so those steps have one place,
// the one Wild Cat's pointer word names.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>

#include "data/ai_scripts.h"

namespace ostinato::cartridge {

class ScriptPlaces {
public:
    // Places that know nothing: every question but known() throws.
    ScriptPlaces() = default;

    // The places `pointerTable` gives every step of every script. An empty table knows nothing. Throws
    // std::logic_error for a table of any size but 0 or kAiScriptPointerBytes, and for a table that puts one step
    // at two places or two steps at one place — the cartridge's table and the port's scripts disagreeing — naming
    // the two scripts.
    explicit ScriptPlaces(std::span<const std::uint8_t> pointerTable);

    // True when the places were worked out of a pointer table.
    [[nodiscard]] bool known() const noexcept { return !places_.empty(); }

    // Where `step` lies. Throws std::logic_error for a step of no script, or when nothing is known.
    [[nodiscard]] std::uint16_t of(const AiStep& step) const;

    // The step at `place`: none for 0, the place of a part that has never stopped at a wait. Throws
    // std::logic_error for a place no step holds, or when nothing is known.
    [[nodiscard]] const AiStep* stepAt(std::uint16_t place) const;

    // The script, by its number (MonsterId order), whose turn part starts at `place`, if one does. Throws
    // std::logic_error when nothing is known.
    [[nodiscard]] std::optional<std::uint16_t> scriptWithTurnAt(std::uint16_t place) const;

private:
    void requireKnown() const;

    std::map<const AiStep*, std::uint16_t> places_;
    std::map<std::uint16_t, const AiStep*> steps_;
    std::map<std::uint16_t, std::uint16_t> turnStarts_;
};

}  // namespace ostinato::cartridge
