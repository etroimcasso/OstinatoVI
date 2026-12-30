# Starting a battle, and what the game keeps

Before a battle's first frame it is built from a formation and the game's records: which formation is fought, who stands in each of the four party slots, each member's battle stats with their equipment, their HP, MP and statuses, their battle command menu and spell list, the battle inventory, what the party knows, every monster from its record, the battle type, where each gauge starts and the opening message. When the battle is over, `writeBack()` returns what the game keeps. Everything works on `BattleState::party`, the battle's own copy of the game's party, and `BattleState::switches`, its copy of the battle switches.

The rules, and the line of the original each is read from, are in [`docs/contracts/battle_core.md`](../../contracts/battle_core.md) § "The party at the battle's start", "A battle's start", "What the game keeps" and "The final battle's stages".

## Files

| File | Holds |
|---|---|
| `src/battle/battle_start.h` | `startBattle()`, `writeBack()`, `startNextFinalBattleStage()`, the start's steps (`chooseFormation()`, `loadMonster()` with `MonsterHp`, `loadMonsterTraits()`, `chooseBattleType()`, `applyBattleType()`, `fillStartingGauges()`), `changeFormation()`, `BattleStart`, `ColosseumMatch`, `BattleResult` |
| `src/game/battle_switches.h` | `game::BattleSwitches` and the switch numbers the battle uses |
| `src/game/character_record.h`, `src/game/configuration.h` | `game::Party`, `game::CharacterRecord`, `game::Configuration` ([game/](../game/README.md)) |
| `src/battle/record_index.h` | `RecordIndex` and the places it reaches, `removeFromTheParty()`, `joinTheParty()` |
| `src/battle/past_the_records.h` | `PastTheRecords`, `RecordBelowTheFirst`, `zeroedRecord()`, `recordBelowTheFirstAtTheStart()`, `recordBelowTheFirstAtALoopStep()`, `WrapUpCaller`, `recordBelowTheFirstAtTheWrapUp()` |
| `src/battle/field_battle_flags.h`, `src/battle/field_direct_page.h` | `FieldBattleFlags`, `kBytesAfterTheFieldFlags`; `FieldDirectPageWrites` |
| `src/battle/party_setup.h` | `placeParty()`, `setupInForce()`, `loadParty()`, `loadPartyMember()`, `buildCommandList()`, `deriveEquipment()`, `applyDerivedStats()`, `hitCheckFactor()`, `applyDeathAndPoisonImmunity()`, `refreshStatusImmunity()`, `applyEquipmentChanges()`, `DerivedStats`, `PartyLineup` |
| `src/battle/max_boost.h`, `include/ostinato/max_boost.h` | `boostedMaximum()`, a maximum raised by a boost; `MaxBoost`, the four boosts a record's maximum HP or MP carries |
| `src/battle/spell_lists.h` | `SpellList`, `SpellListEntry`, `buildSpellLists()`, `loadSpellList()`, `refreshCastableSpells()` |
| `src/battle/battle_inventory.h` | `BattleInventory`, `BattleItem`, `ToolSet`, `battleItem()`, `loadBattleInventory()`, `loadKnownSkills()` |
| `src/battle/item_menu_writes.h` | `useAnItemFromTheList()`, `theItemMenuLetsItIn()`, `tradeAHandForAListPlace()`, `swapTheHands()`, `swapTwoListPlaces()`, `ChosenFirst`, `HandSide`, `kEmptiedByTheItemMenu`, `kEquipmentChangedByTheItemMenu` |
| `src/battle/battle_state.h` | `Hand` (every battler's two hands, and `kHandItemFilled`, the item a hand nothing wrote holds), and a party member's `MenuCommand` and `BlockGraphicSet` |

## Starting a battle

```cpp
#include "battle/battle_start.h"

using namespace ostinato;
using namespace ostinato::battle;

BattleStart start;
start.formation = FormationRef::of(FormationId::LOBO);
start.background = BattleBackgroundId::FIELD_WOB;
start.fieldFlags = FieldBattleFlags::of(/*gauMayAppear=*/false, /*onTheVeldt=*/false,
                                        /*keepFieldMusic=*/false);
start.playTimeFrames = playClock.frames;   // 1-60

BattleState state = startBattle(start, party, switches, cartridge.text, cartridge.monsterSprites,
                                executor);
// ... run it (core.md) until stepBattle() returns an outcome ...
const BattleResult result = writeBack(state);
party = result.party;
switches = result.switches;
if (result.veldtFormation) { /* Gau can find this formation on the Veldt now */ }
```

`BattleStart` holds what the field sets for a battle:

| Member | Is |
|---|---|
| `formation` | the formation asked for, with its randomize flag (`FormationRef`) |
| `background` | the battle background |
| `byteAfterTheBackground` | the high byte of the field's background word, which no battle reads: 0 for a battle the field asks for, the last battle's for one an event starts as a random battle |
| `fieldFlags` | the field's battle flags (`FieldBattleFlags`): Gau may come back after this Veldt battle (`gauMayAppear()`), Leap works and no monster gives experience (`onTheVeldt()`), the field's music plays on and no fanfare plays (`keepFieldMusic()`); the other five bits are kept as they are |
| `bytesAfterTheFieldFlags` | the seven bytes after the flags, which no program reads or clears: what the last battle handed back, zeros on a console just switched on |
| `fieldEquipmentEffects` | the field's equipment effects (`FieldEffectSet`) as the field holds them when it calls the battle: its sum of the field effects of what the party wears, which the battle ORs every member's into (below); none by default |
| `gauRecruited`, `shadowAvailable` | whether Gau and Shadow are among the characters the party can field now |
| `colosseum` | a `ColosseumMatch` — wager, prize, opponent, fighter — for the colosseum's formations |
| `finalBattleOrder` | the final battle: the character records in the order the player lined them up |
| `version` | the cartridge's `GameVersion` |
| `playTimeFrames` | the play clock's frames, 1 to 60; the battle's random numbers start at four times it, and `BattleState::playClockFrames` counts on from it |
| `frameCount` | the presentation's frame count, a byte stepped every frame; `BattleState::frameCount` counts on from it plus the four steps the opening's sheet rounds make before any frame, and battle time's first update waits until it is two past 0 ([core.md](core.md)) |
| `chainSawRollEntries` | the 256 entries the Chain Saw's kill rolls from ([core.md](core.md#random-numbers)): the RNG table's own (`kRngTableEntries`) by default, as a battle the world program starts has them (a world map encounter, a battle on a vehicle or on the Magitek train ride); for a battle the field starts, the cartridge's 256 bytes at the table's place plus 256 × the dialog's last x position (`assets::HiRomImage::readWithIndexHighByte()`) |
| `itemsObtainedTail` | the last three places of the items obtained, which a battle's start does not empty: the last battle's `BattleResult::itemsObtainedTail` ([rewards.md](rewards.md#items-obtained)); empty when left as it is |
| `noDanceBackground` | the background a dance of none switches the battle to: the cartridge's byte 255 places past the dance backgrounds' table (`assets::IngestedContent::noDanceBackground`) |
| `pastTheRecords` | what lies past the party's records (below): the last battle's `BattleResult::pastTheRecords`, or zeros |
| `partyZLevel`, `actorBelowTheRecords` | the party's z-level on the field as it calls the battle, and the byte the field leaves below the first record: they decide the record below the first, which a slot with no record index is refreshed through (below) |
| `targetsMonstersByteAtEntry` | the monsters' byte of the targets being made as the field leaves it, the property byte of the upper tile under the party: the opening message stores it (below); 0 by default |
| `topSlotTargetsAtEntry` | the two targets bytes the top action slot holds as the field calls the battle, which no fill of the start touches: the slot holds them until the first action's store (`BattleState::topActionSlot`, [core.md](core.md#actions-and-the-lines)); both 0 by default |
| `monsterNamesDrawn` | the monsters' name list as the presentation last drew it, as the field calls the battle: the console's power-on zeros until a battle draws a list, then the last list drawn, since nothing clears it between battles (`BattleState::monsterNamesDrawn`, [core.md](core.md#requests)); the power-on zeros by default |
| `characterProperties`, `esperProperties`, `commandProperties`, `magicOrderRun`, `randomPickRun`, `levelUpExpRun`, `monsterItemsRun`, `danceKeptRun` | the tables a battle reads past their own rows, each over every index the battle can read it at: the compiled tables, zeros past them, by default (the item table's run `ItemId::EMPTY` past the table, the dance's run 1, which keeps the background shown); a battle started from the cartridge takes the cartridge's (`assets::IngestedContent`), so a read past a table reads the bytes the cartridge holds there |

The settings the battle runs with are the party's (`party.config`, [game/configuration.md](../game/configuration.md)): `startBattle()` and `startNextFinalBattleStage()` copy the battle mode, the battle speed, the gauge, the spell order and the wallpaper into `state.config`, and the message speed is read from `state.party.config` at every message.

The text is the game's (`TextCorpus`, from the cartridge): the monsters' names decide which share a line in the list of names. The monsters' sprites (`MonsterSprites`, from the cartridge) decide where each monster stands ([layout.md](layout.md)). The story's rules — only magic, a permanent morph, Morph available, Gau having joined before, Shadow kept — come from the battle switches.

`startBattle()` runs, in order: the formation; the party placed and loaded (below), the battle inventory and known skills; the monsters; the statuses waiting to be set (`executor.applyStatusChanges` — on `CommandExecutor`, the battle's own pass, [status.md](status.md)); the after-command checks once, near-fatal relics included; the battle type; status immunity; the starting gauges; the opening message; whether the party can run; everyone placed on the field and facing the way the battle type starts them. It leaves `OpenBattleScene` on `state.requests`, and with it what the opening lays out: every byte of `equipmentChangeFlags` is zero, `menuWindowDesign` holds the configuration's wallpaper (`BattleConfig::wallpaper`), the monsters standing (`monstersStanding`) become the formation's monsters present, and the monsters the scripted setup in force leaves out of its reach are out of the AI's reach (`aiUntargetable`).

The run check comes before the battlers are placed, so at that moment a pincer reads every monster as standing on both sides: a pincer always opens unrunnable ([`docs/Bugs.md`](../../Bugs.md)).

## The party's records

The party is `game::Party`, the sixteen character records and the rest of what the game keeps between battles: [game/party.md](../game/party.md).

## A seat no record holds

Every party slot keeps a record index (`Battler::recordIndex`, a `RecordIndex`): the index of the record that holds its character, the graphics byte a scripted setup gives a character no record holds, or `RecordIndex::none()` for the colosseum's fighter, a setup's character drawn with their own sprite and a slot nobody fills. The battle reaches a slot's record by counting records from the first, whatever the index, so what it reaches is what lies at that place in the party's memory ([game/party.md](../game/party.md#a-record-as-its-bytes)):

| For | `refreshRecordPlace()` — the equipment refresh reads the record there and writes its boosts | `membershipPlace()` — a removal clears, and Gau joining writes, the party byte there |
|---|---|---|
| a record's index | that record (`CharacterRecordAt`) | its party byte (`MembershipOfRecord`) |
| Kefka's graphics byte | the inventory's 37 item ids from slot 160 (`InventoryItemIdsFrom`) | the saved play time's seconds (`SavedPlayTimeSeconds`) |
| Gestahl's graphics byte | the inventory's 37 item ids from slot 197 | the steps' low byte (`StepCountLowByte`) |
| none | the record below the first (`TheRecordBelowTheFirst`) | the item id in inventory slot 230 (`InventoryItemIdAt`) |

A seat no record holds is shown as nothing: it has no graphics (`Battler::graphics` is none), so the HUD gives it no line and no sprite is drawn for it.

`removeFromTheParty(party, index)` and `joinTheParty(party, index, slot)` write through the membership place. The slot's other loads — its HP and MP, its commands, its hands, its rewards — go through the record past the party's records, `PastTheRecords::recordForNoRecord`, for a seat no record holds and for an empty slot alike.

`PastTheRecords` is what lies past the party's records in work RAM's second bank: that record, the weapon and the maxima's high bytes of the record below the first, and four more bytes the first party member's sprite sheet reads. A battle starts from `BattleStart::pastTheRecords`, keeps it in `state.pastTheRecords` while it runs and hands it back in `BattleResult::pastTheRecords`; a `BattleStart` written by hand keeps the zeros a console just switched on holds (`zeroedRecord()`). In a battle the bytes are the first party slot's sprite sheet's: the presentation's loads and Clear redraws of that sheet write them, and the frame's `BattleInput::pastTheRecords` hands them to the battle, which takes them in place of its own ([presentation.md](presentation.md)).

The record below the first is the battle's own stack in the shipped game, so each byte holds what the running program left there when the refresh reads it: `recordBelowTheFirstAtTheStart(actorBelowTheRecords, partyZLevel, version)` gives it as the battle's start reads it, `recordBelowTheFirstAtALoopStep(actorLeftByTheFrame, partyZLevel, version)` as a refresh at a loop step reads it, and `recordBelowTheFirstAtTheWrapUp(caller, actorLeftByTheFrame, partyZLevel, version)` as the wrap-up's refresh reads it after the win, the loss or a special ending reached the wrap-up (`WrapUpCaller::TheWin`, `TheLoss`, `ASpecialEnding`), each from the party's z-level and the cartridge's call sites (`state.partyZLevel`). All three throw `std::runtime_error` on a version whose call sites have no known place (the Japanese cartridge).

After the start, the record's actor is the byte last left in the cell below the first record. The frame interrupt writes it at the frame wait before the refresh — 0 at a loop step and after a win or a loss, 2 at a special ending, whose waits lie deeper on the stack — and a frame whose own work pushes that deep writes it again after the interrupt, the last writer standing. The battle keeps the byte for the tick in `state.actorLeftBelowTheRecords`: what the host hands it for the frame's work (`BattleInput::actorLeftBelowTheRecords`; the port's presentation hands `kActorASheetLoadLeaves`, `$7E`, when the frame's look refresh loads a sheet), then what the tick's own work writes over it — `actorTheIntakeLeaves()` as a command is taken in, the command's byte or 0 for a command with a spell cost; `actorTheRunRollLeaves()`, `$75`, for a party member's run roll; `actorADamageOverTimeActionLeaves()`, the battler's slot offset, for a damage-over-time action queued; and `actorAMenuOpeningLeaves()`, `$02`, for a gauge filling that opens a member's menu — and the interrupt's when nothing wrote it ([core.md](core.md)). At a later stage of the final battle the first step reads the interrupt's byte: the stage's clock and look refreshes all run before the loop's first frame wait. On a cartridge whose calls have no known place (the Japanese cartridge) the battle writes no byte for a menu opening or a run roll, and a refresh that would read the cell throws. The actor picks the character properties row six of the refreshed slot's values come from: battle power, defense, magic defense, evade, magic block and the run factor. The two callers' bytes differ too:

```cpp
#include "battle/past_the_records.h"

using namespace ostinato;

const battle::RecordBelowTheFirst afterAWin =
    battle::recordBelowTheFirstAtTheWrapUp(battle::WrapUpCaller::TheWin, std::nullopt, 2, GameVersion::US_1_1);
// afterAWin.status1 == 0x73, the low byte of the win's call of the wrap-up, whose Imp bit is set
// afterAWin.actor == 0, the interrupt's byte at the win's frame waits

const battle::RecordBelowTheFirst handed =
    battle::recordBelowTheFirstAtALoopStep(std::uint8_t{0x1D}, 2, GameVersion::US_1_1);
// handed.actor == 0x1D, the byte taking in Magitek ($1D) leaves
```

## The party, step by step

`startBattle()` builds the party side with these, which can also be called on their own:

```cpp
#include "battle/battle_inventory.h"
#include "battle/party_setup.h"

using namespace ostinato;
using namespace ostinato::battle;

BattleState state;
state.party = party;                  // the game's party
state.formation = formation;          // read by the Gau rule
state.gauMayAppear = veldtLetsGauAppear;
state.gauRecruited = gauHasJoined;
state.morphAvailable = terraCanMorph;
state.onTheVeldt = onTheVeldt;
state.config.magicOrder = party.config.spellOrder;

const BattlerSet fromSetup = placeParty(state, {.fighters = CurrentParty{}, .scriptedSetup = setup});
loadParty(state, fromSetup, party.playTimeAtLastSave);
loadBattleInventory(state);
loadKnownSkills(state);
```

When calling them yourself, set the story facts (`magicOnly`, `morphAvailable`, `permanentMorph`, `onTheVeldt`, `gauMayAppear`, `gauRecruited`) and the configuration before `placeParty()`: placing and loading read them. `startBattle()` sets them from the `BattleStart` and the battle switches.

## Placing the party

`placeParty(state, lineup)` fills the four party slots. `PartyLineup::fighters` is one of:

| Alternative | Who stands |
|---|---|
| `CurrentParty{}` | every record in `currentParty`, in its slot; when two claim a slot the lower record wins |
| `ColosseumFighter{.fighter = actor}` | the fighter alone in the first slot; the battle is a colosseum battle |
| `FinalBattleStage{.standing = {...}}` | the fighters still standing keep their slots; each empty slot takes the next record from `state.finalBattleReserve` |

`PartyLineup::scriptedSetup` stages a scripted battle (`CharAI`, see [character-ai.md](../data-layer/character-ai.md)): each cast member takes the slot of the party member they match, or the first empty slot, or sits out when none is empty. A cast member brings their flags, their sprite and their AI script (`Battler::aiScript`, script 256 + *n*). With `CurrentParty` and `gauMayAppear` set, the Veldt setup is staged instead when Gau can come back now; when he cannot, `gauMayAppear` is cleared. `setupInForce(state, lineup)` names the setup a placed battle runs with: the Veldt setup when the current party fights and `gauMayAppear` is still set, else the lineup's own, if any.

`placeParty()` sets the script but does not ready it. `startBattle()` calls `executor.initAi()` for each party slot with a script straight after placing the party, before any monster is loaded; when calling the steps yourself, do the same, or call `readyAi()` ([ai.md](ai.md#readying-a-script)).

For each filled slot it sets `actor`, `record`, `recordIndex`, `present`, `actsAsEnemy`, `backRow`, `graphics` and `equipsAs`; `graphics` is none for a seat no record holds, since the battle gives a member graphics only where a record holds its actor. It returns the slots a scripted setup or a colosseum match filled: pass them to `loadParty()`, which heals those characters to full.

`state.scriptedSetup` is the setup in force, `setupInForce()`'s, none when no setup is: the start writes it as the party is seated, each later stage of the final battle writes it again, and a formation change writes the new formation's (below).

### The scene

How the presentation shows the party is worked out once as the battle starts, and again as each later stage of the final battle starts, by `showTheParty(state)`; a formation change leaves it as it is. It reads the setup in force and the slots a record holds, and keeps five things in the state:

| Member | Is |
|---|---|
| `slotsShownInTheParty`, `slotShownAsAnEnemy` | the slots shown in the party and the one shown as an enemy, which the HUD's lines, the entry and victory animations, a member's facing, the targeting and the menu cursor read; they differ from `Battler::present` and `actsAsEnemy`: a seat no record holds is shown in the party and not as an enemy, and a record holding Kefka's last form is shown out of the party, setup or none |
| `castPlaces` | the place the setup's cast stands each party slot on, whatever its row, or none |
| `partyLinesHidden` | the HUD shows no line for the party: the hidden-names flag of the setup in force, or of the formation's own setup byte when none is in force |
| `backgroundShown` | the background the battle is shown on: the battle's at the opening and the stage before's stepped by one at a later stage (`startBattle()` lays it), the setup's over it when the setup names one, and moved by a dance ([commands.md](commands.md#dance)) |

The cast meets the party slots by the setup's own walk, `matchTheCast(state, setup)`: a setup that hides the party takes entry *n* to slot *n*; any other takes each entry to the first slot whose member a record holds with the entry's character, and the first unused entry ends the walk, so a seat no record holds is matched by no entry. An entry that reaches a slot shows it as an enemy or out of the party as the entry says, and stands it on the entry's place when the entry gives one.

```cpp
state.scriptedSetup = setupInForce(state, lineup);
state.backgroundShown = start.background;
showTheParty(state);
layOutParty(state);             // the cast stands on state.castPlaces (layout.md)
hudLineOrder(state);            // the slots the HUD gives a line, line 0 first (presentation.md)
```

## Equipment into battle stats

`deriveEquipment(record)` works out a character's stats with their equipment, as a `DerivedStats`: vigor, speed, stamina, magic power, evade and magic-block ratings, defense and magic defense, the two hands, elements, the statuses the equipment protects against and keeps on, the five relic-effect sets, block graphics, the run factor and the HP and MP boosts. It reads the record and the shipped character and item properties and nothing else.

```cpp
game::CharacterRecord sabin = party.characters[5];
sabin.weapon = ItemId::EMPTY;           // a bare hand: the empty item's power 10, hit rate 200
const DerivedStats stats = deriveEquipment(sabin);
stats.weaponHand.battlePower;           // Sabin's battle power + 10
stats.hpBoost;                          // MaxBoost::None unless something raises his HP
```

`applyDerivedStats(state, slot, stats)` puts them on the battler: vigor doubled (at most 255), evade and magic block as the hit check reads them (`evadeFactor`, `magicBlockFactor`), the hands (`weaponHand`, `shieldHand`), relic effects, which statuses can be put on it, and its equippable-by bits.

Which hand attacks depends on what each holds; the table is in the contract. In short: a weapon beside a shield or nothing attacks alone, a weapon in each hand attack together, and the two-handed grip survives only beside a bare hand and only with a Gauntlet.

Every piece `deriveEquipment()` sums ORs its field effects (`DerivedStats::fieldEffects`) into `state.fieldEquipmentEffects`, which starts as `BattleStart::fieldEquipmentEffects` and is never cleared: the start ORs in every seated member's, and every later refresh ORs again. A seat the field did not sum adds its own — a cast member out of the party, Gau coming back from the Veldt, the items the record place of a seat no record holds names. Nothing in the battle reads it; `writeBack()` hands it back.

## HP, MP and statuses

`loadPartyMember(state, slot, stats, joinedFromSetup)` sets HP and MP from the record, the maximums raised by `stats`' boosts (`boostedMaximum()`) and capped at 9999 and 999, the level, and `statusesToSet` — the statuses the battle starts the battler with, the record's and its equipment's, which go on when the start's statuses take effect ([status.md](status.md)). `joinedFromSetup` heals to full and leaves the record only Blind, Poison, Magitek and Imp of its first eight statuses.

## Battle commands

`buildCommandList(state, slot)` fills `Battler::commands`, four `MenuCommand`s (`command`, `usable`, `targeting`) from the record. Magitek armor and `magicOnly` rewrite the list; relics swap commands; Morph, Leap, Dance, Magic and X-Magic go when their conditions fail; a member left with no Magic, X-Magic or Lore has no MP. A removed row holds `BattleCommandId::NONE`.

## Spell lists

`Battler::spells` is a `SpellList`: `esper` and its `summon`, then `magic` (54 places) and `lores` (24 places), each an optional `SpellListEntry` (`spell`, `targeting`, `mpCost`, `castable`). Every party member's list has the same places, so a spell sits in the same place in everyone's menu; `find(spell)` looks one up.

| Function | Does |
|---|---|
| `buildSpellLists(state, savedPlayTime)` | lays out every spell the party knows by `config.magicOrder` and gives every party member the list; counts `state.loresKnown` |
| `loadSpellList(state, slot)` | keeps the member's own spells (Gogo all, the first twelve their own, anyone else none) and lores, prices them with their equipment, adds their esper; sets `spellCount` |
| `refreshCastableSpells(state, slot)` | marks what they can cast now; the battle calls it whenever an action leaves `pendingUpdates.enabledMagic` set |

A party member's MP cost for an action (`commandMpCost()`) is the entry's `mpCost`; a summon costs the list's summon, and 255 when the member has no esper.

The layout reads the spell-order run (`state.magicOrderRun`) at byte 6 × band + setting. A setting of 6 or 7, which the config menu never offers, places most spells past the list's fifty-four places: those spells are left out of the list, and each one's number is written over the field's cell its place is — the byte after the background, the field's battle flags, the seven bytes after them (`state.byteAfterTheBackground`, `fieldFlags`, `bytesAfterTheFieldFlags`) and cells of the field's saved direct page (`state.fieldDirectPage`), all handed back in the `BattleResult`. Under 6 with Cure 2 known, the number written over the flags byte sets the Veldt's bit and the field music's, so the battle is fought as on the Veldt ([`docs/Bugs.md`](../../Bugs.md)).

## Status immunity

`Battler::inflictableStatuses` is the set of statuses that can be put on the battler; it starts with all of them. `applyDerivedStats()` decides the first sixteen from the equipment's protection; `refreshStatusImmunity()` takes away Float, Morph and the statuses the equipment keeps on, and pairs Regen with Sap and Slow with Haste. Neither function ever gives a status back, so the set only shrinks during a battle.

## The battle inventory and known skills

`loadBattleInventory(state)` fills `state.inventory`: `items` (the party's 256 slots, in order), `weaponHands` and `shieldHands` (what each party slot holds, quantity 1), and `tools`. A `BattleItem` carries `item`, `usableInBattle`, `throwable`, `isTool`, `isWeapon`, `isShield`, `targeting`, `quantity`, `equippableBy` — the party slots whose member can hold it in a hand — `handCheckMade`, and `brokenFrom`, which is set only on a hand whose Ogre Nix broke ([effects.md](effects.md)). `battleItem(state, item, quantity)` builds one for the party as it stands; `handCheckMade` is false for no item and for a tool, armor, a helmet or a relic.

A `BattleItem` is also the five bytes of the item's record, which `recordOf()` writes and `battleItemFromRecord()` reads back ([rewards.md](rewards.md)): the item, its flags, its targeting, the quantity, and a fifth byte that is one bit per party slot that cannot hold it where `handCheckMade`, and `0xFF` where not. An empty hand or slot has a record too, and its bytes are values the state keeps. `loadBattleInventory()` makes every record in one order — each shield hand from the last party slot down, then each weapon hand, then the inventory from its last slot down — and gives each record for no item the targeting of the record made before it (`kTargetingFilled`, `0xFF`, before any), no hand check, and quantity 1 for a hand or the slot's own quantity. `lastRecordTargeting` is the targeting of the last item the battle made a record for — as the battle starts, the item in the first inventory slot that holds one, or with an empty inventory the hands', an empty party slot's hands counting for nothing — and none when nothing is held at all; the record for no item the battle makes later carries it ([rewards.md](rewards.md)).

```cpp
loadBattleInventory(state);
recordOf(state.inventory.items[255]);   // the last slot empty: {0xFF, 0x80, <the record before it's targeting>, 0, 0xFF}
```

`loadKnownSkills(state)` sets `swdtechsKnown`, `blitzesKnown`, `dancesKnown` (indexed by `DanceId`) and `ragesKnown` (in order).

## Changing equipment during a battle

Whatever plays the battle's Item menu writes its choices into the battle state through `battle/item_menu_writes.h`, one call per choice the player confirms, and the next `stepBattle()` reads them. Each writes the records as the menu does:

| Call | What it writes |
|---|---|
| `useAnItemFromTheList(state, item)` | an Item or Throw command's item leaves the list as its record is written: the first slot holding `item` loses one, or, holding fewer than two, becomes `kEmptiedByTheItemMenu` |
| `tradeAHandForAListPlace(state, slot, side, place, chosenFirst)` | a hand takes the slot's item with quantity 1, the slot loses one, and the old hand's record goes back on its stack (at most 99) or whole into the first empty slot; the member is flagged |
| the same, with the hand's own item | chosen hand first (`ChosenFirst::TheHand`), the hand is emptied and the slot gains one; chosen list item first, nothing is written |
| `swapTheHands(state, slot)` | the two hands swap records whole; the member is flagged |
| `swapTwoListPlaces(state, first, second)` | two slots swap records whole; no one is flagged |

`theItemMenuLetsItIn(state, slot, item, other)` is the menu's check before a trade: an empty slot always; otherwise a weapon or a shield the member can hold, and then, with the other hand empty, any; with a Genji Glove any but two shields; and without one a weapon and a shield between the two hands. A trade it refuses writes nothing. "Flagged" sets the slot's byte of `state.equipmentChangeFlags` to `kEquipmentChangedByTheItemMenu` (1); the menu also sets it with nothing changed when A is pressed on a hand. A slot the menu empties holds `kEmptiedByTheItemMenu` — targeting 0, quantity 0, a hand check that leaves no party slot out — not the record the start makes. With the list full and the old item held nowhere, a trade chosen hand first drops the old record, and one chosen list item first writes it over the first party slot's weapon hand ([`docs/Bugs.md`](../../Bugs.md)).

The next `stepBattle()` writes the hands and the member's first eight statuses into their record, works out their stats again, calls `ActionExecutor::refreshCommandList()`, and runs `refreshStatusImmunity()` (`applyEquipmentChanges()`), for every slot whose byte is not zero, zeroing it.

```cpp
if (theItemMenuLetsItIn(state, BattlerSlot::character(0), state.inventory.items[4], state.inventory.shieldHands[0])) {
    tradeAHandForAListPlace(state, BattlerSlot::character(0), HandSide::Weapon, 4, ChosenFirst::TheListItem);
}
stepBattle(state, executor);
```

The battle asks for a refresh itself in two other ways, and each adds one to the byte rather than setting it. Imp going on or coming off and Rage coming off call `statusChangeAsksForEquipmentRefresh(state, slot)`, which adds one to the slot's byte and the next slot's as one sixteen-bit number: a byte at `$FF` goes to 0 and carries one into the next slot's byte, or from the fourth slot into `state.menuWindowDesign`. An Ogre Nix breaking calls `brokenWeaponAsksForEquipmentRefresh(state, slot)`, which adds one to the slot's byte alone. In a fight no byte stands at `$FF`; at a final-battle stage after the first all four start there (below).

The members whose equipment changed are refreshed from slot 3 down, and the last one refreshed — the lowest slot — leaves three of the battle's own values behind: `state.lastAttackPhysical` is whether their stamina is odd, `state.lastAttackLevel` is the hit rate of what they hold in the shield hand (a second weapon's, the empty hand's 200, or 0 for a shield), and `state.lastAttackStat` the hit rate of what they hold in the weapon hand, the same way. A condemned count started before the next attack sets a level is worked out from the level, and a Possess made before the next attack sets a stat is made with the stat ([`docs/Bugs.md`](../../Bugs.md)). The battle's start refreshes every member the same way, then sets the level to 20 and leaves the stat, or 255 when it refreshes no one.

A slot is refreshed whoever is in it. It stores its two hands' items and its first status byte into the record it is loaded through (`state.recordOf(slot)`: the member's record, or the record past the records for a seat no record holds and for an empty slot) and is worked out through the place its record index reaches (above): for an index of none, the record below the first as a loop step leaves it, or, when `applyEquipmentChanges(state, executor, caller)` is called from the battle's wrap-up, as the call that reached the wrap-up leaves it ([rewards.md](rewards.md#the-wrap-up)). So an empty slot at a final-battle stage after the first, whose byte starts set, is refreshed from that record: its stats, rows and Genji Glove flag come from the bytes found there, it leaves `lastAttackLevel`, `lastAttackStat` and `lastAttackPhysical` behind when it is the lowest slot refreshed, and a Possess made as the stage's first action is made with them ([`docs/Bugs.md`](../../Bugs.md)). A row nothing built holds the start's fill (`MenuCommand`'s default: `NONE`, not usable, `kTargetingFilled`), and `mayHoldTwoWeapons` the fill's `kMayHoldTwoWeaponsFilled`.

## The formation

`chooseFormation(state, asked)` gives the formation fought: a conditional battle whose battle switch is on replaces the one asked for (switch 48 + *n* for row *n* of the conditional-battle table), and a randomized formation becomes itself or one of the three after it, by one draw. `state.startingFormation` keeps the formation the battle began with — in the final battle the first stage's. The formation's own setup, when it turns one on, is the setup in force unless Gau comes back from the Veldt (`state.scriptedSetup`, above).

## The monsters

Each monster slot is present or not by the formation, and every slot with a monster is loaded, the last slot first; in a colosseum match the opponent fills every slot numbered below 256. `loadMonster(state, executor, slot, id, text)` gives the battler, from the monster's record: its stats (stamina 16 plus one per 512 of maximum HP, at most 40; magic power half again; vigor 56 to 63), its steal items, its elements, which statuses can be put on it, the statuses it starts with, its traits and battle flags (`monsterFlags`), the monster it fights as (`fightsAs`, itself), its weapon hand (its attack power, hit rate and attack graphic as the hand's item, `ItemId::EMPTY` for 183 monsters; its shield hand keeps `kHandItemFilled`), its special attack and animation, its AI script (`aiScript`, then `executor.initAi`) and its name group (`nameGroup`). A present monster with first strike starts ready to act, with the battle menus shut until someone has acted. Doom Gaze, in his own formation, takes the HP kept in the battle switches.

The last parameter, `MonsterHp`, says where the HP and MP come from: `MonsterHp::FromRecord` (the default) fills them from the record; `MonsterHp::KeptFromSlot` leaves the HP, max HP, MP and max MP the slot already holds, and the stamina follows that max HP.

```cpp
loadMonster(state, executor, BattlerSlot::monster(0), MonsterId::LOBO, cartridge.text);
state.at(BattlerSlot::monster(0)).stamina;   // 16 + max HP / 512, at most 40
```

A battler no monster's record has loaded — a party member, an empty monster slot — starts with `kNoMonsterSpecialAttack` as its `specialAttack`: no damage, cannot be dodged, Reflect lifted. A Rage or a caught Sketch replaces it ([commands.md](commands.md#sketch-rage-and-control)); nothing restores it when a Rage ends. In the same way every hand's `item` starts as `kHandItemFilled`, item 0, until a monster's load (its weapon hand), a Rage (both) or a party member's equipment refresh (both) writes it: a monster's shield hand, both hands of a slot the formation leaves empty and both of a seat no one sits in hold it through the battle. A Jump reads it as no spear.

### A formation change mid-battle

`changeFormation(state, executor, formation, hp, text, sprites)` fights another formation from here on. A conditional battle the switches turn on replaces it, as at the start. Every monster slot starts over — off the field, out of every stance (its actions going back in line, the gauge emptying after an action, the back row, a damage-over-time action waiting, instant-death protection, Def, the advance-wait skip), its triggers cleared, no monster in it, the start's recalculations pending, while the monster it fights as (`fightsAs`) and its two hands' items are kept — and the new formation's monsters are loaded with `hp` (above), which stays in `state.monsterHp` until the next change. `state.monsterSlotsLoaded`, the slots a monster was loaded into (bit k for slot k), moves up six places before the new formation's slots are marked in it, so after a change its bits 6 and 7 are the old formation's first two slots; a monster script's test for its monsters being dead reads the byte whole. The statuses waiting to be set take effect, the fallen are dealt with, the battle settles, `refreshAliveSets()` counts who is fighting, status immunity is worked out, the battle type is chosen again and the monsters are placed for it; the monsters still fighting become the monsters standing. The party and its places are left as they are, no slot's statuses are cleared, and a slot whose monster had fallen stays fallen. A slot's `equipmentStatuses` are not cleared either: the new monster's innate statuses are added to the old one's, and the old one's that the immunity refresh reads (`refreshStatusImmunity()`) cannot be given to the new monster. A slot the new formation leaves empty keeps the monster that last stood there in `fightsAs`, its attack graphic in its weapon hand and the fill in its shield hand; the slot is no attacker and cannot come back, and a later load writes them again. It holds no monster, so its index word is `kNoMonsterIndex` (`monsterIndexWord()`), which the win's drop reads: a slot whose monster had fallen drops an item read past the item table ([rewards.md](rewards.md)).

```cpp
changeFormation(state, executor, FormationId::LOBO_X2_MARSHAL, MonsterHp::FromRecord,
                cartridge.text, cartridge.monsterSprites);
state.monsterSlotsLoaded;  // the new formation's slots; the old byte's slots 0 and 1 in bits 6 and 7
state.monsterHp;           // MonsterHp::FromRecord until the next change

const Battler& emptied = state.at(BattlerSlot::monster(4));  // Lobo ×2 and Marshal fill slots 0-2
emptied.monster;           // empty
emptied.fightsAs;          // the monster that stood in slot 4 before the change, if one did
emptied.weaponHand.item;   // that monster's attack graphic; kHandItemFilled if none stood there
emptied.shieldHand.item;   // kHandItemFilled
```

A state built by hand that puts monsters in their slots sets `monsterSlotsLoaded` for them too, as the start does: the monsters-dead test reads the byte, not the slots. `MonsterHp` is declared in `battle/battle_state.h`, beside the state that holds it.

The battle's own `FormationChange` action calls it and shows the change ([commands.md](commands.md)).

The part of that a party member raging as the monster takes on too — its special attack, metamorph, its nature (dying at zero MP, its name hidden, human, the Imp critical, undead), weak, absorbed and nullified elements, the statuses it cannot be given, the statuses its record keeps on it and its True Knight cover — is `loadMonsterTraits(battler, id)`. It returns the statuses the monster starts with rather than setting them: `loadMonster()` makes them the monster's `statusesToSet`, and a Rage makes them the rager's, so they go on when the statuses take effect ([commands.md](commands.md#sketch-rage-and-control)).

## The battle type

`chooseBattleType(state, possibleTypes)` picks front, back, pincer or side from the formation's possible types (`getFormationAux(id).possibleBattleTypes()`, bits `$10` front, `$20` back, `$40` pincer, `$80` side), weighted by the battle-type rates — a front attack about four times in five when all four are possible. A Back Guard rules out back and pincer attacks, and fewer than three allies a side attack, unless nothing else is possible. `applyBattleType(state, aux)` then rolls for a preemptive strike in a front or side attack (32 or 56 in 256, twice that with a Gale Hairpin; never with the menus shut or where the formation forbids it) and moves the rows for a back or pincer attack: a back attack turns every party member's row over and a pincer puts every one in the front row. It then sets each party member's row in the picture (`Battler::backRowShown`) to its row in the battle, so the party is shown, and placed, in the rows the battle type left ([layout.md](layout.md#laying-out-a-battle)).

## The starting gauges

`fillStartingGauges(state)` gives each slot a random place 0-9 and sets each unset gauge: the party's from speed plus a random amount plus its place in a front attack, from its place alone in a back or pincer attack, and not at all in a side attack or after a preemptive strike — so it fills on the first update and the party acts first. Monsters start from speed plus a random amount plus their place, or nearly empty in a side attack or after a preemptive strike. Every empty slot adds 16 to a random start. A first strike's gauge is kept, and in a final-battle stage after the first no gauge is set.

## The opening

A back attack, a pincer, a side attack or a preemptive strike opens with its battle message, a `BattleMessageAction` that interrupts the line; a formation that forbids preemptive strikes opens with none. The message stores the targets being made as the party is placed: the slots the setup seats as the party's byte, `targetsMonstersByteAtEntry` as the monsters'. It holds the top action slot until it runs, so a Jump answered in the opening faces those two bytes ([core.md](core.md#actions-and-the-lines)). A later stage of the final battle opens with no message and seats the party over the monsters' byte the stage before left (below); a pose reset its checks make — for a member who comes in dead, say — stores it. The start then clears the targets being made.

The opening asks for no party member's equipment to be worked out again: an Imp put on as the battle starts adds one to its wearer's byte of `equipmentChangeFlags`, and the opening zeroes all four, so the first loop step refreshes no one.

The opening also decides two sets, and so does each stage of the final battle after the first (below). Until it, every monster stands (the run check above reads them so); from it, `monstersStanding` holds the formation's monsters present, and a monster held back for later is not among them. A scripted setup's reach byte (`CharAiSetup::validMonsterTargets`) keeps every monster it leaves out in `aiUntargetable` from the start: with a byte of `$FE`, monster slot 0 cannot be aimed at until its AI says it can.

## The final battle's stages

The final battle is recognized when its first stage is asked for; its party is `BattleStart::finalBattleOrder`, four at a time. A won stage ends with `BattleEnded{FinalBattleNextStage, nextFormation}`; hand the battle back and start the next:

```cpp
const BattleResult handedBack = writeBack(finished);
BattleState next = startNextFinalBattleStage(finished, handedBack, start, cartridge.text,
                                             cartridge.monsterSprites, executor);
```

The fighters standing go on in their slots with their statuses, less Dance, Rage and Chant; a fallen, absent or air-anchored fighter's slot takes the next character in line. Mimic's memory and the Reflect and Freeze timers carry on, and so do who is in the air, who has summoned and who has used their desperation attack (`desperationUsed`), for the fighters who stay; the party keeps the way each fighter faces while the new monsters are placed, and a fighter still in the air comes down as the stage opens. The items obtained carry on whole, both counts with them. The play clock counts on: the stage's random numbers start from `finished.playClockFrames` — the frames the stage's end took included — and its frame count from `finished.frameCount`, whatever `start.playTimeFrames` holds. The Chain Saw rolls from `finished.chainSawRollEntries`, whatever `start.chainSawRollEntries` holds. The monsters' byte of the targets being made is the stage before's as it stood at the stage's last wait, which the stage's own pose resets store (above), and the top action slot holds the stage before's last targets until the stage's first action takes it. The battle's background is carried as the stage before left it, so a dance's battlefield outlasts the stage, and the background shown is the stage before's stepped to the next tier (`backgroundShown`); the scene is worked out again (above). The battle type is chosen and applied again, so each fighter is shown in its row in the battle once more, whatever an animation had walked it to (`backRowShown`). The stage opens with `FormationChanges` — the background scrolls on and its monsters come in — and the loop waits for that script. The stage decides the same two sets the opening does: `monstersStanding` holds the new formation's monsters present, and a scripted setup's reach byte keeps the monsters it leaves out in `aiUntargetable`. It does not zero the equipment-change flags: all four start at `kEquipmentChangeFlagFilled` (`$FF`), so the stage's first step refreshes every slot, an empty one through the record below the first (above), except that a member put back in Imp as the stage starts carries its byte to 0 and the next slot's with it, and neither of those two is refreshed ([`docs/Bugs.md`](../../Bugs.md)). `menuWindowDesign` is laid from the configuration again after the stage's statuses go on, over anything the fourth slot carried into it. `BattleSim` does all of this itself.

## What the game keeps

`writeBack(state)` returns a `BattleResult`:

| Member | Holds |
|---|---|
| `outcome` | the `BattleOutcome` |
| `party` | each party member's HP, MP (unless they have none) and lasting statuses — the first eight, Float and Interceptor; the inventory as the battle left it; a fallen ghost and anyone Possess took out of the party; Shadow out of it, without his esper, if he walked off; a colosseum wager given up unless the match ran out of time |
| `switches` | the battle switches, with how the battle ended (party defeated 64, ran out of time 68, timer expired 69, Zone Eater 71) and Doom Gaze's HP |
| `veldtFormation` | the formation the battle began with, when Gau can now find it on the Veldt |
| `shadowLeftParty` | Shadow walked off |
| `itemsObtainedTail` | the last three places of the items obtained as the battle leaves them, for the next battle's start |
| `pastTheRecords` | what lies past the party's records as the battle leaves it, for the next battle's start |
| `byteAfterTheBackground`, `fieldFlags`, `bytesAfterTheFieldFlags` | the nine field bytes as the battle leaves them: a spell order of 6 or 7 can write spell numbers over them. The field writes the first two again before every battle it asks for, but a battle an event starts as a random battle starts from all nine as handed back |
| `fieldDirectPage` | the cells of the field's direct page the battle wrote (`FieldDirectPageWrites::cells`, each an optional byte), for the field to put into its page as it returns |
| `fieldEquipmentEffects` | the field's equipment effects with every member's OR'd in; the field sums them again as it loads a map, and the world map reads their random-battle bits and never writes them, so a battle started from the world map leaves its OR in force until the next field map loads |
| `gauLeftParty` | Gau leapt: he has left the party and is no longer one of the characters it can field |

## The battle switches

`game::BattleSwitches` is the set of numbered switches and small counters event scripts, monster AI and battles share: `isSet(n)`, `set(n)`, `clear(n)`, and `doomGazeHp()` / `setDoomGazeHp()`. Switch *n* is bit *n* mod 8 of variable *n* / 8. The numbers the battle reads and writes are named in `battle_switches.h` (`kMagicOnlySwitch`, `kPartyDefeatedSwitch`, and the rest).

## Gotchas

- **Order matters.** `placeParty()` before `loadParty()`; `loadParty()` before `loadBattleInventory()`, which reads each member's equippable-by bits. `startBattle()` keeps the original's order, which also keeps its random numbers in the original's sequence, and leaves the position where its last roll left it: the opening's frames draw from there, and the loop's first advance is `enterTheLoop()`'s, as the loop is entered ([core.md](core.md#random-numbers)).
- **Empty slots draw too.** The starting gauges give every slot a place and a random start, present or not; tests that pin a draw count count all ten.
- **English monster names group by eight-byte windows.** Two monsters with the same English name usually get a line each in the list of names (`docs/Bugs.md`).
- **`startingFormation` is not `formation`** in the final battle: Doom Gaze, the colosseum and the Veldt look at the first, the stage chain at the second.
- **The battle changes its copy of the party.** Healing a setup's character, a permanent morph filling the Morph supply, and an equipment change during the battle all write `state.party`, not the caller's party.
- **`evadeFactor` is not the rating.** It is 255 for a rating of 0, 256 − 2 × the rating below 128, and 1 from 128.
- **Guests' equippable-by bits come from their name.** Anyone past Terra to Umaro gets the fifth and sixth bytes of their name in place of a bit of their own (`docs/Bugs.md`).
- **Step Mine prices from the last save.** `buildSpellLists()` takes `playTimeAtLastSave`, not the running clock.
- **`spellCount` leaves out lores.** It is what decides whether Magic stays in the menu.
- **`relicEffects4`'s Genji Glove bit** stays only while the wearer does not hold two weapons; `mayHoldTwoWeapons` is the glove itself.

## Where to change

| To change | Edit |
|---|---|
| The order of a battle's start | `assembleBattle()` in `battle_start.cpp` |
| Conditional battles and randomized formations | `chooseFormation()` in `battle_start.cpp` |
| What a monster takes from its record | `loadMonster()` and `loadMonsterTraits()` in `battle_start.cpp` |
| The battle type, preemptive strikes, rows | `chooseBattleType()` and `applyBattleType()` in `battle_start.cpp`; the weighted draw is `pickWeighted()` in `battle_rng.cpp` |
| Where gauges start | `fillStartingGauges()` in `battle_start.cpp` |
| What the game keeps | `writeBack()` in `battle_start.cpp` |
| What carries into a final-battle stage | `startNextFinalBattleStage()` in `battle_start.cpp` |
| What a mid-battle formation change redoes | `changeFormation()` in `battle_start.cpp` |
| Who stands where, scripted setups, the Gau rule | `currentParty()`, `setupInForce()`, `stageScriptedSetup()`, `seat()` in `party_setup.cpp` |
| How the presentation shows the party: the cast's walk, the places, the hidden lines, the setup's background | `matchTheCast()` and `showTheParty()` in `party_setup.cpp` |
| What the opening lays out | the end of `assembleBattle()` in `battle_start.cpp` |
| How equipment adds up | `addItem()` and `settleHands()` in `party_setup.cpp` |
| What reaches the battler | `applyDerivedStats()` in `party_setup.cpp` |
| The record below the first, at the start, a loop step and the wrap-up | `recordBelowTheFirstAtTheStart()`, `recordBelowTheFirstAtALoopStep()`, `recordBelowTheFirstAtTheWrapUp()` and the interrupt's three actor bytes in `past_the_records.cpp`; the calls whose returns they read are placed on the cartridge by `CALL_SITES` in `tools/asm_parser/parse_call_sites.py` |
| HP and MP caps, a joining character's heal | `loadPartyMember()` in `party_setup.cpp` |
| The command rewrites and conditions | `buildCommandList()` in `party_setup.cpp` |
| The spell layout, costs, castability | `spell_lists.cpp` |
| An item's battle flags, the battle inventory | `battle_inventory.cpp` |
| What the Item menu writes into the inventory's records | `item_menu_writes.cpp` |
| An item's, character's, monster's or formation's numbers | the data tables ([item-properties.md](../data-layer/item-properties.md), [characters.md](../data-layer/characters.md), [monster-properties.md](../data-layer/monster-properties.md), [formations.md](../data-layer/formations.md)) |
