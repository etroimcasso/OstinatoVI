# The party

`game::Party` is the party as the game keeps it between battles: the sixteen character records, who is in which party and where they stand, the spells each character has learned, the party's other learned abilities, its gil, steps and Morph supply, the play time at the last save, the inventory and the player's configuration. It is plain data with no behavior beyond a few lookups. A battle takes a copy (`BattleState::party`) and hands back what the game keeps ([battle/start.md](../battle/start.md#what-the-game-keeps)); the field and the menus read and write it between battles.

## Files

| File | Holds |
|---|---|
| `src/game/character_record.h` | `Party`, `CharacterRecord`, `PartyMembership`, `SpellProgress`, `InventorySlot`, `PlayTime`, `startingRecord()`, a record's bytes (`RecordByte`, `recordBytes()`, `recordFromBytes()`), the boost bits (`boostInARecordsMaximum()`, `topBitsOfARecordsMaximum()`), the runs past the records (`kMembershipPastTheRecords` to `kInventoryItemIdsPastTheRecords`) |
| `src/game/configuration.h` | `Configuration`, `Party::config` ([configuration.md](configuration.md)) |
| `src/game/spell_progress_place.h` | `SpellProgressPlace` and its places, `spellProgressPlace()`, `progressPlaceAt()`, `readProgressByte()`, `writeProgressByte()` |

## What the party holds

| Member | Holds |
|---|---|
| `characters` | the sixteen `CharacterRecord`s |
| `membership` | per record: its party (0 for none, 1-3), its slot in that party's line-up, its row, and whether the character is enabled and visible (`PartyMembership`) |
| `currentParty` | the party the player controls |
| `spells` | per character of the first twelve (indexed by actor): `SpellProgress`, a percentage per spell, `kSpellJustLearned` or `kSpellLearned` |
| `loresKnown`, `dancesKnown`, `ragesKnown` | `std::bitset`s, bit *n* for lore *n*, `DanceId` *n*, the rage of `MonsterId` *n* |
| `swdtechsKnown`, `blitzesKnown` | `AbilityLearnedSet`s |
| `swdTechNames` | the eight SwdTechs' names, six bytes each in the game's text encoding, as a new game copies them from the cartridge's text; the battle's SwdTech menu reads them on the Japanese cartridge, and the English one reads its own names from the cartridge |
| `gil`, `steps` | at most `kMaxGil` and `kMaxSteps` (`ostinato/game_limits.h`) |
| `morphSupply` | the Morph meter |
| `playTimeAtLastSave` | the play time the game was last saved at: hours, minutes and seconds (`PlayTime`); the game shows the hours and minutes |
| `inventory` | 256 `InventorySlot`s, `ItemId::EMPTY` in an empty one |
| `config` | the player's settings, button mapping, font color and window palettes ([configuration.md](configuration.md)) |

```cpp
#include "game/character_record.h"

using namespace ostinato;

game::Party party;
party.characters[0] = game::startingRecord(CharacterPropId::TERRA);
party.membership[0] = {.party = 1, .slot = 0, .backRow = false, .enabled = true, .visible = true};
party.currentParty = 1;
party.inventory[0] = {.item = ItemId::POTION, .quantity = 4};
```

## A character's record

A `CharacterRecord` holds the character's actor (whose battle properties they use), sprite (`graphics`), name, level, HP, MP, experience, lasting statuses, four commands, vigor, speed, stamina, magic power, esper (`EquippedEsper`, none by default) and six equipment slots. `maxHp` and `maxMp` are the character's own. Beside them the record keeps `maxHpBoost` and `maxMpBoost`, the boost the character's equipment gave at the last equipment refresh made through the record (a Muscle Belt, a Crystal Orb): a battle's start, its refreshes during the battle and the field's each write the two, and a battle raises the maxima by them as it loads the character. `equipment()` gives the six slots in order.

`game::startingRecord(actor)` is the record a new game creates: level 1 with the character's starting HP, MP, commands, stats and equipment from the character table, and the character's own sprite. The characters past Leo are given their sprites by the events that bring them in, so their records keep the default.

### A record as its bytes

The game keeps a record in 37 bytes (`kRecordBytes`); `RecordByte` names where each field lies. The maxima keep their boost in the top two bits of their high byte — 0 none, 1 25%, 2 50%, 3 12.5% (`boostInARecordsMaximum()`, `topBitsOfARecordsMaximum()`) — and of the record's statuses the bytes hold the first and the fourth, the ones that last between battles.

```cpp
const std::array<std::uint8_t, game::kRecordBytes> bytes = game::recordBytes(party.characters[0]);
party.characters[0] = game::recordFromBytes(bytes);  // the same record
```

Every byte has a field, so bytes read into a record and written back are the same bytes. A record's second and third status bytes, and any bit of a maximum above its fourteenth, have no place in the bytes.

After the sixteen records the game keeps each record's membership byte (`PartyMembership::byte()`, `fromByte()`), the gil in three bytes, the play time at the last save, the steps walked in three bytes and the inventory's 256 item ids; `kMembershipPastTheRecords`, `kGilPastTheRecords`, `kPlayTimePastTheRecords`, `kStepsPastTheRecords` and `kInventoryItemIdsPastTheRecords` say how far past the first record's first byte each run begins. A battle reaches some of these by place rather than by field: a party slot whose record index names a place past the sixteen records reads and writes the bytes found there ([battle/start.md](../battle/start.md#a-seat-no-record-holds)).

## Where a win's spell learning lands

The game keeps the twelve learners' spell progress as one run of bytes, fifty-four per learner, and goes on with the party's other saved bytes after them: the Morph supply, the SwdTechs known and their names, the Blitzes, lores, rages and dances known, then the configuration's ten bytes and the window palettes. A win raises a spell's progress at byte 54 × learner + spell of that run, whatever the spell byte is ([battle/rewards.md](../battle/rewards.md)), so an esper whose spell byte is 54 or more raises a byte of another learner's progress or of what follows the twelve tables.

A `SpellProgressPlace` names such a byte as a place in the party — `LearnerProgress`, `MorphSupply`, `SwdtechsKnown`, `SwdTechNameByte`, `BlitzesKnown`, `LoresKnownByte`, `RagesKnownByte`, `DancesKnown`, `ConfigurationByteAt` or `WindowPaletteByte` — and `readProgressByte()` and `writeProgressByte()` read and write it through the field that holds it, any byte reading back unchanged.

```cpp
#include "game/spell_progress_place.h"

const game::SpellProgressPlace place = game::spellProgressPlace(2, 37);  // Cyan's progress, spell 37
std::uint8_t progress = game::readProgressByte(party, place);
game::writeProgressByte(party, game::spellProgressPlace(11, 254), 0x80);  // a byte of the window palettes
game::progressPlaceAt(game::kConfigurationProgressBytes);                 // ConfigurationByteAt{BattleAndMessage}
```

The spell byte 255 is no spell, so the last byte a learning reaches is 54 × 11 + 254 (`kProgressBytesALearningReaches` bytes in all), inside the eighth window palette.

## Gotchas

- **A battle changes its own copy.** Everything a battle does to the party lands in `BattleState::party`; take `BattleResult::party` to keep it.
- **`spells` is indexed by actor**, not by record: the first twelve characters, Terra to Gau.
- **The window palettes are not a new game's by default** ([configuration.md](configuration.md#a-new-games-settings)).
- **A boost written by a refresh stays in the record** until the next refresh through it, so a record taken out of the party keeps the boost its last equipment gave.

## Where to change

| To change | Edit |
|---|---|
| What a new game's record holds | `startingRecord()` in `src/game/character_record.cpp` and the character table ([data-layer/characters.md](../data-layer/characters.md)) |
| Where a field lies in a record's bytes | `RecordByte`, `recordBytes()` and `recordFromBytes()` |
| Where a learning's byte lands | `progressPlaceAt()` in `src/game/spell_progress_place.cpp` |
