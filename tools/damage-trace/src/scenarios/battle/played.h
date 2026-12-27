// A whole battle with a player: drawBattle()'s battle with the menus of some of its party members answered, each by a
// record the port's run draws from the battle as it stands when the answer comes.
//
//     std::mt19937 rng{seed};
//     const AimedBattle drawn = drawPlayedBattle(rng, text, sprites, noDanceBackground, cartridge);
//     const BattleCheck check = oracle.checkBattle(drawn.scenario);   // the port's records handed to both sides
#pragma once

#include <random>

#include "assets/rom_reader.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "ostinato/battle_background_id.h"

#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/whole_battle.h"

namespace ostinato::trace {

// The most frames after a menu's window has opened before its answer lands.
inline constexpr int kAnswerAfterTheOpeningAtMost = 60;
// One played member in this many trades in the Item menu before each answer.
inline constexpr unsigned kItemMenuTradeOneIn = 8;
// The most frames a command's stop stands before its record, and while the menu closes after it.
inline constexpr int kSubMenuFramesAtMost = 30;
inline constexpr int kMenuClosingFramesAtMost = 30;
// One played member in this many opens a window and leaves it with B before each answer: open at most
// kAbandonedWindowFramesAtMost frames, closed at most kAbandonedWindowGapAtMost frames before the answer's own stop.
inline constexpr unsigned kAbandonedWindowOneIn = 4;
inline constexpr int kAbandonedWindowFramesAtMost = 60;
inline constexpr int kAbandonedWindowGapAtMost = 30;

// The menus played for `scenario`'s battle, drawn from `rng`. A seated member whose menu the drawn battle would leave
// open and never answered — not Umaro, not in the colosseum, not Berserk or Muddled, seated through a record — is
// played one time in two; each played member answers kMenuOpeningFrames plus 0 to kAnswerAfterTheOpeningAtMost frames
// after its menu opens, and one in kItemMenuTradeOneIn trades in the Item menu first. One played member in two chooses
// commands that stop battle time under wait mode, 1 to kSubMenuFramesAtMost frames before each record and 1 to
// kMenuClosingFramesAtMost frames after it while the menu closes; one in kAbandonedWindowOneIn also opens a window and
// leaves it (AbandonedWindow). The run's generator is seeded from `rng`.
[[nodiscard]] PlayedMenus drawPlayedMenus(std::mt19937& rng, const BattleScenario& scenario, const TextCorpus& text,
                                          const MonsterSprites& sprites);

// drawBattle()'s battle, every draw from `rng` in order, then its played menus (drawPlayedMenus()).
[[nodiscard]] AimedBattle drawPlayedBattle(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                           BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge);

}  // namespace ostinato::trace
