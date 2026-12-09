// Character level progression: the experience needed for each level, the HP and
// MP gained on reaching it, the levels the swdtechs and blitzes are learned at,
// and the level a character joins the party at. The row data is generated
// (src/data/generated/level_up_data.inc); this header owns the entry types and
// the accessors.
//
// Every progression row is keyed by the level it applies to, so a row reads as
// "at level N, gain this much". The experience steps run from level 2 to 99:
// being at level 1 needs no experience. The HP and MP curves run from level 1
// to 99: a level-up from level 0, which only the record for no record can hold,
// reaches level 1 and gains the curves' level-1 rows, the byte the cartridge
// keeps before each curve.
//
// The level check reads the experience steps as a 64 KB run from two bytes
// before them (LevelUpExpRun): a level of 0 makes it add every word of the run,
// on past the steps into the bytes that follow them on the cartridge.
//
// The MP curve is the port's first version-forked table: the Japanese release
// levels magic users differently, so the table is selected by GameVersion.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ostinato/ability_learned_set.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/game_version.h"
#include "ostinato/level_mod.h"

namespace ostinato {

// The level a character joins at, relative to the party average.
struct CharacterLevelModifierEntry {
    LevelMod mod;
    std::int8_t levels;
};

// The abilities a character has learned once they have reached the level of
// `learnedCount` of them (LearnAbilityTbl).
struct LearnedAbilityFlagsEntry {
    std::uint8_t learnedCount;
    AbilityLearnedSet abilities;
};

// The level one swdtech or blitz is learned at.
struct AbilityLearnLevelEntry {
    AttackId ability;
    std::uint8_t level;
};

// The experience step from the previous level to this one.
struct LevelUpExpEntry {
    std::uint8_t level;
    std::uint16_t exp;
};

// The HP or MP gained on reaching a level.
struct LevelUpStatEntry {
    std::uint8_t level;
    std::uint8_t gain;
};

// The progression tables. Public constants; verified in full by the tests.
#include "data/generated/level_up_data.inc"

// The first level with an experience step, the first level on the HP and MP
// curves, and the highest character level.
inline constexpr std::uint8_t kFirstProgressionLevel = 2;
inline constexpr std::uint8_t kFirstCurveLevel = 1;
inline constexpr std::uint8_t kMaxLevel = 99;

// --- the run the level check reads -------------------------------------------

// The experience steps as the level check reads them: 65,536 bytes from two
// bytes before the first step, every byte a sixteen-bit index from there
// reaches. The first two bytes are whatever the cartridge keeps before the
// steps, the next 196 are the 98 steps as little-endian words, and the rest
// are what follows them on the cartridge.
inline constexpr std::size_t kLevelUpExpRunBytes = 65536;
using LevelUpExpRun = std::span<const std::uint8_t, kLevelUpExpRunBytes>;

// The run with no cartridge to read: two zeros, the steps, and zeros after
// them. A battle started from the cartridge reads the cartridge's own run
// (assets::IngestedContent::levelUpExpRun).
LevelUpExpRun compiledLevelUpExpRun();

// The experience a character at `level` (0-98) needs to reach the next level,
// worked out of the run as the level check does: 8 times the sum of the run's
// words at offsets 2, 4, ... up to twice the level, kept to 24 bits. For levels
// 1 to 98 those words are the steps to levels 2 to level + 1. For a level of 0
// the offset starts at 0 and steps down through 65,534, so every word of the
// run is added: over the compiled run that is the sum of all 98 steps, the same
// as level 98's need; over the FF3 1.1 (U) cartridge it is 16,373,136.
std::uint32_t experienceNeededToLevelUp(LevelUpExpRun run, std::uint8_t level);

// --- accessors ---------------------------------------------------------------

// The experience step from the previous level to `level` (2-99).
std::uint16_t levelUpExp(std::uint8_t level);

// The max HP gained on reaching `level` (1-99).
std::uint8_t levelUpHp(std::uint8_t level);

// The max MP gained on reaching `level` (1-99), on the given version's curve.
std::uint8_t levelUpMp(GameVersion version, std::uint8_t level);

// The whole MP curve for a version, in level order from level 1.
std::span<const LevelUpStatEntry> levelUpMp(GameVersion version);

// The levels a command's abilities are learned at, in teaching order. `command`
// must be BUSHIDO or BLITZ — the two commands whose abilities are level-gated.
std::span<const AbilityLearnLevelEntry> abilityLearnLevels(
    BattleCommandId command);

// The level offset a joining character gets relative to the party average. The
// character record stores the setting in a field that needs masking and
// shifting; pass the decoded LevelMod.
std::int8_t characterLevelModifier(LevelMod mod);

}  // namespace ostinato
