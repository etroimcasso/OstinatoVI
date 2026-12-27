// A whole battle with a player: drawBattle()'s battle with the menus of some of its party members answered, each by a
// record the port's run draws from the battle as it stands when the answer comes; the reach table of how the records
// reached the battle program, and the battles aimed at its rows.
//
//     std::mt19937 rng{seed};
//     const AimedBattle drawn = drawPlayedBattle(rng, text, sprites, noDanceBackground, cartridge);
//     const BattleCheck check = oracle.checkBattle(drawn.scenario);   // the port's records handed to both sides
//     for (const std::string_view row : playedBattleReached(drawn.scenario, check)) ++counts[row];
//
//     const AimedBattle xMagic = drawAimedPlayedBattle(rng, text, sprites, noDanceBackground, cartridge,
//                                                      BattleAim::PlayedXMagic);
#pragma once

#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <vector>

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

// Whether the menu of the party member in party slot `position` of `started`, the port's start over `scenario`, is one
// a drawn battle would leave open and never answered: a seated member with a record, not Umaro, not in the colosseum,
// neither Berserk nor Muddled.
[[nodiscard]] bool answerable(const BattleScenario& scenario, const battle::BattleState& started, int position);

// The menus played for `scenario`'s battle, drawn from `rng`. A member whose menu is answerable() is played one time in
// two; each played member answers kMenuOpeningFrames plus 0 to kAnswerAfterTheOpeningAtMost frames after its menu
// opens, and one in kItemMenuTradeOneIn trades in the Item menu first. One played member in two chooses commands that
// stop battle time under wait mode, 1 to kSubMenuFramesAtMost frames before each record and 1 to
// kMenuClosingFramesAtMost frames after it while the menu closes; one in kAbandonedWindowOneIn also opens a window and
// leaves it (AbandonedWindow). The run's generator is seeded from `rng`.
[[nodiscard]] PlayedMenus drawPlayedMenus(std::mt19937& rng, const BattleScenario& scenario, const TextCorpus& text,
                                          const MonsterSprites& sprites);

// drawBattle()'s battle, every draw from `rng` in order, then its played menus (drawPlayedMenus()).
[[nodiscard]] AimedBattle drawPlayedBattle(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                           BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge);

// The rows of the played battle sweep's reach table, in the order it prints them, each read from the records the port's
// run landed (PortBattle::landings), its stops and its Item menu's writes:
//   - the frame a record lands on: the loop's frame wait, with the byte the intake leaves below the records standing at
//     the step (battle::actorTheIntakeLeaves()); one of a script's own frames; one of its tail's; one of the opening's;
//   - battle time stopped by a menu: a record landing inside a stop, inside one that outlasts it, a stop no record
//     lands in, and a stop cut by the battle's end; then a record landing while the battle's end plays;
//   - the records and the ring: a member no longer standing as it lands, the fifth record of a battle, its place
//     wrapping past the ring's fourth, and four records landing on one frame;
//   - what the battle program takes in: X-Magic's two spells, a Summon of the equipped esper, an Item and a Throw
//     record's item put in the member's hand, a Slot outcome among the Joker Dooms, a Blitz the party has not learned,
//     a Dance carrying no dance, a Mimic of that dance by a member who has never danced, a Mimic of a command, of
//     X-Magic, of a Jump and with nothing to mimic, and a Jump answered while another action holds the top action slot;
//   - the Item menu's writes: a use leaving one fewer and one emptying its place, a trade with the list item or the
//     hand chosen first, the same item put back, the two hands swapped, two places of the list swapped, and the list
//     full with the old record dropped or written over the first party member's weapon hand;
//   - a record for a member made Muddled or a Zombie after its menu opened.
[[nodiscard]] std::span<const std::string_view> playedBattleReachRows();

// The rows `check`'s played battle reached, from the port's battle (the two sides having been found the same, or the
// port's side alone). A battle handed to the cartridge's battle program counts the records that landed up to the step
// whose body jumped.
[[nodiscard]] std::vector<std::string_view> playedBattleReached(const BattleScenario& scenario, const BattleCheck& check);

// Whether `aim` is a row of the played battle sweep's table, its name (the row it is for) and the aim for `row`, or
// nothing for a row of no played aim.
[[nodiscard]] bool isPlayedAim(BattleAim aim);
[[nodiscard]] std::string_view playedAimName(BattleAim aim);
[[nodiscard]] std::optional<BattleAim> playedAimFor(std::string_view row);

// One played battle drawn as drawPlayedBattle() draws one over a battle drawn with no aim of its own, given what `aim`
// needs, then drawn again whole — every draw from `rng`, in order — until the port's own battle over it reaches the
// aim's row, at most kAimTries times; the last drawn when none does, with `reached` false. Every aim plays every member
// whose menu is answerable() unless it says otherwise; a battle with no such member is a try spent. What each aim
// gives:
//   - a record on a kind of frame (the loop's wait, a script's own frame, a script's tail, the battle's end): every
//     played member's record lands on the first frame of that kind (PlayedMember::landsOn), the end's on a wrap-up wait;
//   - a record on an opening frame: the same, answered kMenuOpeningFrames after its menu opens with a rage at random
//     (Rage, AttackId::NONE), the record given Rage and the party a rage known;
//   - a record inside a stop, or inside one that outlasts it: every played member's commands stop time; a stop with no
//     record: every played member leaves a window; a stop cut by the end: every played member chooses its command as
//     its window opens and answers on a wrap-up wait (PlayedMember::stopsTimeUntilTheAnswer);
//   - a member no longer standing: every played member at 1 HP and answering kAnswerAfterTheOpeningAtMost frames after
//     the opening;
//   - the fifth record: every played member answering as its window opens;
//   - four records on one frame: every seated member with a record but Umaro, outside the colosseum, played and
//     Berserk and Muddled laid on none, answered together (PlayedMenus::answeredTogether); a party of fewer is a try spent;
//   - a command taken in: the first played member's record given the command's row, out of Magitek armor, answering
//     with it — X-Magic with a spell learned and the MP for it (a record whose character learns no spells is a try
//     spent), Summon of the esper equipped (one given where none is), Item and Throw an item the list holds, Slot a
//     Joker Doom, Blitz a ninth, never learned, Dance none, Jump on the first frame another action holds the top slot;
//   - a Mimic: the first played member's record given Mimic, answering on the first frame Mimic remembers what the row
//     names — a command, X-Magic, a Jump — from the second played member's record given that command (a Dance of none
//     for the dance a member who has never danced mimics; a battle with one played member is a try spent); with nothing
//     to mimic, answering as its window opens with no member Berserk or Muddled laid, the only member played;
//   - a use: the first played member's record an Item of a place holding two or more of it, or of one holding one
//     (the first place of the party's inventory given a quantity of 1 where none holds 1);
//   - an Item menu write: every played member trading before each answer;
//   - Muddled or a Zombie after the menu opened: the first played member answering kAnswerAfterTheOpeningAtMost frames
//     after the opening, the status laid on it at the first step its menu stands open, on both sides
//     (StepStatusWrite, StepCellWrite); a menu not open at a step before the answer is a try spent.
// Throws std::invalid_argument for an aim of no played row.
[[nodiscard]] AimedBattle drawAimedPlayedBattle(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                                BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge,
                                                BattleAim aim);

}  // namespace ostinato::trace
