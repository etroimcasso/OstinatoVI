# Level progression

Everything that happens to a character as their level changes: the experience each level costs, the HP and MP gained on reaching it, the levels Cyan's swdtechs and Sabin's blitzes are learned at, and the level a character joins the party at.

```cpp
#include "data/level_up.h"
```

Levels run from 1 to 99. Being at level 1 needs no experience, so the experience steps start at level 2 and hold 98 rows. The HP and MP curves run from level 1 and hold 99: a level up from level 0, which only the record a seat no record holds is read through can hold, reaches level 1 and gains the curves' level-1 rows, the byte the cartridge keeps before each curve.

```cpp
inline constexpr std::uint8_t kFirstProgressionLevel = 2;
inline constexpr std::uint8_t kMaxLevel = 99;
```

Every progression row is keyed by the level it applies to, so a row reads as "at level N, gain this much".

## Experience

```cpp
struct LevelUpExpEntry { std::uint8_t level; std::uint16_t exp; };

inline constexpr std::array<LevelUpExpEntry, 98> kLevelUpExp;

std::uint16_t levelUpExp(std::uint8_t level);
```

`exp` is the *step* from the previous level to this one, not a running total. The total experience a level requires is the sum of every step below it, multiplied by 8 — that is how the game seeds a joining character's experience:

```cpp
ostinato::levelUpExp(2);    // 4
ostinato::levelUpExp(98);   // 9603
ostinato::levelUpExp(99);   // 11111
```

The level-99 step is a visible outlier against the smooth ramp below it (the neighboring steps climb by roughly 200). It is the original value and is carried as-is.

### The run the level check reads

A battle's level check reads the steps as one run of 65,536 bytes from two bytes before them: the two bytes the cartridge keeps before the steps, the 98 steps as little-endian words, and what follows them on the cartridge.

```cpp
inline constexpr std::size_t kLevelUpExpRunBytes = 65536;
using LevelUpExpRun = std::span<const std::uint8_t, kLevelUpExpRunBytes>;

LevelUpExpRun compiledLevelUpExpRun();   // two zeros, the steps, zeros after them
std::uint32_t experienceNeededToLevelUp(LevelUpExpRun run, std::uint8_t level);   // level 0-98
```

`experienceNeededToLevelUp()` works the need out as the level check does: 8 times the sum of the run's words at offsets 2, 4, ... up to twice the level, kept to 24 bits. For levels 1 to 98 those words are the steps to levels 2 to level + 1. For a level of 0 the offset starts at 0 and steps down through 65,534, so every word of the run is added: over the compiled run that is the sum of all 98 steps, the same as level 98's need; over the FF3 1.1 (U) cartridge it is 16,373,136.

```cpp
const LevelUpExpRun run = ostinato::compiledLevelUpExpRun();
ostinato::experienceNeededToLevelUp(run, 1);    // 32: level 2's step, 4, times 8
ostinato::experienceNeededToLevelUp(content.levelUpExpRun, 0);   // 16,373,136 on FF3 1.1 (U)
```

A battle started from the cartridge takes `assets::IngestedContent::levelUpExpRun`, read in place from `RomAsset::LEVEL_UP_EXP_RUN`'s region; with no cartridge, `compiledLevelUpExpRun()`. `BattleStart::levelUpExpRun` and `BattleState::levelUpExpRun` carry it to the win's level check ([battle/rewards.md](../battle/rewards.md)).

## HP and MP

```cpp
struct LevelUpStatEntry { std::uint8_t level; std::uint8_t gain; };

inline constexpr std::array<LevelUpStatEntry, 99> kLevelUpHp;     // levels 1-99
inline constexpr std::array<LevelUpStatEntry, 99> kLevelUpMpEn;
inline constexpr std::array<LevelUpStatEntry, 99> kLevelUpMpJp;

std::uint8_t levelUpHp(std::uint8_t level);
std::uint8_t levelUpMp(GameVersion version, std::uint8_t level);
std::span<const LevelUpStatEntry> levelUpMp(GameVersion version);
```

A character's maximum HP is their base HP plus every `kLevelUpHp` gain from level 2 up to their level; maximum MP works the same way against the MP curve. The level-1 rows are the bytes the cartridge keeps before each curve, which the bank's order fixes: the HP curve's is the last byte of the blitz levels' table, 70, and the MP curve's the last byte of the HP curve, 88. They are gained only by a level up from 0.

