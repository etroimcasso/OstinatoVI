// Where the cartridge keeps each monster script step (cartridge/lay/script_places.h), worked out of a pointer table
// written from the parser's fixture: every step of every part at the place the fixture's offsets and the steps'
// sizes give it, the lookups each way, and the tables it refuses.
#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "cartridge/lay/script_places.h"
#include "data/ai_script_bytes.h"
#include "data/ai_scripts.h"
#include "fixtures/ai_scripts_expected.h"
#include "script_places_fixture.h"

namespace ostinato {
namespace {

using cartridge::ScriptPlaces;
using test::kExpectedAiScripts;

// Calls `visit` with every step of every part of every script and the place the fixture gives it.
template <typename Visit>
void forEachStepAndPlace(Visit visit) {
    for (const test::ExpectedAiScript& expected : kExpectedAiScripts) {
        const AiScript& script = aiScript(expected.id);
        for (std::size_t i = 0; i < script.turn.size(); ++i) {
            visit(expected.id, script.turn[i], expected.turnOffset + aiStepOffset(script.turn, i));
        }
        if (expected.counterOffset) {
            for (std::size_t i = 0; i < script.counter.size(); ++i) {
                visit(expected.id, script.counter[i], *expected.counterOffset + aiStepOffset(script.counter, i));
            }
        }
    }
}

TEST(ScriptPlacesTest, EveryStepOfEveryPartIsWhereTheFixturePutsIt) {
    const ScriptPlaces& places = test::fixtureScriptPlaces();
    ASSERT_TRUE(places.known());
    int steps = 0;
    forEachStepAndPlace([&](std::uint16_t script, const AiStep& step, std::size_t place) {
        EXPECT_EQ(places.of(step), place) << "script " << script;
        ++steps;
    });
    // 5,492 steps, the fourth Mag Roader's counterattack part walked once more as Wild Cat's turn part.
    EXPECT_EQ(steps, 5492 + static_cast<int>(aiScript(MonsterId::WILD_CAT).turn.size()));
}

TEST(ScriptPlacesTest, TheMagRoadersCounterattackStepsAreAtWildCatsPlaces) {
    const ScriptPlaces& places = test::fixtureScriptPlaces();
    const AiScript& magRoader = aiScript(MonsterId::MAG_ROADER_4);
    const test::ExpectedAiScript& wildCat = kExpectedAiScripts[static_cast<std::size_t>(MonsterId::WILD_CAT)];
    EXPECT_EQ(places.of(magRoader.counter.front()), wildCat.turnOffset);
    EXPECT_EQ(places.of(magRoader.counter.front()), 3410);
    EXPECT_EQ(places.of(magRoader.counter.back()), places.of(aiScript(MonsterId::WILD_CAT).turn.back()));
}

// Place 0 is the first script's first step, which no part resumes at, since a resume is a step after a wait: a
// resume place of 0 is no resume.
TEST(ScriptPlacesTest, TheStepAtAPlaceIsTheStepThere) {
    const ScriptPlaces& places = test::fixtureScriptPlaces();
    int looked = 0;
    forEachStepAndPlace([&](std::uint16_t script, const AiStep& step, std::size_t place) {
        if (place != 0) {
            EXPECT_EQ(places.stepAt(static_cast<std::uint16_t>(place)), &step) << "script " << script;
            ++looked;
        }
    });
    EXPECT_GT(looked, 5000);
    EXPECT_EQ(places.of(aiScript(static_cast<std::uint16_t>(0)).turn.front()), 0);
    EXPECT_EQ(places.stepAt(0), nullptr);
}

TEST(ScriptPlacesTest, APlaceInsideAStepHoldsNoStep) {
    const ScriptPlaces& places = test::fixtureScriptPlaces();
    const AiScript& lobo = aiScript(MonsterId::LOBO);
    // Lobo's first step is a level condition of four bytes; the byte after its first holds no step.
    const std::uint16_t first = places.of(lobo.turn.front());
    ASSERT_GT(aiStepBytes(lobo.turn.front()).size(), 1u);
    EXPECT_THROW(static_cast<void>(places.stepAt(static_cast<std::uint16_t>(first + 1))), std::logic_error);
}

TEST(ScriptPlacesTest, EveryScriptIsFoundByWhereItsTurnPartStarts) {
    const ScriptPlaces& places = test::fixtureScriptPlaces();
    for (const test::ExpectedAiScript& expected : kExpectedAiScripts) {
        EXPECT_EQ(places.scriptWithTurnAt(expected.turnOffset), std::optional<std::uint16_t>{expected.id})
            << "script " << expected.id;
    }
    // A counterattack part's start is no turn part's, but for the one that is Wild Cat's.
    const auto magRoader = static_cast<std::uint16_t>(MonsterId::MAG_ROADER_4);
    for (const test::ExpectedAiScript& expected : kExpectedAiScripts) {
        if (expected.counterOffset && expected.id != magRoader) {
            EXPECT_EQ(places.scriptWithTurnAt(*expected.counterOffset), std::nullopt) << "script " << expected.id;
        }
    }
}

TEST(ScriptPlacesTest, AnEmptyTableKnowsNothing) {
    const ScriptPlaces places{std::span<const std::uint8_t>{}};
    EXPECT_FALSE(places.known());
    EXPECT_THROW(static_cast<void>(places.of(aiScript(MonsterId::LOBO).turn.front())), std::logic_error);
    EXPECT_THROW(static_cast<void>(places.stepAt(0)), std::logic_error);
    EXPECT_THROW(static_cast<void>(places.scriptWithTurnAt(0)), std::logic_error);
    EXPECT_FALSE(ScriptPlaces{}.known());
}

// The fixture's table with its last word cut off, and with a word more: each would place every step it names.
TEST(ScriptPlacesTest, ATableOfAnotherSizeIsRefused) {
    const std::array<std::uint8_t, kAiScriptPointerBytes> table = test::aiScriptPointersFromTheFixture();
    const std::vector<std::uint8_t> short_(table.begin(), table.end() - 2);
    EXPECT_THROW(ScriptPlaces{short_}, std::logic_error);
    std::vector<std::uint8_t> long_(table.begin(), table.end());
    long_.insert(long_.end(), {table[0], table[1]});
    EXPECT_THROW(ScriptPlaces{long_}, std::logic_error);
}

TEST(ScriptPlacesTest, ATableThatDisagreesWithTheScriptsNamesBothScripts) {
    // Wild Cat's turn part moved one byte on: the fourth Mag Roader's counterattack part puts the same steps a byte
    // before it.
    std::array<std::uint8_t, kAiScriptPointerBytes> table = test::aiScriptPointersFromTheFixture();
    const std::size_t at = 2 * static_cast<std::size_t>(MonsterId::WILD_CAT);
    const auto moved = static_cast<std::uint16_t>((table[at] | table[at + 1] << 8) + 1);
    table[at] = static_cast<std::uint8_t>(moved & 0xFF);
    table[at + 1] = static_cast<std::uint8_t>(moved >> 8);
    try {
        const ScriptPlaces places{table};
        FAIL() << "a table that moves Wild Cat's turn part was taken";
    } catch (const std::logic_error& error) {
        const std::string what = error.what();
        EXPECT_NE(what.find(std::to_string(static_cast<int>(MonsterId::WILD_CAT))), std::string::npos) << what;
        EXPECT_NE(what.find(std::to_string(static_cast<int>(MonsterId::MAG_ROADER_4))), std::string::npos) << what;
    }
}

TEST(ScriptPlacesTest, AStepOfNoScriptHasNoPlace) {
    const AiStep loose = AiStep::end();
    EXPECT_THROW(static_cast<void>(test::fixtureScriptPlaces().of(loose)), std::logic_error);
}

}  // namespace
}  // namespace ostinato
