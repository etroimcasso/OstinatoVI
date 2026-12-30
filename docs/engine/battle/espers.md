# Battle espers

What an equipped esper does for a party member when a battle is won. The spells the esper teaches are learned a little further, by the battle's magic points; and each level-up the battle's experience brings adds the esper's level-up bonus — more HP or MP gained, or a stat raised by 1 or 2.

Both are free functions over the party's records, `game::CharacterRecord` and `game::SpellProgress` (`src/game/character_record.h`): they read and write a record and a spell list and nothing of a battle in progress. They hold the rules a won battle's end applies to each party member, after the battle's experience and magic points are worked out; the battle loop does not call them, so a host that wins a battle applies them itself.

Both are checked against the cartridge's own routines, run on the engine's SNES machine over the same records.

The rules, and the line of the original each is read from, are in [`docs/contracts/battle_espers.md`](../../contracts/battle_espers.md).

## Files

| File | Holds |
|---|---|
| `src/battle/spell_learning.h` | `addSpellProgress()`, `learnFromEsper()` |
| `src/battle/leveling.h` | `levelUp()`, `applyEsperBonus()`, `LevelUpGains`, `StatBonusTargets`, `ownStatBonusTargets()`, `statBonusTargetsPastTheRecords()` |
| `src/battle/leveling.cpp` | the percentages and the stat limit as named constants, one rule per bonus and the table that picks one by the bonus |
| `src/game/character_record.h` | `SpellProgress::kSpellJustLearned` and `kSpellLearned`; `kMaxHp`, `kMaxMp` |
| `src/data/esper_properties.h` | `getEsperProperties()`: each esper's five spells with their learn rates, and its bonus |
| `src/data/level_up.h` | `levelUpHp()`, `levelUpMp()`: the HP and MP gained on reaching each level; `kMaxLevel` |
| `src/data/battle_magic_points.h` | `magicPointsForBattle()`: the magic points a battle gives |
| `tools/damage-trace/src/oracle/damage_oracle.h` | `DamageOracle::learnFromEsper()` and `levelUp()`, the cartridge's routines over a `RecordScenario`; `DamageOracle::replay()` for a traced call of either routine |
| `tools/damage-trace/src/scenarios/ending/records.h` | `RecordScenario`; `portLearnFromEsper()`, `portLevelUp()`, their results and `differences()`; `drawLearningScenario()`, `drawLevelUpScenario()` |

## Learning spells

Each of the first twelve characters has a learned percentage for each of the 54 spells an esper or an item can teach, Fire to Life 3: `Party::spells[actor]`. A won battle raises each spell the character's esper teaches by its learn rate times the battle's magic points, kept to a byte:

```cpp
#include "battle/spell_learning.h"
#include "data/battle_magic_points.h"
#include "data/esper_properties.h"

const std::uint8_t magicPoints = magicPointsForBattle(battleIndex);
const game::CharacterRecord& record = party.characters[0];   // Terra's record

if (record.esper.isEquipped()) {
    battle::learnFromEsper(party, static_cast<std::size_t>(CharacterPropId::TERRA),
                           getEsperProperties(record.esper.summonedAs()), magicPoints);
}
// Ramuh with 5 magic points: Bolt +50, Bolt 2 +10, Poison +25.
```