The MP curve is the one table in the data layer that differs by release — the Japanese version levels magic users on a different curve — so it is selected by [`GameVersion`](foundational-enums.md) rather than being a single table:

```cpp
ostinato::levelUpMp(GameVersion::US_1_0, 2);   // 4
ostinato::levelUpMp(GameVersion::JP_1_0, 2);   // 5
```

The two curves agree at some levels and diverge at others, so test a whole curve rather than a sampled level when comparing them. The no-argument-level form returns the whole curve for a version, in level order.

## Swdtech and blitz

```cpp
struct AbilityLearnLevelEntry { AttackId ability; std::uint8_t level; };

inline constexpr std::array<AbilityLearnLevelEntry, 8> kBushidoLearnLevels;
inline constexpr std::array<AbilityLearnLevelEntry, 8> kBlitzLearnLevels;

std::span<const AbilityLearnLevelEntry> abilityLearnLevels(BattleCommandId command);
```

Each command's eight abilities are consecutive attacks counting up from that command's base attack, so every row names the ability it gates:

```cpp
ostinato::kBushidoLearnLevels.front().ability;   // AttackId::DISPATCH, at level 1
ostinato::kBlitzLearnLevels.back().ability;      // AttackId::BUM_RUSH, at level 70

ostinato::abilityLearnLevels(BattleCommandId::BUSHIDO);
```

`abilityLearnLevels` accepts only `BUSHIDO` and `BLITZ` — they are the two commands whose abilities are level-gated.

```cpp
struct LearnedAbilityFlagsEntry { std::uint8_t learnedCount; AbilityLearnedSet abilities; };

inline constexpr std::array<LearnedAbilityFlagsEntry, 9> kLearnedAbilityFlags;
```

Abilities are learned in order, so the set of abilities a character has is fully determined by *how many* they have reached the level for. This table maps that count to the [`AbilityLearnedSet`](typed-wrappers.md) it implies — row *N* has the low *N* bits set:

```cpp
ostinato::kLearnedAbilityFlags[3].abilities.has(2);    // true
ostinato::kLearnedAbilityFlags[3].abilities.count();   // 3
```

## Joining level

```cpp
struct CharacterLevelModifierEntry { LevelMod mod; std::int8_t levels; };

inline constexpr std::array<CharacterLevelModifierEntry, 4> kCharacterLevelModifiers;

std::int8_t characterLevelModifier(LevelMod mod);
```

A character who joins the party arrives at the party's average level plus their own offset, clamped to 1–99. The offset is signed, so a `LOW` character joins three levels behind:

```cpp
ostinato::characterLevelModifier(LevelMod::NORMAL);      //  0
ostinato::characterLevelModifier(LevelMod::VERY_HIGH);   //  5
ostinato::characterLevelModifier(LevelMod::LOW);         // -3
```

The setting is stored inside a character record's field alongside other bits; mask and shift it to a `LevelMod` before calling.

## Backing data / where to change

Rows live in `src/data/generated/level_up_data.inc`, `#include`d at namespace scope in `src/data/level_up.h`. To make leveling faster, edit the `exp` steps; to change a character's growth, edit the `gain` columns; to move an ability earlier, edit its `level`. A deliberate change must also update the matching entry in `tests/fixtures/level_up_expected.h`, which holds the original ROM values.

A battle started from the cartridge reads its level check's run off the cartridge (`RomAsset::LEVEL_UP_EXP_RUN`), so an edit to the `exp` steps reaches the level check only through `compiledLevelUpExpRun()`, in a battle started with no cartridge; to change the steps a cartridge's battle reads, hand it a run of your own as `BattleStart::levelUpExpRun`.

## What's tested

`tests/test_battle_formula_tables.cpp` — all 98 experience steps and all 99 rows of the HP and both MP curves compared against their fixtures (no subsets), the level-99 experience outlier pinned, the version selection checked in both directions, the ability tables verified as named and in ascending order, the learned-ability ramp checked against its bit counts, and each level modifier decoded. `tests/test_rewards.cpp` works `experienceNeededToLevelUp()` out over the compiled run at every level and at level 0, and over a run of `$FF`; `tests/test_cartridge.cpp` pins the run the cartridge holds and its level-0 need.
