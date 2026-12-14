// The battle starts the start sweep draws, the records a scripted setup's cast is given, and the
// table of what each start reached.
#pragma once

#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/rom_reader.h"
#include "battle/battle_state.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "ostinato/battle_background_id.h"

#include "scenarios/battle/start.h"

namespace ostinato::trace {

// Gives each character a scripted setup seats a record of their own, from the last records outside
// the party played, when no record holds them: the setup the formation asks for (a conditional
// battle's replacement and a randomized formation's other three included), and the Veldt's when Gau
// may appear. In play the story has created a setup's cast before its battle; a start whose seated
// character has no record loads them through the record past the party's records (battle::PastTheRecords).
void giveTheCastRecords(StartScenario& scenario);

// The final battle's line a start draws: at least four records and at most twelve.
inline constexpr std::size_t kFinalLineLeast = 4;
inline constexpr std::size_t kFinalLineMost = 12;

// The final battle's line drawn into `start`, as a start of that kind draws it: any kFinalLineLeast to kFinalLineMost of
// the sixteen records, in a drawn order, as battle::BattleStart::finalBattleOrder. The records are seated as the party
// cells hold them.
void drawTheFinalBattlesLine(std::mt19937& rng, battle::BattleStart& start);

// The final battle's line of `records` records drawn into `start`: the sixteen records in a drawn order, the first
// `records` of them kept. The order is the one the form above draws from the same generator.
void drawTheFinalBattlesLine(std::mt19937& rng, battle::BattleStart& start, std::size_t records);

// The field's formations (every one below the colosseum's) that turn a scripted setup on, by number.
[[nodiscard]] const std::vector<int>& fieldFormationsWithAScriptedSetup();

// The field's formations holding a monster whose script, on its turn or as a counterattack, has a step that
// changes the formation (ai::ChangeBattle), by number; and the field's formations holding a monster whose
// counterattack script has a step that changes the formation to one leaving that monster's own slot empty, by
// number. A counterattack runs after the blow that fells its monster, so such a change leaves the slot fallen and
// holding no monster.
[[nodiscard]] const std::vector<int>& fieldFormationsWhoseScriptsChangeTheFormation();
[[nodiscard]] const std::vector<int>& fieldFormationsWhoseCounterattackScriptsEmptyTheirSlot();

// One battle start drawn whole from `rng`: sixteen drawn records with commands the game holds, any
// items in their hands and relics, sparse statuses, any inventory, settings and battle switches, and
// one of twelve kinds of start, each set up to reach what it is named for — a colosseum match; the
// final battle's first stage; a formation with a scripted setup; one Gau may come back after, with
// room for him; a conditional battle its switch turns on; a permanent morph with a member who can
// Morph; a side attack with three or four standing; a pincer; a back attack; a Back Guard where the
// formation allows only a pincer or only a back attack; fewer than three where it allows only a side
// attack; any formation. A Back Guard and a Gale Hairpin are worn now and then. The play clock's frames
// are drawn from 1 to 60, now and then any byte; for the attacks above, and half the time otherwise,
// they are the first frames whose start the port makes that battle type (or a drawn one, or a
// preemptive strike) when the formation allows it. The cast of any setup is given records
// (giveTheCastRecords()). The byte above the random numbers' position is 0 three starts in four and 1
// to 255 otherwise, with the Chain Saw's entries it picks on `cartridge` (setByteAboveRngPosition()),
// drawn from a generator of its own so the rest of the draw is what it would be without it, as are the
// party's z-level and the byte below the first record (any byte each), the saved play time's seconds (0
// to 59), the bytes past the party's records (battle::PastTheRecords: the record past the records, the
// record below the first's weapon and maxima high bytes and the four upper-plane bytes of the equipment rows,
// any byte each), and the field's cells after the
// background (the byte after it, the five bits of the field's battle flags no program reads and the seven bytes
// after the flags, any byte each). The spell order is any of its eight values. The battle takes
// `noDanceBackground`, the cartridge's own
// (assets::IngestedContent::noDanceBackground), as the battlefield a dance of none changes to.
[[nodiscard]] StartScenario drawStartScenario(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                              BattleBackgroundId noDanceBackground,
                                              const assets::HiRomImage& cartridge);

// One line naming a start scenario's formation, the party played and its members, the play clock's
// frames and what the field allows, for a report.
[[nodiscard]] std::string describe(const StartScenario& scenario);

// The rows of the start sweep's reach table, in the order it prints them: each battle type, a
// preemptive strike, the colosseum, the final battle, a scripted setup, Gau's return, an empty party
// slot, a morphed member, a randomized formation, a conditional battle, a party of fewer than three
// losing a side attack, each branch a Back Guard and a Gale Hairpin take, the menus shut against a
// preemptive strike, a spell placed past the spell list, and one placed over the field's battle flags.
[[nodiscard]] std::span<const std::string_view> startReachRows();

// The rows `scenario`'s start reached, from the port's start and the cartridge's cells at the loop's
// first frame wait (the two the comparison found the same).
[[nodiscard]] std::vector<std::string_view> startReached(const StartScenario& scenario, const battle::BattleState& port,
                                                         const BattleCells& cartridge);

}  // namespace ostinato::trace