`learnFromEsper()` takes the party, the learner (the character's index among the twelve), the esper's properties and the magic points, and raises the learner's `Party::spells` entry. A spell that reaches 100 % or more is learned, and holds `SpellProgress::kSpellJustLearned` (128) until the battle shows its "learned" message, which makes it `kSpellLearned` (255). `knows()` is true only at 255. A spell already learned is left as it is.

An item that teaches a spell raises it the same way, one spell at a time:

```cpp
game::SpellProgress& spells = party.spells[static_cast<std::size_t>(CharacterPropId::TERRA)];
battle::addSpellProgress(spells, AttackId::CURE, learnRate, magicPoints);
```

Both return whether a percentage was stored. A store counts even with 0 magic points, when the percentage stays as it was; a rate of 0 or a spell already learned stores nothing.

## Leveling up

`levelUp()` is one level more for a record, with the record's esper's bonus:

```cpp
#include "battle/leveling.h"
#include "data/level_up.h"

game::CharacterRecord& record = party.characters[0];
if (record.level < kMaxLevel) {
    battle::levelUp(record, GameVersion::US_1_1);
}
// From level 69: level 70, maxHp + 162, maxMp + 8 — and with Bahamut equipped, maxHp + 243.
```

The level goes up first, and the gains are the new level's: `levelUpHp(level)` and `levelUpMp(version, level)`. The MP curve depends on the release, so the call takes the `GameVersion`. The bonus is applied to the gains, and the new maximums stop at `game::kMaxHp` (9,999) and `game::kMaxMp` (999). Experience that reaches more than one level is one `levelUp()` per level.

`CharacterRecord::maxHp` and `maxMp` are the character's own maximums; equipment that raises them is applied when a battle starts, and the record keeps only which boost its equipment gave (`maxHpBoost`, `maxMpBoost`, a `MaxBoost`), written at every equipment refresh.

## The esper's bonus

A bonus byte names one of the seventeen bonuses; 128 or more is no bonus. A byte from 17 to 127, which nine of the esper bytes past the 27 espers read, is past the table (`jumpsPastTheBonusTable()`): the level up levels nothing, `applyEsperBonus()` throws for it, and the battle is handed to the cartridge's battle program at that jump ([handed-to-the-cartridge.md](handed-to-the-cartridge.md)).

`applyEsperBonus()` applies one bonus to a level-up's gains or to the record:

```cpp
battle::LevelUpGains gains{.hp = 162, .mp = 8};
battle::applyEsperBonus(EsperBonus::HP_30, gains, record);
// gains.hp == 211: 162 × 78 / 256 = 49 more
```

| Bonus | What it does |
|---|---|
| `HP_10`, `HP_30`, `HP_50` | the HP gained raised by 26/256, 78/256 or 128/256 of itself, at least 1 |
| `MP_10`, `MP_30`, `MP_50` | the same for the MP gained |
| `HP_100` | the HP gained doubled |
| `STRENGTH_1`, `STRENGTH_2` | vigor +1 or +2 within its byte, at most 128 |
| `SPEED_1`, `SPEED_2` | speed +1 or +2 within its byte, at most 128 |
| `STAMINA_1`, `STAMINA_2` | stamina +1 or +2 within its byte, at most 128 |
| `MAGPWR_1`, `MAGPWR_2` | magic power +1 or +2 within its byte, at most 128 |
| `LV_30`, `LV_50`, `NONE` | nothing |

A stat bonus raises the stat of the `StatBonusTargets` it is given. A record the party holds raises its own (`ownStatBonusTargets()`, what the record forms of `applyEsperBonus()` and `levelUp()` use). A seated character no record holds levels up through the record past the party's records (`battle/past_the_records.h`), whose stats past vigor lie where the party's first record's do: its vigor bonus raises its own vigor, and its speed, stamina and magic power bonuses raise the first record's vigor, speed and stamina.

```cpp
game::CharacterRecord& past = state.pastTheRecords.recordForNoRecord;
battle::levelUp(past, state.version, state.esperProperties,
                battle::statBonusTargetsPastTheRecords(past, state.party.characters[0]));
// Ramuh's STAMINA_1: state.party.characters[0].speed + 1
```

A won battle's level-ups (`reachEarnedLevels()`, `battle/battle_end.h`) choose the targets themselves.

## Checking against the cartridge

`DamageOracle::learnFromEsper()` and `DamageOracle::levelUp()` run the cartridge's own routines over a `RecordScenario`: the record is written at its place among the sixteen, the character's spells at theirs, and the battle's magic points beside them. `portLearnFromEsper()` and `portLevelUp()` run the port's, and `differences()` names each field where they part:

```cpp
#include "oracle/damage_oracle.h"

trace::runOnLoop([&] {
    trace::DamageOracle oracle{image};
    oracle.start();

    trace::RecordScenario s;
    s.recordIndex = 3;
    s.record.level = 69;
    s.record.maxHp = 1000;
    s.record.esper = EquippedEsper::of(EsperId::TERRATO);
    s.record.maxHpBoost = MaxBoost::Plus50Percent;

    const std::string apart = trace::differences(trace::portLevelUp(s), oracle.levelUp(s));   // ""
});
```

The cartridge keeps a record's HP and MP boosts from equipment in the top two bits of its maximum HP and MP. The scenario writes the record's `maxHpBoost` and `maxMpBoost` there, and `LevelUpResult::hpBoost` and `mpBoost` read them back, so a check shows the level-up leaves them as they were. `drawLevelUpScenario()` and `drawLearningScenario()` draw scenarios from a seeded generator, and `ostinato-damage-trace --check` runs them as `level-up` and `esper-learning`.

The damage trace records every call of both routines in a played battle, with the cells each one read and wrote, and `DamageOracle::replay()` works each call out again with the port. A level-up takes its record from the record cells the call touched. The spells learned take the character from the spell cells read, and the esper from which spells those are: each spell an esper teaches is read once, whatever its percentage, and no two espers teach the same spells.

## Gotchas

- **The percentages are 256ths.** "+30%" adds 78/256 of the gain: 49 on a gain of 162, where 30 % would be 48.6.
- **A percentage bonus adds at least 1**, even to a gain too small for the fraction to reach 1. "+100%" has no such floor; every HP gain is 11 or more.
- **The gains are the new level's.** A level-up from 9 gains level 10's HP.
- **A spell learned twice in one win stays just learned.** An item and the esper can both teach it; the second store leaves it at 128.
- **0 magic points still count as progress.** `learnFromEsper()` returns true for an esper with a spell still to learn even when nothing moves; the battle shows no magic-points message for a battle that gives none.
- **Only the first twelve characters learn spells.** `Party::spells` holds Terra to Gau; Gogo and Umaro have no list, and the original's battle's end passes them over.
- **A level the story gives a character is not a level-up.** It sums the curves with no esper bonus; `levelUp()` is the battle's only.
- **A stat bonus adds within the stat's byte.** A stat of 255 + 1 or 254 + 2 comes round to 0, and 255 + 2 to 1, as on the cartridge. No stat gets that high in play: the bonus stops at 128, and the only other write sets a record's stats from the character property records, none above 80.
- **The amount learned is the product's low byte.** A rate of 30 with 10 magic points adds 44, as on the cartridge. No esper rate times a battle's magic points passes 255 in play.
- **`levelUp()` at level 99 is a mistake.** The game never calls it there; check `kMaxLevel` first.
- **A level up from 0 gains the curves' level-1 rows.** Only the record a seat no record holds is read through can hold level 0; `levelUp()` takes it to 1 with 70 HP and 88 MP before the esper's bonus, the bytes the cartridge keeps before each curve.
- **LV_30, LV_50 and HP_100 belong to no esper.** They work as listed, though no esper in the game has them.

## Where to change

| To change | Edit |
|---|---|
| When a spell counts as learned | `kLearnedPercent` in `src/battle/spell_learning.cpp` |
| How a spell is learned further | `addSpellProgress()` in `src/battle/spell_learning.cpp` |
| What one bonus does | its rule in `src/battle/leveling.cpp` |
| Which rule a bonus runs | its row in `kEsperBonusRules` in `src/battle/leveling.cpp` |
| The percentages, the stat limit | `kTenPercentOf256`, `kThirtyPercentOf256`, `kFiftyPercentOf256`, `kStatBonusMax` in `src/battle/leveling.cpp` |
| The HP and MP caps | `kMaxHp`, `kMaxMp` in `src/game/character_record.h` |
| An esper's spells, rates or bonus | the esper's row in `src/data/generated/genju_prop_data.inc`, regenerated by `tools/asm_parser/parse_genju_prop.py` |
| The cells the oracle writes and reads for a record | `writeRecordScenario()`, `readLevelUpResult()` and `readSpellLearningResult()` in `tools/damage-trace/src/oracle/ending/records.cpp` |
| How a traced call is rebuilt | `replayRecordCall()` in `tools/damage-trace/src/oracle/ending/records.cpp` |
