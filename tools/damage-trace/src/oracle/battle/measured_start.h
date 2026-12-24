// The starts of the two battles the landings past a table were measured on, played on the cartridge from
// power-on and read off the machine.
//
//     trace::runOnLoop([&] {
//         const trace::StartScenario first =
//             trace::measuredBattleStart(oracle.cartridge(), cartridge::cells::MeasuredBattle::TheFirstFight);
//         const trace::AimedBattle drawn =
//             trace::drawAimedBattleScenario(rng, text, sprites, noDanceBackground, oracle.cartridge(), aim,
//                                            trace::measuredStartFor(aim, oracle.cartridge()));
//     });
#pragma once

#include <optional>

#include "assets/rom_reader.h"
#include "cartridge/cells/cell_writers.h"

#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/start.h"

namespace ostinato::trace {

// The start of `battle` as the field leaves it the tick before the battle program is entered: the cartridge played
// from power-on with no battery save by first-fight.inputs to its battle's entry, or by first-two-battles.inputs to the
// second battle's, and the start read off the machine (DamageOracle::readStartScenario()). Each battle is played once
// per process and kept. Called from a tick, as DamageOracle is; throws std::runtime_error when the script cannot be
// read or reaches no such battle.
[[nodiscard]] StartScenario measuredBattleStart(const assets::HiRomImage& cartridge, cartridge::cells::MeasuredBattle battle);

// The measured start `aim` draws over (measuredBattleOf()), and nothing for an aim that draws its own start.
[[nodiscard]] std::optional<StartScenario> measuredStartFor(BattleAim aim, const assets::HiRomImage& cartridge);

}  // namespace ostinato::trace
