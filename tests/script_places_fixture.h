// The monster scripts' places as the parser's fixture gives them, for tests that need the cartridge's places with
// no cartridge to read them from.
//
// Test code. The fixture (fixtures/ai_scripts_expected.h) holds where the cartridge keeps each script's turn part;
// writing those offsets out as the cartridge's pointer table gives cartridge::ScriptPlaces exactly what reading the
// table off the cartridge gives it, which tests/test_cartridge.cpp proves.
//
//     const cartridge::ScriptPlaces& places = test::fixtureScriptPlaces();
//     EXPECT_EQ(places.of(aiScript(MonsterId::WILD_CAT).turn.front()), 3410);
#pragma once

#include <array>
#include <cstdint>

#include "cartridge/lay/script_places.h"
#include "data/ai_scripts.h"
#include "fixtures/ai_scripts_expected.h"

namespace ostinato::test {

// The pointer table the fixture's turn offsets make: each script's offset, low byte first, in script order.
inline std::array<std::uint8_t, kAiScriptPointerBytes> aiScriptPointersFromTheFixture() {
    std::array<std::uint8_t, kAiScriptPointerBytes> table{};
    for (const ExpectedAiScript& row : kExpectedAiScripts) {
        table[2 * row.id] = static_cast<std::uint8_t>(row.turnOffset & 0xFF);
        table[2 * row.id + 1] = static_cast<std::uint8_t>(row.turnOffset >> 8);
    }
    return table;
}

// The places worked out of that table, made once.
inline const cartridge::ScriptPlaces& fixtureScriptPlaces() {
    static const std::array<std::uint8_t, kAiScriptPointerBytes> table = aiScriptPointersFromTheFixture();
    static const cartridge::ScriptPlaces places{table};
    return places;
}

}  // namespace ostinato::test
