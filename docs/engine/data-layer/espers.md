# Espers

## Public surface

```cpp
#include "data/esper_properties.h"

const ostinato::EsperProperties& ramuh =
    ostinato::getEsperProperties(ostinato::EsperId::RAMUH);
// ramuh.spells[0].learnRate, ramuh.spells[0].spell, ..., ramuh.bonus

ostinato::kEsperProperties;   // std::array<EsperPropertiesEntry, 27>
```

## The record

```cpp
struct EsperSpell {
    std::uint8_t learnRate;   // x1..x25 learn multiplier; 0 in empty slots
    AttackId     spell;       // the taught spell; AttackId::NONE in empty slots
};
static_assert(sizeof(EsperSpell) == 2);

struct EsperProperties {
    std::array<EsperSpell, 5> spells;   // five teach slots
    EsperBonus bonus;                   // level-up bonus; EsperBonus::NONE when none
};
static_assert(sizeof(EsperProperties) == 11);
```

One 11-byte record per esper: five learn-spell pairs, then the level-up bonus byte. Within each pair the ROM byte order is **rate first, spell second** — the opposite of the natural-magic pairs ([natural-magic.md](natural-magic.md)); don't conflate the two. An empty teach slot is `{ .learnRate = 0, .spell = AttackId::NONE }`, and a record with no level-up bonus stores `EsperBonus::NONE` — the two are independent (Shiva has five spells and no bonus; Ragnarok has one spell and no bonus).

## The table and the index space

```cpp
struct EsperPropertiesEntry { EsperId id; EsperProperties record; };

const EsperProperties& getEsperProperties(EsperId id);   // debug-asserts $36..$50
```

27 records in `EsperId` order. `EsperId` is **not zero-based**: esper identity lives inside the unified attack space at `RAMUH=0x36 .. PHOENIX=0x50` (`static_cast<AttackId>(esperId)` is the esper's summon attack), so the table lookup subtracts `EsperId::RAMUH` and the entry law is `id == position + EsperId::RAMUH` — checked at compile time.

## Every esper number a battle reads

A character record's esper is an `EquippedEsper` (`include/ostinato/equipped_esper.h`): the byte the game keeps, compared whole. A byte under 128 is an esper number, the row a battle reads in the esper table; a byte of 128 or more is no esper and is kept as it is.

```cpp
#include "ostinato/equipped_esper.h"

terra.esper = ostinato::EquippedEsper::of(ostinato::EsperId::SHIVA);
terra.esper.number();      // 2: the row in the esper table
terra.esper.summonedAs();  // EsperId::SHIVA: the attack the Summon command makes
terra.esper = ostinato::EquippedEsper::none();  // the byte $FF
terra.esper.isEquipped();  // false
ostinato::EquippedEsper::fromByte(0x40).number();  // 64: past the 27 espers
```

`summonedAs()` is the number plus `EsperId::RAMUH`; for a number past 26 it is a row of the attack table past the espers', which no `EsperId` enumerator names.

A battle reads the esper properties at every number under 128 (`kEsperNumbers`), so a number past the 27 espers reads the bytes that follow the table on the cartridge. `EsperPropertiesByNumber` is those 128 records:

```cpp
std::span<const EsperProperties, kEsperNumbers> compiledEsperProperties();            // the 27, then zeros
EsperPropertiesByNumber esperPropertiesFrom(std::span<const std::uint8_t> fromTheTable);  // number n is n records on
```

A battle started from the cartridge takes `assets::IngestedContent::esperProperties`, read in place from `RomAsset::GENJU_PROP`'s region, which runs from the table's start for 128 records; with no cartridge, `compiledEsperProperties()`. `BattleStart::esperProperties` and `BattleState::esperProperties` carry the span, and a win's learning and a level up read row `esper.number()` of it ([battle/rewards.md](../battle/rewards.md), [battle/espers.md](../battle/espers.md)). `EsperSpell::spell` and `EsperProperties::bonus` hold any byte as it is.

## Backing data / where to change

Rows live in `src/data/generated/genju_prop_data.inc` — each teach slot names its rate and spell, so changing what an esper teaches is a direct edit:

```cpp
EsperPropertiesEntry{
    .id = EsperId::RAMUH,
    .record = EsperProperties{
        .spells = { EsperSpell{ .learnRate = 10, .spell = AttackId::BOLT },
                    EsperSpell{ .learnRate =  2, .spell = AttackId::BOLT_2 },
                    /* ... */ },
        .bonus = EsperBonus::STAMINA_1,
    },
},
```

A deliberate change must also update the matching row in `tests/fixtures/genju_prop_expected.h` (original ROM values).

## What's tested

`tests/test_esper_properties.cpp` — every one of the 27 records compared with `memcmp` against the fixture, every byte (identity checked against the $36-based law on both sides); semantic spot-checks of Ramuh's rate-first pairs and Starlet's bonus; the empty-slot / missing-bonus sentinels via Ragnarok and Shiva; the compiled 128 numbers (the table, then zeros) and the eleven bytes a number reads from bytes in place. `tests/test_spell_lists.cpp` pins `EquippedEsper`, and `tests/test_cartridge.cpp` the span the cartridge holds.
