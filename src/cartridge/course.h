// How a battle the cartridge's battle program runs on a machine goes, as its host sees it.
#pragma once

#include <cstdint>

namespace ostinato::cartridge {

// Running until it settles. Ended where TerminateBattle leaves the call the machine was given, its close call made at
// the loop's own depth (FieldStack::leaveTheBattle()): the battle's result is in the cells. Stalled where it goes no
// further — a step the engine's guard abandoned, or a loop frame wait the console crashes at on its next interrupt or
// whose stack lies outside work RAM (theInterruptCrashesAtTheLoopsWait(), aWaitsStackLiesOutsideWorkRam()): no result
// comes, and the picture stays as it stands. Reset where the reset vector is reached.
enum class HandedCourse : std::uint8_t { Running, Ended, Stalled, Reset };

}  // namespace ostinato::cartridge
