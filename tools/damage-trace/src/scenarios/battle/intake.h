// The player's records taken in, and a command's advance wait and aim as it is chosen, each run alone on a
// loop step of a drawn battle: the cases, the port's side of each, and the rows of their sweeps' reach
// tables.
//
//     std::mt19937 rng{seed};
//     const IntakeCase intake = drawIntakeCase(rng, text, sprites, noDanceBackground, cartridge);
//     const std::string parted = oracle.checkIntake(intake);        // the cartridge's against portIntake()
//
//     const AimCase aim = drawAimCase(rng, text, sprites, noDanceBackground, cartridge);
//     const std::string aimed = oracle.checkAim(aim);               // the cartridge's against portAim()
#pragma once

#include <cstdint>
#include <random>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/rom_reader.h"
#include "battle/actions.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "ostinato/battle_background_id.h"

#include "scenarios/battle/battle_cells.h"
#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/start.h"

namespace ostinato::trace {

// A routine called on a loop step laid into the cells (DamageOracle::writeBattleState()): the cells as the
// laying left them and as the routine left them, every cell of $7E:0000-3FFF the routine wrote, and every
// cell it read that neither the laying nor the routine had written.
struct RoutineOnAStep {
    BattleCells before{};
    BattleCells after{};
    std::set<std::uint32_t> writes;
    std::vector<UnwrittenRead> reads;
    // For a routine run on the frame its callers give it (DamageOracle::runOnTheLoopsFrame()), the lowest cell of
    // the stack page the frame holds; a read below it is a byte the frame does not lay.
    std::optional<std::uint16_t> frameBottom;
};

// Records waiting to be taken in: the step's state holds one to four in BattleState::chosenActions, each
// for a different party member seated and standing, each drawn by drawPlayerRecord() with its member's menu
// open; and where in the records' ring the next is read ($3A6A, a record's place times eight).
struct IntakeCase {
    LoopStep step;
    std::uint8_t recordsNext = 0;
    // The listing's reading of the byte the intake leaves below the records, when a row states one;
    // DamageOracle::checkIntake() compares both sides with it.
    std::optional<std::uint8_t> leftBelowTheRecords;
    // The loop's X and Y as the loop calls the graphics program at its frame wait, both narrow, which ExecBtlGfx and
    // BtlGfx_01 push on the frame the intake is called on: drawn, since nothing the intake does may hang on them.
    std::uint8_t loopsX = 0;
    std::uint8_t loopsY = 0;
};

// One case drawn over drawLoopStep()'s state: one to four records; one member in four of those with a record
// Muddled or a Zombie; the ring read from each of its four places alike, so the records wrap past its end; and
// one case in eight taken in while the battle's end plays (BattleState::ending set, no battle menu to open).
[[nodiscard]] IntakeCase drawIntakeCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                        BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge);

// A case drawn for a row of the intake sweep's table, and whether it reached the row.
struct AimedIntakeCase {
    IntakeCase c;
    std::string_view row;
    bool reached = false;
};

// One case drawn as drawIntakeCase() draws one, aimed at `row` (one of intakeReachRows()): for a count of
// records, that many wanted from a step seating as many; for the ring wrapping past its end, two or more read
// from its last place; for a row a command names, that command in a row of each member's menu before its
// record is drawn (for a count past the last attack, one of the commands counted from a base); every member
// with a record Muddled or a Zombie, or the battle's end playing, for those rows. The records themselves are
// drawPlayerRecord()'s. Then drawn again whole — every draw from `rng`, in order — until intakeReached() names
// the row, at most kAimTries times; when none does, the last drawn is the case, with `reached` false.
[[nodiscard]] AimedIntakeCase drawAimedIntakeCase(std::mt19937& rng, const TextCorpus& text,
                                                  const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                                  const assets::HiRomImage& cartridge,
                                                  std::string_view row);

// The port's intake over the case (battle::takePlayerActions()): the state once every record is taken in.
[[nodiscard]] battle::BattleState portIntake(const IntakeCase& c);

[[nodiscard]] std::string describe(const IntakeCase& c);

// The rows of the intake sweep's reach table, and the rows a case reaches.
[[nodiscard]] std::span<const std::string_view> intakeReachRows();
[[nodiscard]] std::vector<std::string_view> intakeReached(const IntakeCase& c);

// A command chosen for `actor` by anything but the menu — a party member's automatic chooser, a monster's
// script — and the step it is chosen on, with the command's targets as its chooser left them (none: the
// aim picks them).
struct AimCase {
    LoopStep step;
    battle::BattlerSlot actor = battle::BattlerSlot::character(0);
    battle::CommandAction command;
};

// One case drawn over drawLoopStep()'s state: the actor a party member seated and standing or a monster
// present; the command one of the menu's thirty, or one in sixteen a command past them, which takes no wait
// and no aim; any attack byte; targets given one case in two; the actor's advance wait unset one in eight,
// near its longest one in four, anything else otherwise; and one case in two a battler present away from the
// field, or every battler present on its side, with the last command's reach flag
// (BattleState::awayFromTheFieldUnreachable) drawn either way.
[[nodiscard]] AimCase drawAimCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                  BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge);

// A case drawn for a row of the aim sweep's table, and whether it reached the row.
struct AimedAimCase {
    AimCase c;
    std::string_view row;
    bool reached = false;
};

// One case drawn as drawAimCase() draws one, aimed at `row` (one of aimReachRows()): the actor a party member
// or a monster for those rows; a command past the menu's for its row, and one of the menu's for every row that
// needs a wait or an aim; the wait unset, or near its longest; targets given, or left for the aim; a battler
// away, kept in reach or left out. Then drawn again whole — every draw from `rng`, in order — until aimReached()
// names the row, at most kAimTries times; when none does, the last drawn is the case, with `reached` false.
[[nodiscard]] AimedAimCase drawAimedAimCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                            BattleBackgroundId noDanceBackground,
                                            const assets::HiRomImage& cartridge, std::string_view row);

// The port's advance wait and aim over the case (battle::addAdvanceWait()): the state after it, and the
// command with the targets the aim gave it.
struct PortAim {
    battle::BattleState state;
    battle::CommandAction command;
};
[[nodiscard]] PortAim portAim(const AimCase& c);

[[nodiscard]] std::string describe(const AimCase& c);

// The rows of the aim sweep's reach table, and the rows a case reaches.
[[nodiscard]] std::span<const std::string_view> aimReachRows();
[[nodiscard]] std::vector<std::string_view> aimReached(const AimCase& c);

}  // namespace ostinato::trace
