// How a battle the cartridge's battle program runs on a machine goes, as its host sees it.
#pragma once

#include <cstdint>

namespace ostinato::cartridge {

// Running until it settles. Ended at TerminateBattle's `plp` when the battle's close call was made at the loop's own
// depth, where FieldStack::graphicsCalled() arms the step's end (theBattleEndsOnTheFieldsStack()): the battle's
// result is in the cells. Stalled where it goes no further — a step the engine's guard abandoned, or a loop frame wait
// the console crashes at on its next interrupt or whose stack lies outside work RAM
// (theInterruptCrashesAtTheLoopsWait(), aWaitsStackLiesOutsideWorkRam()): no result comes, and the picture stays as it
// stands. Reset where the reset vector's code is reached (routines::kJmpReset): the console resets, and no result
// comes.
enum class HandedCourse : std::uint8_t { Running, Ended, Stalled, Reset };

}  // namespace ostinato::cartridge
