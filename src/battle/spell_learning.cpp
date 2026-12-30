#include "battle/spell_learning.h"

#include <cassert>
#include <cstddef>
#include <cstdint>

#include "data/esper_properties.h"
#include "game/spell_progress_place.h"

namespace ostinato::battle {

namespace {

// A spell at this percentage or more is learned.
constexpr int kLearnedPercent = 100;

// The learn arithmetic on one progress byte: a rate of 0 and a byte already kSpellLearned change nothing and
// return false; otherwise the byte becomes the sum, or kSpellJustLearned when the sum is 100 or more.
bool raiseLearned(std::uint8_t& learned, std::uint8_t learnRate, std::uint8_t magicPoints) {
    if (learnRate == 0 || learned == game::SpellProgress::kSpellLearned) {
        return false;
    }
    // The amount is the product's low byte: a rate of 30 with 10 magic points adds 44, not 300.
    const auto amount = static_cast<std::uint8_t>(learnRate * magicPoints);
    const int sum = learned + amount;
    learned = sum >= kLearnedPercent ? game::SpellProgress::kSpellJustLearned : static_cast<std::uint8_t>(sum);
    return true;
}

}  // namespace

bool addSpellProgress(game::SpellProgress& progress, AttackId spell, std::uint8_t learnRate,
                      std::uint8_t magicPoints) {
    const auto index = static_cast<std::size_t>(spell);
    assert(index < game::kLearnableSpells && "only the 54 learnable spells have a learned percentage");
    return raiseLearned(progress.progress[index], learnRate, magicPoints);
}

bool learnFromEsper(game::Party& party, std::size_t learner, const EsperProperties& esper, std::uint8_t magicPoints) {
    bool progressed = false;
    for (const EsperSpell& slot : esper.spells) {
        if (slot.spell == AttackId::NONE) {
            continue;
        }
        const game::SpellProgressPlace place =
            game::spellProgressPlace(learner, static_cast<std::uint8_t>(slot.spell));
        std::uint8_t learned = game::readProgressByte(party, place);
        if (raiseLearned(learned, slot.learnRate, magicPoints)) {
            game::writeProgressByte(party, place, learned);
            progressed = true;
        }
    }
    return progressed;
}

}  // namespace ostinato::battle
