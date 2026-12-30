# Bugs in the original game

Defects that exist in the original Final Fantasy VI and are reproduced here on purpose. The port matches the shipped game's behavior, including where that behavior is wrong, so anything listed on this page is deliberate and must not be "fixed" without a decision to diverge.

Each entry names what goes wrong, where the original does it, and where the port keeps it. If you are changing code near one of these, read its entry first — the surrounding code often looks like it has a mistake in it, because it does, and that mistake is the point.

---

## World-map movement reads terrain from the wrong world

**What happens.** While the party walks the overworld, one of the two terrain lookups per step always reads the World of Balance's terrain table, whatever world the party is actually on. In the World of Ruin that lookup returns the properties of the *same tile index in a different world* — a tile that may have entirely different passability, encounter and background bits.

**Where the original does it.** The world map keeps two 256-entry terrain tables, one per world, and reaches them two ways:

- `GetWorldTileProp` (`world/move.asm:1366-1393`) offsets the lookup by the map index before indexing, so it reads the table belonging to the current world. This is the routine most callers use, and it is correct.
- `MovePlayer` (`world/move.asm:823-828`) indexes the table directly — `asl; tax; lda f:WorldTileProp,x` — with no map offset. The index it computes is the tile byte alone, so the read always lands in the first table.

`MovePlayer` stores that result and calls `GetWorldTileProp` separately for the checks that need the right world's answer, which is why the game is playable despite this.

**Where the port keeps it.** `src/data/world_tiles.h` exposes both reads as separate functions:

| Function | Behavior |
|---|---|
| `worldTileProperties(world, tile)` | The correct lookup — the world's own table. |
| `worldOfBalanceTileProperties(tile)` | The direct read, always the World of Balance table. |

Movement code ported from `MovePlayer` calls the second. Everything else calls the first. `tests/test_world_tiles.cpp` pins both, and asserts that the two tables really do differ, so the distinction cannot quietly collapse.

**If you want to change it.** Making movement use `worldTileProperties()` would alter World of Ruin walking behavior, so it is a gameplay change rather than a repair. Anything that depends on it — routing, encounter rates, where the party can and cannot step in the second half of the game — shifts with it.

---

## World animation frames store sprite rows the game never draws

**What happens.** Eight of the overworld's 108 animation frames hold more sprite rows than they say they do. The surplus rows are complete, plausible sprites — more trench arrows, more rocks — and nothing ever puts them on screen.

**Where the original does it.** Each frame is a count byte followed by four bytes per sprite. Eight frames disagree with their own count:

| Frames | Count byte says | Rows actually stored |
|---|---|---|
| The six serpent-trench arrow frames | 2 | 4 |
| Two of the trailing frames | 4 | 6 |

Both world draw routines — `DrawVehicleSprites` (`world/sprite.asm:423-489`) and `DrawWorldSprites` (`world/sprite.asm:495-554`) — loop exactly `count` times, so the extra rows are never read. They are real cartridge bytes all the same: they sit inside the block the game copies whole, between one frame's rows and the next frame's count byte.

**Where the port keeps it.** `WorldAnimFrame` reports the two numbers separately:

| Accessor | Meaning |
|---|---|
| `spriteCount()` | What the game draws — the record's own count byte. |
| `storedRows()` | What the record holds, surplus rows included. |

Drawing code uses `spriteCount()`. `storedRows()` exists so the extra rows are visible rather than silently dropped, and so a record's real extent is known — which matters, because a frame's length cannot be derived from the pointer table alone. `tests/test_world_anim.cpp` pins all eight frames by name and asserts no ninth appears.

**If you want to change it.** Drawing `storedRows()` sprites would put arrows and rocks on screen that the original never shows, at positions nobody chose for that purpose. Removing the rows instead would change the cartridge's own bytes, which this port does not carry and does not rewrite.

---

## World-map strafing reads past the end of its bearing table

**What happens.** Holding Y on the overworld strafes the vehicle along a bearing picked from the direction being held. The code masks all four direction bits and looks the result up in a table that only covers eleven of the sixteen combinations, so five of them read whatever bytes follow the table.

**Where the original does it.** `StrafeAngleTbl` (`world/ctrl.asm:194`) holds eleven bearings. The strafe routine (`world/ctrl.asm:201-206`) masks the direction bits with `and #$000f`, discards the empty mask, and indexes with everything else:

```
lda     $05
and     #$000f
jeq     @6e38       ; nothing held — no strafe
asl
tax
lda     f:StrafeAngleTbl,x
```

That leaves masks 11 through 15 — up with both left and right, and any mask holding both up and down — landing past the last entry, on the routine's own instructions read as a bearing.

The gap looks like an oversight rather than a judgment about what a control pad can do: masks 3 and 7 both hold left *and* right together, and both are present in the table, carrying a bearing of zero. Masks 11 and 15 hold the same opposed pair and are simply absent.

Whether it can be reached depends on the controller. A stock pad pivots, so up with down and left with right cannot be held at once; a pad without that pivot, or an input device that reports directions independently, can produce all sixteen.

**Where the port keeps it.** `src/data/world_cutscenes.h` exposes the table as it stands and reports the shortfall rather than papering over it:

| Function | Behavior |
|---|---|
| `strafeAngle(mask)` | The bearing, or nothing when the mask falls past the table. |
| `strafeMaskReadsPastTheTable(mask)` | Whether a mask is one of the five with no entry. |

No bearing is invented for the uncovered masks — the original does not produce one either, it produces whatever those bytes happen to be. Callers decide. `tests/test_world_cutscenes.cpp` walks all sixteen masks and pins which eleven are covered.

**If you want to change it.** Extending the table to sixteen entries means choosing bearings for direction combinations the game never assigned any, which is new behavior rather than a repair. Refusing to strafe on an uncovered mask is the smaller change and is what falling through `strafeAngle()` already gives you.

---

## Dialog drops a glyph that would cross the right margin

**What happens.** When the next glyph of a dialog message would reach the text area's right edge, the line breaks — and the glyph is skipped. It is not carried to the new line; the message continues with the glyph after it.

**Where the original does it.** `DrawDlgText` (`field/text.asm:926-934`) checks the glyph's width against the margin and, when it does not fit, calls `NewLine` and returns without drawing. Both of its callers then step past the glyph regardless (`:459-460`, `:827-828`), so nothing ever draws it.

In English the word wrap (`CalcTextWidth`, `:189-318`) measures each word before it starts and breaks the line early, so whole words never reach the margin. What does reach it is the space after a word that ends near the edge: with everyone's default name, the shipped English script drops **305** spaces this way and **no other glyph** — every one of those drops is invisible. The only text the word wrap does not measure is a tab's fill, a choice marker's space, a gold amount and a spell name; none of those sits near a margin in the shipped script. Japanese text has no word wrap at all, so there the check is the only thing keeping a line inside the window, and a glyph lost at the margin is a real character missing from the message.

**Where the port keeps it.** `tickDialog()` (`src/text/dialog.cpp`) breaks the line and drops the glyph exactly as the original does, and records each one in `DialogState::droppedAtMargin` with where it would have gone. `tests/test_dialog.cpp` pins the behavior on a hand-built message and the 305 / 0 count over the whole English script.

**If you want to change it.** Carrying the glyph to the start of the new line is the obvious repair. On the English script it changes nothing visible, since only spaces are affected; on Japanese text, or on English text with a renamed character long enough to reach the margin, it changes where words break.

---

## A guest's battle equipment permissions come from their name

**What happens.** During a battle, the Item menu lets a party member take a weapon or shield into a hand only if the item's equippable-by mask shares a bit with that character's own bits. Terra through Umaro each have a bit of their own. For anyone else in the party — Banon, Leo, the ghosts and the other guests — the battle uses the fifth and sixth bytes of the character's name in that place, so which items a guest can hold in battle depends on how their name is spelled.

**Where the original does it.** `InitParty` (`battle/battle_main.asm:7891-7908`) compares the actor with `$0E` and builds the mask `1 << actor` only below it. At or above it the shift loop is skipped, and the value stored as the mask is the word the routine last loaded: the name's fifth and sixth bytes, copied for the battle menu a few lines earlier (`:7898`). `LoadItemProp` (`:14022-14033`) tests items against that mask, and the battle menu reads the result when a hand is swapped (`btlgfx/btlgfx_main.asm:20982-20987`).

**Where the port keeps it.** `equipBitsFor()` in `src/battle/party_setup.cpp` gives a character past the fourteen the name's fifth and sixth bytes as `Battler::equipsAs`. `tests/test_party_setup.cpp` (`PlaceParty.AGuestsEquippableBitsAreTheLastTwoLettersOfTheirName`) pins it.

**If you want to change it.** Giving guests an empty mask would stop them taking anything into a hand in battle; giving them the bit `EquipPermissions::canEquip()` uses for their actor would match the field menus. Either changes which items a guest can hold.

---

## A seated character with no record is loaded from memory past the battle's own

**What happens.** A scripted battle can seat a character the party has no record for: Kefka at the Imperial camp, Locke in Kefka's graphics beside Gestahl, the cast of the Blitz lesson. The battle counts them as present, but it finds no record holding them, and everything it would have loaded from the record — HP, MP, statuses, level, stats, equipment, hands, commands and esper, and at a win the experience, the level and the spells learned — it reads from and writes to the 37 bytes one byte before the first record, carried into work RAM's second bank. Until the battle opens those bytes are tiles of the field's first map layer. Once it has opened they are the first party member's sprite sheet: zeros, and the actor byte of the sheet's tile 67, so the record holds level 0 and esper 0, and a win's learning reads esper 0's spells there. A win checks the level through that record, and a level of 0 needs 16,373,136 experience on FF3 1.1 (U): the level check sums the 32,768 words from two bytes before the experience steps on into the next bank. A level up from 0 reads the byte before each growth curve, 70 HP and 88 MP. The seat is shown as nothing: its graphics index stays the start's fill, so it has no name line in the HUD and no sprite, and no cast entry of the setup is matched to it, so it stands on its slot's own line.

The equipment refresh and the party byte go a different way, through the index the battle keeps for the slot: the graphics byte the setup gives the character, counted in records from the first. For Kefka's graphics the refresh reads the record it finds in the inventory's 37 item ids from slot 160 and writes the two boosts into slots 172 and 176, turning two empty slots into Magical Brushes; for Gestahl's it reads from slot 197 and writes slots 209 and 213. A removal from the party, or Gau joining it, writes the party byte at the saved play time's seconds for Kefka's graphics and the steps' low byte for Gestahl's.

**Where the original does it.** `InitParty` (`battle/battle_main.asm:7848-7917`) marks each seated slot present (`:7853`), then walks the sixteen records for the slot's character (`GetCharID`, `:7868-7870`) and stores the record offset only on a match (`:7910`). With no match the offset keeps the `$FFFF` the start filled in (`:6063-6067`). `LoadCharProp` (`:6602-6661`), `UpdateEquipBattle` (`:6745-6828`), `InitInventory` (`:13919-13929`), `InitCmdList` (`:13701-13708`), `ValidateSpellList` (`:14217-14218`) and the win's rewards then read through it: `$7E:1600` plus `$FFFF` and up is `$7F:15FF` and up. `UpdateEquip` multiplies the slot's index by a record's 37 bytes (`:2295-2310`) and writes the boosts there (`:2349-2362`); `RemoveChar` (`:11879-11885`) and Gau's join (`MiscAIEffect_03` `:5213-5226`) write the party byte the index names. The first member's sheet is loaded over `$7F:15FF` as the battle opens (`InitCharGfxMain` `btlgfx/btlgfx_main.asm:8418-8426`). The graphics index (`$2EAE`), the name and the actor of the slot's block are written only on a record match (`:7893-7903`); the HUD's line order skips a slot whose graphics index is `$FF` (`InitCharMenuOrder` `btlgfx/btlgfx_main.asm:2087-2093`), no sprite is drawn for it (`UpdateCharSprites` `btlgfx/btlgfx_main.asm:5915-5917`), and the scene's cast walk matches an entry only to a slot whose block holds its actor (`btlgfx/btlgfx_main.asm:41375-41411`). `CheckLevelUp` (`:15711-15755`) sums the words for a level of 0 (`:15718-15727`), counts the carries in a byte and shifts the sum into twenty-four bits (`:15729-15735`), and a level up reads each curve's byte before level 1 (`:15768-15773`).

**Where the port keeps it.** It does the same. `seat()` in `src/battle/party_setup.cpp` gives the slot the setup's graphics byte as its record index (`Battler::recordIndex`, `RecordIndex::ofSetupGraphics()`, `src/battle/record_index.h`) and no record, and no graphics (`Battler::graphics`). Its loads, its write-back and its rewards go through `BattleState::recordOf()`, which for such a slot is `PastTheRecords::recordForNoRecord` (`src/battle/past_the_records.h`), the bytes a battle starts from `BattleStart::pastTheRecords` and hands back in `BattleResult::pastTheRecords`. Its refresh goes through `RecordIndex::refreshRecordPlace()` and a removal or a join through `membershipPlace()`. In a battle the presentation lays the first member's sheet over those bytes and hands them to the battle (`PartyLooks`, `BattleInput::pastTheRecords`); `hudLineOrder()` (`src/battle/presentation.h`) gives the seat no line, `PartyLooks` loads it no sheet, and `matchTheCast()` (`src/battle/party_setup.h`) matches it to no entry. The level check reads `experienceNeededToLevelUp()` over `BattleState::levelUpExpRun`, the cartridge's 64 KB from two bytes before the steps, and `levelUp()` reads the curves' level-1 rows. `tests/test_record_index.cpp`, `tests/test_refresh_places.cpp` (`InventoryItemIdsFrom.KefkasRefreshTurnsTwoEmptySlotsIntoMagicalBrushes`, `InventoryItemIdsFrom.GestahlsGraphicsReachSlots197OnAndRewrite209And213`, `RecordForNoRecord.ASeatNoRecordHoldsLoadsItsHpMpLevelCommandsAndEsperFromIt`, `LoopStep.ASeatNoRecordHoldsIsRefreshedThroughItsPlace`), `tests/test_rewards.cpp` (`Rewards.ALevelOfZeroNeedsEightTimesEveryWordOfTheRun`), `tests/test_battle_end.cpp` (`Win.AMemberNoRecordHoldsGainsExperienceAndLevelsInTheRecordPastTheRecords`, `Win.TheRecordPastTheRecordsAtLevelZeroNeedsEveryWordOfTheRun`, `WriteBack.AMemberNoRecordHoldsIsRemovedThroughTheirRecordIndex`) pin it, and `tests/oracle/test_battle_whole_oracle.cpp` (`BattleWholeOracleTest.ASeatNoRecordHoldsIsWrittenBackIntoTheFirstMembersSheetAtAWin`, `BattleWholeOracleTest.AFirstSeatNoRecordHoldsHasEsperTerrasSheetLaidOverTheFieldsBytesUnderMorph`) runs such seats against the cartridge.

**If you want to change it.** Giving such a character a record's worth of values means choosing them, since the original has none to give; refusing to seat a character with no record changes who stands in the battle. Either is a change in `seat()` and `BattleState::recordOf()`.

---

## Monsters with the same English name are listed on separate lines

**What happens.** The battle's list of monsters' names counts monsters that share a name on one line. In the English versions, two different monsters with the same name usually get a line each, because the comparison does not read their names.

**Where the original does it.** `LoadMonsterProp` (`battle/battle_main.asm:7319-7359`) indexes the monster name table at the monster number times eight and compares eight bytes. The Japanese table's records are eight bytes long, so it compares names. The English table's records are ten bytes long (`text/text_main.asm:180-187`), so for monster *n* it compares the eight bytes at offset 8*n* — part of one name and part of the next — and two monsters are grouped only when those windows match. `UpdateMonsterGfxBuf` (`:15218-15234`) builds the list from the result.

**Where the port keeps it.** `loadMonster()` in `src/battle/battle_start.cpp` compares the same eight-byte windows of the cartridge's name table to set `Battler::nameGroup`. `tests/test_battle_start.cpp` (`StartMonstersOnTheCartridge.EnglishNamesAreComparedEightBytesApartInTenByteRecords`) pins it against the cartridge's names.

**If you want to change it.** Comparing `TextCorpus::monsterName()` records would group the English names the way the Japanese ones are grouped; the list of names would then show fewer lines in some battles.

## Blows are evaded by Magic Block, and Blind changes nothing

**What happens.** A physical attack is evaded with the target's Magic Block, not its Evade, so Evade does nothing in battle. The adjustments meant for a blow's chance to hit never apply either: an attacker's Blind, the target's Beads, and the target's statuses that should raise or lower the chance (Blind, Zombie, Confuse, Slow and Reraise; Poison, Sap, Near Fatal and Haste).

**Where the original does it.** `CheckHit` (`battle/battle_main.asm:5914-5985`) picks the rating with `lda $3b54,y; bcs @2347; lda $3b55,y` — Evade if the carry is set, Magic Block otherwise — and then skips the adjustments with `bcc @2388`. Both read a carry the code means to hold "this is a blow". On every path that reaches them it is clear: a spell arrives from `lsr` of a clear physical bit, a blow from `lsr` of the Retort bit, which the branch before has just found clear. So every attack uses Magic Block and none is adjusted.

**Where the port keeps it.** `checkHit()` in `src/battle/attack.cpp` works the chance out from `Battler::magicBlockFactor` alone. `tests/test_hit_check.cpp` pins both halves: `CheckHit.BlowsAreEvadedByMagicBlockNotEvade` and `CheckHit.TheAttackersBlindnessAndTheTargetsStatusesDoNotChangeTheChance`.

**If you want to change it.** Reading `evadeFactor` for blows and applying the adjustments would make Evade, Blind, Beads and those statuses matter, and would change how often every physical attack in the game lands.

## A vanished target is hit by any spell, whatever protects it

**What happens.** A spell aimed at a vanished target hits it before anything else is checked — before Reflect, before protection from instant death, before evasion. An instant-death spell therefore kills a vanished target that is otherwise immune to it.

**Where the original does it.** `CheckHit` (`battle/battle_main.asm:5803-5816`) tests Vanish first; for an attack that is not physical and not level-divisible it returns a hit at once, skipping every check after it. Vanish itself is not taken off there.

**Where the port keeps it.** `checkHit()` in `src/battle/attack.cpp` returns a hit at the same point. `tests/test_hit_check.cpp` (`CheckHit.AVanishedTargetIsHitBySpellsAtOnce`) pins it with a Reflect-protected target.

**If you want to change it.** Moving the Vanish test after the protection checks would make Vanish a defense against instant death rather than a way past it.

## A back-hit step carries to the next target when its own target's damage leaves it

**What happens.** A blow adds one damage step for each target it hits in the back, just before that target's damage is worked out, and working the damage out uses the step up. So each target hit in the back normally gets one step. But when a target's damage does not use the multiplier — the attack has no power, its special effect missed that target, Zinger is holding that target, the damage is a fraction of the target's HP, the damage does not vary (as for GP Rain), or the attack ignores defense and is not multiplied — the step is left over, and the next target hit gets it too: two steps if it was hit in the back as well, one if it was not.

**Where the original does it.** `CalcAttackEffect` (`battle/battle_main.asm:8349-8351`) adds to the damage multiplier `$bc` inside the loop over the targets hit, before it skips the target Zinger holds (`:8353-8354`) or one the effect missed (`:8358-8359`). `CalcDmgMod` (`:2034-2036`) runs the multiplier on the target's damage, and `ApplyDmgMult` (`:8847`) sets `$bc` to 0 only when it applies it. `CalcTargetDmg` returns before it for an attack of power 0 (`:1812-1813`), and does not call `CalcDmgMod` at all for fractional damage (`:1814-1818`); `CalcDmgMod` returns before it when damage modification is off (`:1967-1968`).

**Where the port keeps it.** `resolveAttack()` in `src/battle/attack.cpp` adds to `AttackInFlight::multiplier` in the same loop, and `targetDamage()` in `src/battle/damage.cpp` uses the steps up only where the original does. `tests/test_attack_frame.cpp` (`AttackFrame.EachTargetHitInTheBackAddsAStepForTheRest`) pins the frame's additions; `tests/test_target_damage.cpp` (`TargetDamageTest.BackHits_EachTargetUsesUpTheStepAddedForIt`, `TargetDamageTest.BackHits_TheStepCarriesWhenTheDamageIsNotModified`) pins one step for each of two back hits, and one then two when the damage does not vary, against the cartridge's routine as well.

**If you want to change it.** Taking the step off after each target, whether or not its damage used it, keeps every step with its own target.

## A pincer cannot be run from at its start, even with every monster on one side

**What happens.** When a pincer attack opens, the party cannot run, even when every monster stands on the same side of the field. In 33 formations that can be fought as a pincer, a lone dragon among them, nothing stands on one of the two sides, yet running stays blocked until something else refreshes the check, such as a monster being defeated.

**Where the original does it.** `InitBattle` fills `$2000-$341F` with `$FF` (`battle/battle_main.asm:6062-6066`) and checks running at `@24f2` (`:6162`, the pincer test at `:15184-15193`) before it starts the battle graphics (`@253f`), whose setup writes the two pincer sides `$2EAC`/`$2EAD` (`btlgfx/btlgfx_main.asm:2854-2857`). The check reads both sides as `$FF`: every monster on each side.

**Where the port keeps it.** `assembleBattle()` in `src/battle/battle_start.cpp` sets both of `BattleState::pincerSides` to every monster before `refreshRunDifficulty()` and lays the monsters out after it. `tests/test_battle_layout.cpp` (`BattleLayoutCartridgeTest.APincerWithEveryMonsterOnOneSideStillCannotBeRunFromAtFirst`) pins it with the Latimeria.

**If you want to change it.** Laying the battle out before the check lets the party run at once from a one-sided pincer; a pincer with monsters on both sides is unchanged.

## Umaro's throw adds one to the power of Mog and every ally after him

**What happens.** When Umaro throws an ally, the ally's battle power joins his. For Mog, Gau, Gogo and the guests the throw is one power stronger than their two hands' battle power: a thrown Mog with 40 and 20 adds 61, a thrown Locke with the same hands adds 60.

**Where the original does it.** `UmaroAttack_00` (`battle/battle_main.asm:3550-3562`) compares the thrown ally's actor with Mog (`cmp #$0a`) to make Mog's throw a critical hit, and then adds the ally's two hands' battle power with `adc` without clearing the carry, so the compare's carry — set for Mog and every actor after him — is added in.

**Where the port keeps it.** The throw in `src/battle/commands.cpp` adds one for any ally whose actor is Mog or later. `tests/test_commands.cpp` (`Commands.ThrowingMogIsACriticalHitAndAddsOne`, `Commands.AnAllyAfterMogAlsoAddsOne`) pins it.

**If you want to change it.** Dropping the extra one makes every thrown ally add exactly its hands' battle power.

---

## A condemned count starts one higher than its formula

**What happens.** A condemned count starts at 20 plus 60 less a roll of the level plus a random part below it, or at 20 when the roll passes 60. Whenever the roll is 60 or less the count is one higher: a level 1 roll of 1 starts at 80, not 79, and every count a battle's start gives (at level 20) is one higher too.

**Where the original does it.** `StartCondemn` (`battle/battle_main.asm:1512-1525`) subtracts the roll from 60 with `sbc` after `sec`, branches past the clear to 0 on the carry the subtraction left, and then adds 20 with `adc`, so that carry — set whenever nothing was borrowed — is added in.

**Where the port keeps it.** `startCondemnedCount()` in `src/battle/battle_loop.cpp` gives 81 less the roll while the roll is 60 or less. `tests/test_battle_loop.cpp` (`AfterAction.TheCondemnedCountStartsFromTheAttackersLevel`) and `tests/test_system_commands.cpp` (`LastAttackLevel.ACountStartedAfterAnActionIsWorkedOutFromItsAttacksLevel`) pin it.

**If you want to change it.** Dropping the one makes every count that starts at 20 or more start at 20 plus 60 less the roll.

---

## An equipment change sets the level the next condemned count starts from

**What happens.** A condemned count is worked out from the level of the last attack made, and an action that sets no level of its own keeps that one. Changing a party member's equipment during a battle rewrites it: until the next attack sets a level, it is the hit rate of what the member holds in the shield hand — a second weapon's, 200 for an empty hand, 0 for a shield or anything else. A count started then is worked out from that number and not from anyone's level, so 0 starts it at 81 and anything over 60 at 20. When two members change equipment at once, the one in the lower slot decides it. The battle's start refreshes every member the same way and then sets the level to 20, before anything reads it.

**Where the original does it.** `UpdateEquip` clears `$11a0-$11de` (`battle/battle_main.asm:2301-2304`), and `CalcEquipEffect` stores the hit rate of an item of the weapon type at `$11ae,y`, Y being 1 for the shield hand (`:2611-2641`); a shield's branch writes no hit rate (`:2546-2573`). `$11af` is the byte an attack's setup leaves the attacker's level in, and `StartCondemn` reads it (`:1512-1525`). `UpdateCharProp` runs the refresh for each member whose equipment changed, slot 3 first (`:5595-5631`); `InitChars` refreshes each member at the start (`:6204-6221`) before the 20 is written (`:6130-6131`).

**Where the port keeps it.** `refreshTheLastAttackLevel()` in `src/battle/party_setup.cpp` sets `BattleState::lastAttackLevel` to the shield hand's `Hand::hitRate`, from `loadParty()` and `applyEquipmentChanges()`. `tests/test_party_setup.cpp` (`EquipmentChanges.TheRefreshLeavesASecondWeaponsHitRateAsTheLastAttacksLevel`, `EquipmentChanges.TheRefreshLeavesNoLevelWithAShieldInTheShieldHand`, `EquipmentChanges.TheRefreshLeavesTheBareHandsHitRateWithNothingInTheShieldHand`, `EquipmentChanges.OfTwoMembersRefreshedTheLowerSlotLeavesTheLevel`), `tests/test_system_commands.cpp` (`LastAttackLevel.ACountStartedAfterAnEquipmentRefreshIsWorkedOutFromTheRefreshsLevel`) and `tests/test_battle_start.cpp` (`StartBattle.APartyHoldingASecondWeaponStillStartsItsCountsFromTwenty`) pin it; the cartridge checks compare the level with `$11af` at every loop step of a whole battle.

**If you want to change it.** Leaving `lastAttackLevel` alone in the equipment refresh keeps the last attack's level through an equipment change.

---

## An equipment change sets the attacker stat Possess is made with

**What happens.** Beside the level, the battle keeps the attacker's stat the last attack was made with, and an attack whose setup chooses none is made with that one. Possess is such an attack. Changing a party member's equipment during a battle rewrites the stat: until the next attack sets one, it is the hit rate of what the member holds in the weapon hand — a weapon's, 200 for an empty hand, 0 for a shield there. A Possess made then is made with that number. As with the level, the member in the lowest slot refreshed decides it, and the battle's start leaves the first slot's, or 255 when it refreshes no one. At a later stage of the final battle, a refresh that ends on an empty party slot leaves that slot's sums instead (the entry below), and a Possess made as the stage's first action is made with them.

**Where the original does it.** `UpdateEquip` clears `$11a0-$11de` (`battle/battle_main.asm:2301-2304`), and `CalcEquipEffect` stores the hit rate of an item of the weapon type at `$11ae,y`, Y being 0 for the weapon hand (`:2611-2641`); a shield's branch writes no hit rate (`:2546-2573`). `$11ae` is the byte every attack setup that writes the level writes the stat into (`_c2298d :6907-6908`, `_c2299f :6919-6920` and the others), and the two damage formulas read it (`:7198`, `:7248`). Possess loads no attack of its own (`Cmd_1c :3847-3854`). At the start `InitSpellList` lays `$FF` over `$11a0-$11d5` (`:14055-14059`) before any member is refreshed, and the start's 20 goes to `$11af` alone (`:6130-6131`).

**Where the port keeps it.** `refreshTheLastAttackStat()` in `src/battle/party_setup.cpp` sets `BattleState::lastAttackStat` to the weapon hand's `Hand::hitRate`, from `loadParty()` and `applyEquipmentChanges()`; `loadParty()` sets it to 255 before it refreshes anyone; and `CommandExecutor::execute()` starts every action's attack from it and keeps the attack's stat after it, as it does the level. `tests/test_party_setup.cpp` (`EquipmentChanges.TheRefreshLeavesTheWeaponHandsHitRateAsTheLastAttacksStat`, `EquipmentChanges.TheRefreshLeavesNoStatWithAShieldInTheWeaponHand`, `EquipmentChanges.TheStartLeavesTheFirstSlotsWeaponHandsHitRateAsTheLastAttacksStat`, `EquipmentChanges.AStartThatRefreshesNoMemberLeavesTheLastAttacksStatAtTheFill`) and `tests/test_system_commands.cpp` (`LastAttackStat.EachAttackLeavesItsStatAndPossessIsMadeWithTheLastOne`, `LastAttackStat.AnActionWithoutAnAttackLeavesTheLastOne`) pin it; the cartridge checks compare the stat with `$11ae` at every loop step of a whole battle and after every refresh, except while an empty slot's refresh has left it (the entry below).

**If you want to change it.** Leaving `lastAttackStat` alone in the equipment refresh keeps the last attack's stat through an equipment change.

---

## A strong enough spell does almost nothing at level 99

**What happens.** A spell's base damage is four times its power plus the power times the caster's magic stat times the level, divided by 32 — and that sum is kept as a 16-bit number. At level 99 it passes 65,535 for every spell of power 84 or more once the magic stat is high enough, and starts over from zero. Ultima (power 150) cast by a party member with a magic stat of 140 — a magic power of 94 and up, the stat being one and a half times it — comes to 65,568 and does 32 before the target's defense; at a stat of 139 it does 65,104. Goner (power 220), a monster's spell, wraps from a magic stat of 95 and does 3. Atomic Ray (80) and everything weaker never reach it.

**Where the original does it.** `CalcMagicDmg` (`battle/battle_main.asm:7188-7210`) shifts the 24-bit product right five times keeping 16 bits (`LsrA`, `:2150-2158`) and adds the base with a 16-bit `adc`.

**Where the port keeps it.** `magicDamage()` in `src/battle/damage.cpp` keeps the low 16 bits of the sum. `tests/test_damage_formulas.cpp` (`DamageFormulaTest.MagicDamage_WrapsPastSixtyFiveThousand`) pins (150, 140, 99) at 32 and (150, 139, 99) at 65,104, against the cartridge's routine as well.

**If you want to change it.** Working the sum out in `int` and stopping it at 65,535 keeps the strongest spells at the cap instead of wrapping; every spell under the wrap is unchanged.

---

## A strong enough blow loses most of its damage at a high level

**What happens.** A blow's base damage multiplies the attack (the power, four times it for a monster, plus the vigor stat) by the level twice, and the first product is kept as a 16-bit number before the second multiplication. When it passes 65,535 the blow does a fraction of what it should. The Guardian at Vector, power 250 and level 71, has an attack of 1,056 to 1,063 (its vigor is drawn from 56 to 63), and 1,056 × 71 = 74,976 is kept as 9,440: its blows come to 2,618 to 2,756 before the target's defense where 20,795 to 20,933 was meant. For a party member it takes a weapon of power 255 held in both hands (counted as 446) with a vigor stat of 255 from level 94: at level 99 the blow comes to 2,494 where 40,506 was meant.

**Where the original does it.** `CalcDmg` (`battle/battle_main.asm:7253-7259`) reassembles the low two bytes of `Mult24`'s 24-bit product and drops the third before multiplying by the level again.

**Where the port keeps it.** `physicalDamage()` in `src/battle/damage.cpp` keeps the low 16 bits of the first product. `tests/test_damage_formulas.cpp` (`DamageFormulaTest.PhysicalDamage_TheFirstProductByTheLevelKeepsSixteenBits`) pins a party member's blow at 2,494 at level 99 and 2,070 at level 98, against the cartridge's routine as well.

**If you want to change it.** Keeping the whole product makes the Guardian's blows, and a level-94-plus party member's strongest blows, land at their full strength; every blow under the cut is unchanged.

---

## A hard enough Atma Weapon hit does almost nothing

**What happens.** The Atma Weapon multiplies each hit's damage by its strength — the wielder's level, times its HP left counted in 256s, divided by its maximum HP counted the same way — divides by 64 and adds 1, and keeps the result as a 16-bit number. When the damage times the strength reaches 4,194,304 the result starts over from zero. At level 99 and full HP the strength is 99, so any hit of 42,367 or more before the weapon's own step wraps: a hit of 45,000 does 4,074 instead of the 9,999 a hit can do at most, and one from 42,367 to 48,830 always shows less than 9,999. A level-99 wielder's critical hit can be that strong. The beam the hit shows is chosen from the wrapped number, so such a hit can also show a shorter beam.

**Where the original does it.** `UltimaEffect` (`battle/battle_main.asm:2248-2281`) multiplies with `Mult24`, shifts the 24-bit product right six times keeping 16 bits (`LsrA`, `:2150-2158`), adds 1 with a 16-bit `inc`, and compares that with 501 and 1001 for the beam.

**Where the port keeps it.** The Atma Weapon's step in `targetDamage()` in `src/battle/damage.cpp` keeps the low 16 bits. `tests/test_target_damage.cpp` (`TargetDamageTest.Atma_TheDamageWrapsPastSixtyFiveThousand`) pins 45,000 at level 99 at 4,074 with the longest beam, against the cartridge's routine as well.

**If you want to change it.** Working the product out in `int` and stopping it at 65,535 lets the strongest Atma Weapon hits reach the 9,999 cap; every hit under the wrap is unchanged.

---

## A monster that drains with its special attack answers its own drain

**What happens.** A drain that is a blow marks the drainer as having been attacked by its own target, waiting to answer it. A monster whose special attack drains is then counted as attacked, and once anything has damaged it during the battle its counter script's "if hit" condition holds, so it answers its own drain at once. Number 128, whose special attack drains HP, and Soul Saver, whose special attack drains MP, both use their special attack in their main script and both counter "if hit": each can follow its own drain with a counterattack. A drain that is a spell marks the drainer without the waiting, and nothing follows it.

**Where the original does it.** `CalcMaxDmg` (`battle/battle_main.asm:1911-1924`) marks the drainer with `_c2362f` (`:8641-8652`), whose waiting bit is the carry the attack's physical bit left at `:1892-1893` — clear after a Zombie drainer's draw gave Poison or Blind (`ZombieEffect`, `:2220-2233`). `CheckRetal` (`:12534-12563`) starts the counter script of a battler waiting to answer someone else, and the "if hit" condition `AICond_05` (`:4704-4712`) holds once `$327c` names a battler that has damaged it (`:2964`).

**Where the port keeps it.** `targetDamage()` in `src/battle/damage.cpp` marks the drainer's `Battler::lastAttacker` and `Battler::retaliationPending`, and `checkCounterattacks()` in `src/battle/battle_loop.cpp` reads them. `tests/test_target_damage.cpp` (`TargetDamageTest.Drain_TheDrainerWaitsToAnswerAfterABlowNotASpell`, `TargetDamageTest.Drain_AZombieDrainersBlowWaitsOnlyWhenItsDrawGaveNothing`) pins the mark, against the cartridge's routine as well.

**If you want to change it.** Marking a blow's drainer without the waiting, as a spell drain does, stops it answering its own drain; a battler a drain hits still answers it.

---

## An attacker that hides and dies waits to answer itself after some blows

**What happens.** An attacker effect that hides its attacker and sets it to die marks the attacker as attacked by itself. Whether that mark waits to be answered is decided by the processor's carry as the attack left it, not by the attack: it waits after a blow by a party member in a side attack, or by a monster in a pincer or a side attack, and not otherwise. Spiraler, the only attack with that effect, is a spell, so in play its mark never waits.

**Where the original does it.** `AttackerEffect_16` (`battle/battle_main.asm:10804-10814`) reaches `_c2362f` (`:8641-8652`) through `_c2384a` and `_c23852` with the carry `UpdateFacingDirection` (`:3218-3271`) left: its `lsr` of the physical bit, then `cmp #$03` for a party member (`:3227`) or `cmp #$02` for a monster (`:3251`). `DoAttackerEffect` (`:10118-10129`) passes the carry through.

**Where the port keeps it.** `facingStepLeavesTheMarkReady()` in `src/battle/attacker_effects.cpp`, read by `spiraler()`. `tests/oracle/test_attack_oracle.cpp` compares the whole attack with the cartridge's frame.

**If you want to change it.** Passing `false` to `hideAndDie()` leaves the mark unready for every record, as it is for Spiraler's own.

---

## An attack after a bounce can take two lore list entries for its targets

**What happens.** A spell that bounces off Reflect leaves the bounce's aiming rule on for the rest of the command. Each later attack of the command, aimed at the other side only, goes half the time to the battler the last params block names in its attacker's place — and after a bounce that block is the bounce's, which holds there where the bounce off the second party slot went. When nothing bounced off that slot the place holds `$FF`, and the aim reads past the end of the battlers' target bits: it takes the lore list's entries for Revenge and Pearl Wind as the party's bits and the monsters' bits. A known lore's entry is `$3E` or `$3F`, an unknown one `$FF`; either overlaps almost any target set, so the attack is aimed at that word, bits that name no battler included. A pick of one target among them can land on such a bit, and the attack then reaches no one. It needs a command that makes more than one attack, one of them a spell that bounces.

**Where the original does it.** `CalcReflectDmg` (`battle/battle_main.asm:8387-8388`) sets `$ba` bit 4, which only its Launcher path clears (`:8393-8394`), and writes the bounce's block with `$a0` + the battler bounced off ← the battler it went to (`:8424-8427`). `CheckTargetsBattleType` (`:14727-14739`) reads byte 1 of the block before the next one (`$2c5f,x` with X = `$3a32`), doubles it and loads `$3018,x` as a word: X = `$FE` loads `$3116-$3117`, the lore list `InitSpellList` (`:14062-14079`) fills over the `$FF` `InitBattle` (`:6061-6067`) leaves. `RandBit` (`:13495-13515`) picks among all sixteen bits.

**Where the port keeps it.** `BattleScriptBuilder::lastParamsAttacker()` in `src/battle/battle_script.cpp` tracks the place; `loreListReadAsTargets()` and `pickOne()` in `src/battle/targeting.cpp` take the word and pick from every bit. `tests/test_attack_oracle.cpp` (`TheAttackAfterABounceTakesTheLoreListForItsTargets`) compares it with the cartridge's frame, and `tests/test_targeting.cpp` pins the word.

**If you want to change it.** Passing the attack's own attacker to `chooseTargets()` in `resolveAttack()` (`src/battle/attack.cpp`) aims a later attack back at the caster instead.

---

## The Phantom Train's background names two tiles nothing loaded

**What happens.** Two cells of the Phantom Train battle background's tilemap name tiles 652 and 653. No graphics block of any background covers those numbers: block 1 holds tiles 0 to 127 (0 to 255 when it is double width), block 2 128 to 255 and block 3 896 to 1023. On the hardware the two cells show whatever that part of video memory happened to hold from before the battle, which is not part of the background's art.

**Where the original does it.** `LoadBattleBG` (`btlgfx/btlgfx_main.asm:4090-4144`) transfers the three blocks to fixed places in video memory and the tilemap as it is; nothing checks that a cell's tile number lands in a block. The tilemap is the compressed stream `BattleBGTiles::GHOST_TRAIN` (`gfx/battle_bg.asm`), background `BATTLE_BG::GHOST_TRAIN` (50). The other background whose cells reach outside its blocks' art, `BATTLE_BG_31` (49), upstream marks unused and no map or event names it.

**Where the port keeps it.** `BattleBackgroundPicture::sheetTile()` (`src/data/battle_background_art.h`) returns nothing for a number no block loads, and `BattleBackground` (`src/render/battle/battle_background.h`) draws such a cell as a blank tile. `tests/test_battle_background_art.cpp` decodes all 56 backgrounds and pins that only this one has such cells, and that they are exactly these two.

**If you want to change it.** Drawing something there means choosing art the game never assigned; blank is the one choice that invents nothing.

---

## "Miss" sits right of the battler it is over

**What happens.** A damage numeral is centered on its battler, but the word "Miss" is not: shown on its own it starts at the battler's center and runs 16 pixels to the right, and shown with every other battler's numeral at once it starts 8 pixels further right still.

**Where the original does it.** A numeral's digits are copied into its graphics from the first tile, and its offset — how far left of the battler it starts — is half its width, 4 a digit (`btlgfx/btlgfx_main.asm:24733-24749`, `:24894-24911`). "Miss" is copied one tile in (`+$20`, `:24712`, `:24864`), and given an offset of 8 when shown on its own (`GfxCmd_0b :24717-24718`) and of 0 when shown together (`_c1a5fa :24841`, where the offset was cleared and never set for a miss). The two tiles of "Miss" therefore start 8 right of where the offset puts the numeral: at the center on its own, 8 past it together.

**Where the port keeps it.** `battle::ShownNumeral::offset` carries the two offsets (`kSingleMissOffset`, `kTogetherMissOffset` in `src/battle/presentation.cpp`), and `render::DamageNumbers` draws "Miss" one cell further right than its offset. `tests/test_battle_presentation.cpp` and `tests/test_battle_hud_components.cpp` pin both.

**If you want to change it.** Centering "Miss" means an offset of 8 and no extra cell in both cases.

---

## A counterattack is decided on statuses the battler never gets

**What happens.** Whether a monster answers an attack is decided on the statuses it is about to have. If they include Sleep, Confuse, Berserk, Frozen or Stop, its counter script runs without doing any of its actions, so it does not answer. Those statuses are taken at the start of the statuses taking effect, which is too early. The statuses it is immune to are not yet held back from coming off, the statuses going on and coming off have not yet done what they do, and a Zombie's statuses have not yet been taken away. A monster that is already a Zombie and is hit by something that would confuse it therefore does not answer. A Zombie cannot be confused, and the confusion never shows.

**Where the original does it.** `InitStatusVars` (`battle/battle_main.asm:11298-11312`) runs `CalcStatus` into `$3e60`/`$3e74` for a battler whose last attacker is marked waiting (`$32e0` bit 7). It does so before `UpdateStatus` masks the clears (`:11059-11061`, `:11070-11072`), before the status handlers run (`:11041-11080`), and before `_c24585` takes a Zombie's statuses off (`:11319-11328`). When those cells hold Sleep, Confuse, Berserk, Frozen or Stop, `ExecAIRetal` (`:12481-12493`) sets the counter script to run without its actions. The interpreter then treats every command below `$fc` as a failed condition (`:4370-4374`) and skips to the next "end if" or the script's end (`:4314-4325`).

**Where the port keeps it.** `applyStatusChanges()` in `src/battle/status.cpp` sets `Battler::statusForCounter` at the same point, for a monster's answer to read. `tests/test_status_changes.cpp` (`StatusChangesTest.TheStatusesForACounterattackAreTakenBeforeTheMask`, `StatusChangesTest.TheStatusesForACounterattackAreTakenBeforeTheHandlers`) pins both against the cartridge's own routine.

**If you want to change it.** Taking the statuses for a counterattack from the battler's statuses once the pass is over makes whether it answers follow what the player sees.

---

## A party member answers an action that made no attack as if it were the attack before

**What happens.** After every action the battle decides who answers it, and a party member's Retort, Interceptor and Black Belt answer only a physical hit. Whether the hit was physical is read from the last record loaded, not from the action just run. An action that makes no attack (a pose reset, a battle message, Scan, a story event) leaves the flag as the attack before it set it, so a party member it reaches is judged on that attack. Queuing a command loads its record too: a battler that queues one with no player choosing — a Muddled or Berserk party member, a monster, an AI's attack — sets the flag to that command's, and each action already waiting for the battler is aimed again in turn, the last one's left. The flag shares its byte with the start's spell lists and an equipment sum, so at the battle's start, and after an equipment change, it says whether the refreshed party member's stamina is odd until the next attack, and a start that refreshes no member leaves it set. The same refresh rewrites the level the next condemned count starts from (*An equipment change sets the level the next condemned count starts from*).

**Where the original does it.** `CheckRetal` reads bit 0 of `$11a2` (`battle/battle_main.asm:12565-12569`). The attack's record lands there when an action loads one (`InitTarget`, `:6452-6480`), and when a command below `$1E` is queued: `CalcCmdDelay` runs `InitTarget` for it before it looks at the targets (`:621-622`, `:637`, `:640-642`), for an automatic command (`:546-568`), a monster's own choice (`:1053-1054`), an AI's attack (`:4441-4442`) and each action already waiting (`:517-533`). An item used as itself loads none (`InitTarget_01`, `:6525-6527`). `ExecCmd` resets the action's other cells (`:3103-3109`) but not this one. `InitSpellList` fills `$11a0-$11d5` with `$ff` (`:14055-14059`) before the party is refreshed; `UpdateEquip` clears `$11a0-$11de` and leaves the member's stamina in `$11a2` (`:2302-2304`, `:2334-2339`), for each party member at the start, slot 3 first (`InitChars`, `:6204-6221`), and after an equipment change (`UpdateCharProp`, `:5621-5624`).

**Where the port keeps it.** `BattleState::lastAttackPhysical`, set in `CommandExecutor::execute()` and `CommandExecutor::aim()` only when a record was loaded (`AttackInFlight::recordLoaded`, set by `loadAttackRecord()` and `itemAttack()`), and by the equipment refresh and `loadParty()` in `src/battle/party_setup.cpp`. `tests/test_attack_frame.cpp` (`CommandExecutor.AnActionThatMakesNoAttackKeepsTheLastAttacksPhysicalFlag`, `CommandExecutor.AQueuedFightLoadsTheBattleRecordsPhysicalFlag`, `CommandExecutor.AQueuedSpellLoadsTheSpellsRecord`, `CommandExecutor.TheLastOfTwoPendingActionsLeavesItsRecord`, `CommandExecutor.AQueuedItemUsedAsItselfLoadsNoRecord`) and `tests/test_battle_start.cpp` (`StartBattle.TheLastAttacksPhysicalFlagStartsAsWhetherTheLowestMembersStaminaIsOdd`) and `tests/test_party_setup.cpp` (`EquipmentChanges.TheRefreshLeavesTheMembersStaminaAsTheLastAttacksPhysicalFlag`, `EquipmentChanges.AStartThatRefreshesNoMemberLeavesTheLastAttacksPhysicalFlagSet`) pin it; the cartridge checks compare the flag with `$11a2` at every loop step of a whole battle and at every start.

**If you want to change it.** Setting `lastAttackPhysical` to false for an action that makes no attack, and leaving it alone at the start and in the equipment refresh, judges each action on its own hit.

---

## A failed Steal is remembered as a Fight

**What happens.** A battler records the command it was last hit with, and a monster's script can answer a command used against it ("if hit by Steal"). When Steal fails — the target has nothing, the chance or the draw is against the thief, the slot drawn is empty, or a monster's steal finds no gil — the target's record is written over with Fight. A monster scripted to answer Steal therefore answers only the steals that succeed, and one scripted to answer a Fight answers a failed Steal as well.

**Where the original does it.** `TargetEffect_52` (`battle/battle_main.asm:9307-9379`) writes 0 into `$3d48,y` on every failure (`:9353-9356`), after `_c235e3` (`:8586-8588`) has recorded the command used. `AICond_01` (`:4667-4682`) compares `$3d48` with the script's commands.

**Where the port keeps it.** `steal`'s failures in `src/battle/target_effects.cpp` set `Battler::lastHit.command` to Fight. `tests/test_target_effects.cpp` (`TargetEffectTest.StealingFromATargetWithNothingSaysSoAndIsRememberedAsAFight`, `TargetEffectTest.AMonstersStealFailsOnADrawOf192OrMore`) pins it, against the cartridge's routine as well.

**If you want to change it.** Leaving the record alone on a failure lets a monster answer every Steal used against it.

---

## A monster's Steal takes its level times 256 gil

**What happens.** A monster that steals takes gil from the party: its level times 256, plus 20. A level-12 monster takes 3,092; a level-40 one 10,260. GP Rain, worked out right beside it, takes the level times 30 — 360 and 1,200 for the same two — which is the scale the steal looks meant to have.

**Where the original does it.** `TargetEffect_52` (`battle/battle_main.asm:9363-9367`) builds the amount as `lda $3b18,x; xba; lda #$14` — the level as the high byte, 20 as the low — and hands it to `TakeGil`. `AttackerEffect_51` (`:10362-10366`) multiplies the level by 30 with `MultAB`.

**Where the port keeps it.** `monsterSteals()` in `src/battle/target_effects.cpp`. `tests/test_target_effects.cpp` (`TargetEffectTest.AMonsterStealsItsLevelTimes256Plus20Gil`) pins the amount, against the cartridge's routine as well.

**If you want to change it.** Multiplying the level by 30, as GP Rain does, gives an amount on GP Rain's scale; whatever the party loses still goes to the monster's gold.

---

## A failed Metamorph says the monster became an item

**What happens.** Metamorph draws an item from the monster's pack, then draws against the monster's odds. The message "Better off {item}!" naming the drawn item is put in the place of the attack's animation before the odds are drawn, so it shows whether the monster turns or not. On a failure the monster stays in the fight and the party gets nothing, under a message saying it became the item. In the first fight, a guard given odds that never succeed shows "Better off Green Cherry!" for 65 frames and stays standing.

**Where the original does it.** `TargetEffect_12` (`battle/battle_main.asm:9385-9418`) stores the item in `$2f35` and writes animation command `$02` with message `$1d` into `$3a28`/`$3a29`, adding it to the script (`:9396-9403`), and only then compares a draw with `MetamorphRateTbl` (`:9407-9409`), branching past the item and the monster's death on a failure.

**Where the port keeps it.** `metamorph()` in `src/battle/target_effects.cpp`. `tests/test_target_effects.cpp` (`TargetEffectTest.AFailedMetamorphStillWritesBetterOffInPlaceOfTheAnimation`) pins it, against the cartridge's routine as well; `tools/damage-trace/README.md` shows the failed Metamorph set up on the running cartridge.

**If you want to change it.** Writing the message after a successful draw only leaves a failed Metamorph with the attack's own animation.

---

## One Mag Roader answers attacks with Wild Cat's turn script

**What happens.** The fourth Mag Roader's script ends its turn part and is missing the marker that ends its counterattack part. The game therefore reads the next script in the table — Wild Cat's turn part — as the Mag Roader's counterattacks. When it is attacked and is the only monster left, it may answer with Fire Ball (one time in three, nothing otherwise); with others still standing it answers with Wild Cat's blows, alternating between its two turns.

**Where the original does it.** `battle/ai_script.asm:2530-2537` (script 243) has no `end_retal`. `InitAI` (`battle/battle_main.asm:7442-7466`) takes the byte after the turn part's end as the counterattack part's start unless it is `$ff`: that byte is the first of script 119 (`:2542`), 3410 bytes into the script block.

**Where the port keeps it.** `src/data/generated/ai_scripts_data.inc` gives script 243 the counterattack part `kWildCatTurn`, and `readyAi()` (`src/battle/ai.cpp`) sets it as the slot's. `tests/test_ai_run.cpp` (`AiReadyTest.TheMagRoaderAnswersWithWildCatsTurnPart`) and `tests/test_ai_run_oracle.cpp` (`AiRunOracleTest.TheMagRoadersCounterattackPartIsWildCatsTurnPart`) pin it, against the cartridge's routine as well.

**If you want to change it.** Giving the row an empty counterattack part makes the Mag Roader answer nothing, as its own script reads.

---

## A condition on the monster itself leaves the monster as the target

**What happens.** A script condition that names a target also makes it the target of the attacks that follow it in the block. For a condition on the monster itself the game means to clear that target afterward, and clears only the party's half of it: the monster's own place stays. A monster's next attack in such a block is aimed at itself unless the script sets a target first. A party member a scripted battle gives a script is left with no target.

**Where the original does it.** `AICond_17` (`battle/battle_main.asm:4920-4939`), the target test six other conditions also use, ends with `stz $fc; stz $fc` (`:4936-4937`) when the operand is `SELF`: the same byte twice, the party's half of the targets word, with the accumulator one byte wide.

**Where the port keeps it.** `ConditionRules::testTarget()` in `src/battle/ai_conditions.cpp` keeps the targets' monsters only. `tests/test_ai_conditions.cpp` pins it for a monster and for a party member, against the cartridge's routine as well.

**If you want to change it.** Clearing the whole targets word leaves the attacks after the condition aimed as the run started.

---

## A new monster keeps the script memory of the one before it in its slot

**What happens.** When a battle changes formation, each monster slot keeps what its last monster's script had: its own variable and timer, where each part of its script had stopped at a wait and how many blocks it had skipped then, and — if the new monster's script has no counterattack part — the old monster's counterattack part. The new monster's first turn can therefore go on from the middle of the old monster's script, and a new monster can answer attacks as the old one did.

**Where the original does it.** `Cmd_20` (`battle/battle_main.asm:13219-13230`) clears only `$3aa8`, `$3e54`, `$2001` and `$320c` before loading the new monsters; `InitAI` (`:7442-7466`) writes the turn part's start and, only for a script with one, the counterattack part's.

**Where the port keeps it.** `readyAi()` in `src/battle/ai.cpp` sets the turn part and, only when the script has one, the counterattack part, and nothing else; `changeFormation()` leaves the slot's fields alone. `tests/test_ai_run.cpp` (`AiReadyTest.ANewMonsterWithNoCounterattackPartKeepsTheSlotsAndAllItsScriptMemory`) and `tests/test_ai_run_oracle.cpp` (`AiRunOracleTest.ReadyingEveryScriptIntoASlotThatHeldAnotherKeepsWhatTheCartridgeKeeps`) pin it, against the cartridge's routine as well.

**If you want to change it.** Clearing `Battler::turnResume`, `counterResume`, `counterScript`, `aiVariable` and `turnTimer` when a monster is loaded starts each new monster's script afresh.

---

## A new monster keeps the innate statuses of the one before it in its slot's equipment word

**What happens.** A monster's second and third innate status bytes go into its slot's equipment word as it is loaded, the word a party member's equipment statuses live in. When a battle changes formation the word is not cleared, so each new monster's are added to those of the monster that held the slot before it. The word's Silence, Berserk, Confuse, Sap, Regen, Slow, Haste, Shell, Protect, Reflect and Float cannot be put on the battler, so a new monster cannot be given any of those its slot's earlier monsters had innately.

**Where the original does it.** `LoadRageProp` (`battle/battle_main.asm:7536-7538`) ORs `MonsterProp+28`, the status 2 and 3 bytes, into `$3c6c,y`; `Cmd_20` (`:13218-13228`) clears only `$3aa8`, `$3e54`, `$2001` and `$320c` before loading the new monsters; `UpdateImmuneStatus` (`:6388-6421`), from `InitStatus` after the load, takes the word's statuses under the mask `$ee78`, and Float, out of the statuses the battler can be given.

**Where the port keeps it.** `loadMonsterTraits()` in `src/battle/battle_start.cpp` adds the monster's bytes to `Battler::equipmentStatuses`, `changeFormation()` leaves the field as it is, and `refreshStatusImmunity()` in `src/battle/party_setup.cpp` takes the word's statuses out of `inflictableStatuses`. `tests/test_system_commands.cpp` (`FormationChange.ANewMonsterKeepsTheStatusesItsSlotsEquipmentWordHeld`) pins it, and the whole battle's comparison lays the word for every battler.

**If you want to change it.** Clearing a monster slot's `equipmentStatuses` in `changeFormation()` before the new monsters are loaded gives each new monster its own statuses alone.

---

## Thirteen items obtained bring three more that were never obtained

**What happens.** A battle's start empties the first 13 of the 16 places for items the party comes away with. The last three keep whatever was in them. When a thirteenth item is obtained in one battle, whatever those three places hold follows it into the inventory. On a console just switched on they hold part of the opening's Magitek armor animation, which reads as 108 Thief Knives, 112 Silk Robes and 136 Excaliburs; an item the party does not already hold arrives in that number, past the usual 99. The fourteenth, fifteenth and sixteenth items obtained in that battle then wait in those places and stay out of the inventory until a twenty-ninth is obtained, or until a later battle's thirteenth.

**Where the original does it.** The graphics program's start writes `$FF` over the list's first 64 bytes, where 80 are the list (`btlgfx/btlgfx_main.asm:2475-2480`, marked "should be #$0050" in the disassembly), and zeroes the two counts (`:43456-43460`). The merge (`_c14445`, `:9448-9494`) runs on until it meets an empty place. The title and cutscene program, laid over `$7E:5000` at every power-on (`cutscene/cutscene_main.asm:81-122`), leaves `cutscene/opening.asm:1309-1314` in those places.

**Where the port keeps it.** `itemsObtainedAtBattleStart()` in `src/battle/items_obtained.cpp` empties places 0-12 and lays `BattleStart::itemsObtainedTail` into places 13-15; `writeBack()` hands them back on `BattleResult::itemsObtainedTail`. `itemsObtainedTailAtPowerOn()` reads the power-on bytes out of the cartridge's own title program. `tests/test_items_obtained.cpp` (`ItemsObtained.TheThirteenthItemBringsTheLastThreePlacesIntoTheInventory`, `ItemsObtained.TheFourteenthToSixteenthWaitUntilTheTwentyNinth`) and `tests/test_battle_end_oracle.cpp` (`BattleEndOracleTest.TheLastThreePlacesAtPowerOnAreThreeItemsInNumbersPastTheMost`) pin it, against the cartridge as well.

**If you want to change it.** Emptying all sixteen places in `itemsObtainedAtBattleStart()` ends both.

---

## A full inventory holds back every item obtained after the one that would not fit

**What happens.** With no empty inventory slot, an obtained item the party does not already hold stays where it is, and every item obtained after it waits behind it, even ones the party holds.

**Where the original does it.** `_c14445` (`btlgfx/btlgfx_main.asm:9448-9494`) returns at a full inventory (`bcs @44a1`, `:9469-9470`) without moving its count, so every later merge starts at the same place.

**Where the port keeps it.** `mergeItemsObtained()` in `src/battle/items_obtained.cpp`. `tests/test_items_obtained.cpp` (`ItemsObtained.AFullInventoryStopsTheMergeAndEverythingBehindItWaits`) and `tests/oracle/test_battle_end_oracle.cpp` (`BattleEndOracleTest.TheListByHand`) pin it, against the cartridge as well.

**If you want to change it.** Passing over a place that does not fit, instead of returning, lets the items behind it in.

---

## A Leap loses the items still on their way to the inventory

**What happens.** When Gau leaps, or a battle ends by teaching its rages, the Morph supply is not saved, items still in a party member's hand are not put away and obtained items not yet in the inventory are lost.

**Where the original does it.** `BattleEnd_02` and `BattleEnd_05` (`battle/battle_main.asm:12023-12036`) learn the rages and go straight to `UpdateSRAM` (`:11961`); every other ending runs `_c24903` (`:12062-12086`) first.

**Where the port keeps it.** `playBattleEnd()` in `src/battle/battle_end.cpp` runs no wrap-up for `BattleEndReason::GauLeapt` and `RagesLearned`. `tests/test_battle_end.cpp` (`BattleEnd.ALeapAndTheRagesLearnedRunNoWrapUp`) pins it.

**If you want to change it.** Calling `wrapUpBattle()` before the rages in those two cases saves the supply and puts the items away.

---

## Two SwdTechs learned in one win are told of once

**What happens.** Cyan learning two SwdTechs, or Sabin two Blitzes, in one win is told of once: both are learned, and "Mastered a new technique!" or "Devised a new Blitz!" shows for the first only.

**Where the original does it.** `LearnAbilities` (`battle/battle_main.asm:15967-15992`) shows its message only when its flag in `$f0` was not yet set (`tsb $f0; bne`), and the win sets `$f0` to 0 only once (`:15320`).

**Where the port keeps it.** `levelEachMember()` in `src/battle/battle_end.cpp` keeps one flag for the technique message and one for the Blitz message per win. `tests/test_rewards_oracle.cpp` (`RewardsOracleTest.TwoTechniquesInOneWinAreToldOfOnce`) pins it against the cartridge.

**If you want to change it.** Telling of every `AbilitiesLearned::swdtech` and `blitz` returned tells of each.

---

## A wager held in two slots is taken from one of them

**What happens.** A colosseum match takes one of the wagered item from each inventory slot holding it, last slot first — until one slot runs out. From then on the search looks for empty slots instead, so a slot before it holding the same item keeps all of its count. Only an inventory holding one item in two slots shows it.

**Where the original does it.** `UpdateSRAM` (`battle/battle_main.asm:12135-12150`) compares each slot with the accumulator, and empties a slot that runs out with `lda #$ff`, which replaces the wager in the accumulator.

**Where the port keeps it.** `writeBack()` in `src/battle/battle_start.cpp`. `tests/test_battle_end.cpp` (`WriteBack.AWagerHeldInTwoSlotsIsTakenFromTheLastUntilItRunsOut`) and `tests/oracle/test_battle_end_oracle.cpp` (`BattleEndOracleTest.WriteBackSweep`) pin it, against the cartridge as well.

**If you want to change it.** Keeping the wager as the item looked for takes one from every slot holding it.

---

## A Rage takes the monster's nature over the party member's own

**What happens.** A party member who rages takes on the monster's whole nature: whether it dies at 0 MP, whether its name is hidden, whether it is human, the Imp critical, and whether it is undead. That replaces what the member's equipment gave — human always, undead with a Relic Ring — so a Relic Ring wearer raging as a living monster is no longer undead, and one raging as a monster that is not human is no longer human, until the equipment is next refreshed.

**Where the original does it.** `LoadRageProp` stores the monster's metamorph byte with the accumulator sixteen bits wide (`battle/battle_main.asm:7518`, the `plp` at `:7548`), so `lda f:MonsterProp+17,x` / `sta $3c94,y` (`:7546-7547`) lays the record's bytes 17 and 18 into `$3c94-$3c95`; byte 18 is the nature. `SetRage` runs it for the member raging (`:1013`), over what `UpdateEquipBattle` left in `$3c95` (`:6779-6782`), and the next refresh writes the whole byte again. Its readers: `:1828`, `:3027`, `:5838`, `:6980`, `:8305`, `:9115`, `:9161`, `:9914`, `:11107`.

**Where the port keeps it.** `loadMonsterTraits()` in `src/battle/battle_start.cpp` loads the nature with the rest of what a Rage takes (`loadMonsterNature()`), and `applyDerivedStats()` in `src/battle/party_setup.cpp` writes all five again. `tests/test_commands.cpp` (`Commands.ARageTakesTheMonstersWholeNature`, `Commands.ARelicRingsUndeadIsLostToALivingMonstersRageUntilTheNextRefresh`) pins it.

**If you want to change it.** Leaving `human` and `undead` out of what `loadMonsterTraits()` takes for a party member keeps the equipment's through a Rage.

---

## A Rage no one has chosen rages as Pugs

**What happens.** A Rage made by a party member who has chosen no monster copies the last rager's; when no one has raged yet, it copies the first party slot's, and when that member has chosen none either, the copy is no monster at all and the party member rages as Pugs, monster 255: Pugs' special attack and its animation, Pugs' attack graphic in both hands, Pugs' elements, immunities, statuses and nature, and the attack the action holds — the Fire spell for an action that holds none. It happens to a member who mimics a Rage at a later stage of the final battle before anyone has raged in that stage: Mimic remembers the Rage from the stage before, while the stage's start clears who raged last and what everyone raged as.

**Where the original does it.** `Cmd_10` (`battle/battle_main.asm:3334-3345`) tests the low byte of the rager's word at `$33a8`; at `$ff` it copies the byte of the last rager (`$3a93`, slot 0 at the start's zero fill) and zeroes the high byte. `SetRage` (`:1001-1013`) then reads that byte, `$ff`, as monster 255 for the animation (`MonsterSpecialAnim`), the attack graphic (`MonsterProp+26`) and `LoadRageProp`; it runs whatever the byte is (`:3350`). `_c21554` runs the action's attack, 0 for none, as Magic, Fire (`GetCmdForAI :5006-5020`). Mimic's memory (`SaveForMimic :333-357`, `$3f20-$3f2b`) lies outside the start's fills (`InitBattle :6056-6067`), which put `$ff` in every `$33a8` and 0 in `$3a93` at each stage.

**Where the port keeps it.** `rageCommand()` and `setRage()` in `src/battle/commands.cpp` read `Battler::fightsAs` through `rageNumber()` in `src/battle/battle_state.h`, where `kNoRage` is the byte of none; `BattleState::mimic` carries into a later stage (`src/battle/battle_start.cpp`). `tests/test_commands.cpp` (`Commands.ARageNoOneHasChosenRagesAsPugsAndMakesItsAttack`) pins it, and `tests/oracle/test_commands_oracle.cpp` runs "a rage no one has chosen" on the cartridge beside the port.

**If you want to change it.** Leaving `fightsAs` as it is in `rageCommand()` when the copy is `kNoRage`, and returning before `setRage()`, makes such a Rage set the Rage status and nothing more.

---

## A party member's Special attack deals no damage, cannot be dodged and lifts Reflect

**What happens.** A party member that makes the Special attack while it fights as no monster — it has not raged — deals no damage, hits whatever the target's evasion, takes Reflect off a target that has it, and is named for no monster. The one character that does it in the shipped game is Kefka at the Sealed Gate: the scripted battle there (`CharAiId::SEALED_GATE_1`) seats him as an enemy character running the script of the monster Kefka (Esper Gate), whose turns choose Special among their attacks. No other scripted battle's cast runs a script that names Special.

**Where the original does it.** The battle's start fills `$2000-$341f` with `$ff` (`battle/battle_main.asm:6061-6067`), the special attack at `$322d,x` and the monster it is named for at `$33a8-$33a9,x` among them. A monster's record (`LoadRageProp :7506-7507`), a Rage (`SetRage :1013`) and a caught Sketch (`Cmd_0d :3312-3313`) write the special attack; a party member seated by a scripted battle has none of them. `_c2299f` names the attack `$ef` as a special attack for any battler that is not an Imp (`:6927-6934`), and `CalcAttackEffect` reads `$ff` as no damage, cannot be dodged and Reflect removed (`:8195-8224`). `ShowAttackName_06` names it for `$ffff` (`:8742-8748`).

**Where the port keeps it.** `kNoMonsterSpecialAttack` in `src/battle/battle_state.h` is every battler's `specialAttack` until one of those writes it, and the attack frame's name command holds no monster (`MonsterSpecialAttackNameShown::monster`, `src/battle/attack.cpp`). `tests/test_attack_frame.cpp` (`AttackFrame.ASpecialWithNoMonsterDealsNoDamageAndCannotBeDodged`, `AttackFrame.ASpecialWithNoMonsterLiftsReflect`, `AttackFrame.ASpecialWithNoMonsterIsNamedForNone`) pins it, and the whole battles against the cartridge compare `$322d,x` and `$33a8-$33a9,x` at every step.

**If you want to change it.** Giving `Battler::specialAttack` another starting value in `src/battle/battle_state.h` changes what such a party member's Special does.

---

## Umaro's tackle and throw under a Rage are made with Fire

**What happens.** When Umaro rages, his rage's Battle or Special attack sends him to his own attacks, and a tackle or a throw he makes then is made with the spell Fire's record: a magic hit, fire-elemental, still undodgeable and ignoring defense, with the power of his hands, his level and his vigor behind it. The target is recorded as last hit by Fire, which an enemy's counterattack script can read. A tackle or throw under a Fight is the plain hit, as it should be. Umaro's own commands hold no Rage, so the shipped game reaches this only where a battle gives him one.

**Where the original does it.** `InitUmaroAttack` (`battle/battle_main.asm:3829-3841`) aims his attack with `_c2298a` (`:6892-6909`), which hands the command as chosen to `InitTarget` with the attack in B (`:6479`). The roll that picked the tackle or the throw left B at 0 (`RandBitWithRate :13525-13545` shifts the offered bits out of it; `RandA :12390-12404` gives it back unchanged). A command that uses no spell loads the Battle attack whatever B holds (`InitTarget_00 :6548-6550`); Rage is one that uses a spell (`:6538-6539`), so `InitTarget_02` (`:6540-6542`) loads attack 0, Fire, and writes it into `$3410` as the last spell, which `_c235e3` (`:8585-8594`) records on the target.

**Where the port keeps it.** `kUmaroAttackRecord` in `src/battle/commands.cpp` is the attack Umaro's attacks are aimed with, passed to `plainCommandAttack()`. `tests/test_commands.cpp` (`Commands.UmarosTackleUnderARageIsMadeWithFiresRecord`, `Commands.UmarosThrowUnderARageIsMadeWithFiresRecord`, `Commands.UmarosTackleUnderAFightKeepsTheBattleRecord`) pins it, and the whole battles against the cartridge compare the record and the target's last hit at every step.

**If you want to change it.** Passing `attack.attack` instead of `kUmaroAttackRecord` in `loadUmaroAttack()` makes a raging Umaro's tackle and throw the rage's own Battle or Special attack.

---

## A morph that runs out while a battle's end plays leaves the Morph supply at nothing

**What happens.** A battle that ends with a party member in Morph keeps the Morph supply as the meter stands — but the meter keeps running down through the frames the end plays, and if it runs out in them the supply is saved again by a meter of nothing: it drops to 0. In a win the magic points Terra earns are added to the supply partway through, so a meter running out after them loses those too. The longer the end — the wrap-up's wait, then every message of a win — the more of the supply is at risk.

**Where the original does it.** The wrap-up saves the supply first (`_c24903`, `battle/battle_main.asm:12064`, `SaveMorphCounter :1762-1771`), then waits 32 frames with battle time running (`:12076-12080`; `BtlGfx_01`, `btlgfx/btlgfx_main.asm:392-409`, calls `UpdateBattleTime`). `DecMorphCounter` (`:2815-2829`) runs on every second frame of those and, when the meter runs out, empties it and calls `SaveMorphCounter` again, which multiplies the supply by the emptied meter. Nothing stops the morph before the end begins.

**Where the port keeps it.** `BattleSim::tick()` in `src/battle/battle_sim.cpp` plays the end a part at a time through `continueBattleEnd()` (`src/battle/battle_end.h`), with `tickBattleTime()` running on every frame between the parts, so `runDownMorph()` (`src/battle/morph.cpp`) saves the supply when the meter runs out there. `tests/test_battle_sim.cpp` (`BattleSim.AMorphRunningOutInTheWrapUpsWaitLeavesTheSupplyAtNothing`, `BattleSim.AMorphRunningOutAfterTheMagicPointsAreAddedLeavesTheSupplyAtNothing`) pins it, and `tests/oracle/test_battle_whole_oracle.cpp` (`BattleWholeOracleTest.AMorphRunningOutInTheWrapUpsWaitLeavesTheSupplyAtNothing`) pins it against the cartridge.

**If you want to change it.** Ending the morph in the wrap-up's first half (`closeTheMenus()` in `src/battle/battle_end.cpp`), after the supply is saved, keeps the saved supply whatever the end's frames do.

---

## A party member put back in Imp at a later stage of the final battle keeps their equipment unrefreshed

**What happens.** Each stage of the final battle after the first is meant to start by working out every seated party member's equipment again. A member still in Imp when the stage starts is not refreshed at the stage's first step, and neither is the member in the next party slot. Two members in Imp side by side in the third and fourth slots leave the third unrefreshed and the fourth refreshed. A member in Imp in the fourth slot also moves the windows' wallpaper byte on by one, which the stage's own start then lays again from the configuration, so nothing on screen changes.

**Where the original does it.** `RestartBattle` runs `InitBattle` again (`battle/battle_main.asm:63-64`), whose fill leaves `$FF` in the four equipment-change flags at `$2F30-$2F33` (`:6061-6067`); only the opening's graphics init clears them (`btlgfx/btlgfx_main.asm:2488-2490`), and a later stage's (`_c10076`, `:155-174`) does not. The stage puts each member's statuses on again from their record (`LoadCharProp :6640-6641`, `UpdateStatus :6128`), and Imp's handler falls into Rage's coming-off (`SetStatus_05`, `RemoveStatus_18`, `:11413-11432`), whose `inc $2f30,x` runs with the sixteen-bit accumulator `UpdateStatus` set (`:11034-11035`): it adds one to the flag and the byte above it, so a flag at `$FF` goes to 0 and carries one into the next slot's `$FF`, which goes to 0 too. The first loop step's `UpdateCharProp` (`:5597-5631`) refreshes only the slots whose flag is not zero, from the fourth slot down. A carry out of the fourth slot lands in `$2F34`, which `_c10fe0` (`btlgfx/btlgfx_main.asm:2193-2195`) lays from the configuration before anything reads it.

**Where the port keeps it.** `statusChangeAsksForEquipmentRefresh()` in `src/battle/party_setup.cpp` adds one to `BattleState::equipmentChangeFlags` as a sixteen-bit number, and `assembleBattle()` in `src/battle/battle_start.cpp` starts a later stage's flags at `kEquipmentChangeFlagFilled`. `tests/test_battle_start.cpp` (`StartFinalBattle.TheNextStageStartsEveryEquipmentFlagAtTheFill`, `StartFinalBattle.AnImpAtTheNextStageZeroesItsFlagAndTheNextSlots`, `StartFinalBattle.TwoImpsSideBySideAtTheNextStageLeaveTheHigherSlotsFlagAtOne`, `StartFinalBattle.TheFourthSlotsCarryGoesIntoTheWallpaperTheStageThenLaysAgain`) pins it, and the whole battles against the cartridge compare the four flags and the wallpaper byte at every step.

**If you want to change it.** Filling a later stage's flags with `kEquipmentChangeFlagFilled` after the stage's statuses are put on, instead of before, in `assembleBattle()`, refreshes every seated member at the stage's first step.

---

## An empty party slot at a later stage of the final battle is refreshed from the field program's stack

**What happens.** At each stage of the final battle after the first, a party slot nobody fills is given an equipment refresh as if someone were in it. The refresh builds that nobody's stats and equipment out of the thirty-seven bytes below the first character record. Those bytes are the top of the field program's stack, where the field's call into the battle and the battle's own calls keep their return addresses and saved flags. The shield and helmet are item 0. The armor is the item the field's saved processor flags number, and the relics are items 21 and 1. Magic power, stamina, speed and vigor are bytes of two return addresses and the battle's saved flags, and the first status byte is a return address's low byte. The actor is the byte last left in the cell below the first record. The frame interrupt writes it as it breaks into the battle's frame wait: the high byte of the direct page it saves, 0, since the battle runs on direct page 0. At a later stage's first step that byte is the one read: the stage's start opens the party's menus and clears the flag that holds them shut, and the clock, the look refreshes and their sheet loads run on the frames before the loop's first wait — the scroll's end, the monsters' entry and the four frames that end the stage's script — so the interrupt writes the cell after all of them. At the loop's other waits a frame whose own work pushes that deep writes the cell again after the interrupt, and the last writer of the frame stands: the clock taking in a command the player confirmed leaves the command's byte, or 0 for Magic, Lore, Summon and X-Magic, whose spell cost pushes after it; a party member's run roll leaves `$75`; a damage-over-time action (poison, Sap, Regen, the seize drain) leaves its battler's slot offset, 0 to 18 in twos; a gauge filling that opens a member's menu leaves `$02`; and a look refresh's sheet load leaves the data bank, `$7E`. The look refresh runs before the clock, so where a load and a menu opening share a frame the opening's `$02` stands. The Morph timer's Revert, the run-away action and the other counters' actions stop above the cell. The actor picks the character properties row the refresh takes six values from: battle power, defense, magic defense, evade, magic block and the run factor. The weapon is a byte of bank `$7F` which, once the battle has opened, is a byte of the first party member's sprite sheet: byte 26 of tile 67 of the graphics loaded for that member, or of the field's first map layer when no one sits in the first slot. A first-slot member carried into the stage under Morph has Esper Terra's sheet loaded by a look refresh on the four frames that end the stage's script, so the empty slot's weapon is item `$30`; Terra's own sheet and the imp's leave 0.

Almost all of it lands in cells nothing reads: the empty slot's own stats and immunities, and bytes of bank `$7F`. Its command rows stay the start's fill, every byte `$FF`, and its Genji Glove byte, the fill's `$FF` until then, takes the bit the refresh writes. The slot's menu is drawn again. The hands and status the refresh stores land in the first member's sheet, where a loaded sheet already holds the zeros it writes; the two boosts it writes below the first land there too, in the maxima's high bytes in the top two bits, and show in that member's frame 21 until the sheet is loaded again. When the empty slot is the last slot the refresh takes — the slots below it seated by nobody, or by members whose flags an Imp's carry zeroed — its sums also stand as the last attack's level, attacker stat and physical flag. The level is item 0's hit rate, 180; the stat is the hit rate of the item the bank-`$7F` weapon byte names; and the physical flag is the low bit of the stamina sum: `$61` plus the six items' stamina modifiers. All three stand until the next refresh or the next action writes them. Nothing reads them before then but a Possess made as the stage's first action, which is made with them: the level 180, the stat the hit rate of the item bank `$7F`'s byte names.

The battle's wrap-up, which every ending but a Leap and the one that teaches the rages runs, refreshes every slot whose flag is set once more, on the frame of the call that reached it: the win's, the loss's, or a special ending's — an end-of-battle event or the final battle's next stage. A slot with no record index then reads the record below the first out of that frame. Its vigor is 0, the high byte of the loop's call of the end check. Its first status byte is `$73` after a win, the low byte of the win's call of the wrap-up, whose Imp bit is set, so the slot sums as an Imp; `$D2` after a loss, the loss's call's low byte; and `$C2` at a special ending, the bank of the refresh's call of the equipment sums. The rest is as at a loop step. Its actor is again the byte last left below the first record. The wrap-up's frame waits lie deeper than the loop's, so the interrupt leaves other registers' bytes there: 0 after a win or a loss, the high byte of the accumulator it saves, and 2 at a special ending, the low byte of the index register X. The status window's HP and gauge steps run on every one of those frames and write the cell after the interrupt: `$68` after a win or a loss where a member stands at the gauge step's menu position with the gauge shown, `$27` where no one does; at a special ending `$64` on a member's frame, and `$69` or the interrupt's 2 on an empty position's. With the gauge hidden or the member morphed, the steps leave other bytes. In play the wrap-up refreshes a seated member whose equipment the battle's Item menu changed on a frame of the last step's menu or monster-name update, and never a slot with no record index: a status change's flag is taken by the next step's own refresh, and an empty slot has no menu.

**Where the original does it.** `UpdateCharProp` (`battle/battle_main.asm:5597-5631`) refreshes every slot whose equipment-change flag is not zero, the fourth first, and at a later stage an empty slot's flag is the start's `$FF` (`:6061-6067`). It reads the slot's record offset, the fill's `$FFFF` (`:5615`), so the hands and status it stores land in bank `$7F` (`:5616-5620`). `UpdateEquip` masks the slot's `$FF` and pulls the unmasked byte back (`:2295-2300`); one more, times a record's thirty-seven bytes (`:2305-2310`), is the record at `$15DB-$15FF`. It clears `$11A0-$11DE` (`:2301-2304`) and sums into it the actor at `$15DB` (`:2311`), the stats at `$15F5-$15F8` (`:2334-2339`), the status at `$15EF` (`:2340`), and the equipment at `$15FB-$15FF` and, with the index wrapped to `$FFFF`, `$7F:15FA` (`:2342-2348`). Absolute indexed addressing carries the index into the bank, so its two boost writes land at `$7F:15EB` and `$7F:15E7` (`:2349-2362`). The shield hand's hit rate is the last attack's level at `$11AF` and the weapon hand's the stat at `$11AE` (`CalcEquipEffect` `:2640-2641`), and the stamina sum sits at `$11A2`. `StartCondemn` reads the level (`:1513-1516`) and `CheckRetal` the flag's bit 0 (`:12567-12569`), each after an action, which writes the level first (`:6999`, `:7297`). Possess sets up no attack before `ExecAttack` (`Cmd_1c` `:3847-3854`), so the damage formulas read both as the refresh left them (`:7188`, `:7198`, `:7225`, `:7248`). `UpdateEquipBattle` (`:6733-6834`), `FixImmuneStatus` and `UpdateImmuneStatus` (`:6359-6433`) and `UpdateCmdList` (`:13560-13617`) then write the slot's cells, its command rows and the party's relic byte `$3A6D` from the sums, and mark its menu to be drawn again (`:13568-13569`).

The actor's byte is the frame interrupt's: the loop waits for the frame at `:72-73` (`WaitVblank` `btlgfx/btlgfx_main.asm:3566-3570`) with the stack pointer at `$15E7`, and `BattleNMI` saves the direct page there (`:1629-1639`), whose high byte lands at `$15DB`. The graphics program's frame work runs after the wait from a stack pointer of `$15E9`, the look step first and the clock last (`BtlGfx_01` `btlgfx_main.asm:396-406`), so a piece of it that pushes fifteen bytes or more writes the cell again. The clock's intake (`GetPlayerAction` `battle_main.asm:12620`, from `UpdateBattleTime` `:2671`) reaches it with `GetBitPtr`'s push of the command (`:13475-13476`), and for Magic, Lore, Summon and X-Magic with `GetMPCost`'s push of the slot offset's high byte after it (`:12978-12991`), which a command priced under Mimic's mark returns before (`:12975-12977`). A run roll (`CheckRunAway` `:15133-15134`) reaches it with `RandA`'s call of the multiplication (`:12391-12399`), whose return's low byte is `$75`. A damage-over-time action (`_c25b4f` `:14995-15028`) reaches it with `GetMPCost`'s push of the slot offset the counters stepped (`:12972`). A gauge filling that opens a member's menu (`_c211ef` `:2785-2806`) runs the graphics program's menu opening, whose `jsr _c102b2` (`btlgfx_main.asm:513`, under `BtlGfx_02` `:481` and `_c10286`) leaves its return's high byte, `$02`. A look refresh's sheet load (`_c12f79`, `_c13157` `:6953-6967`) saves the data bank in `LoadCharGfx` (`:8531`), `$7E`, which the battle program sets at its start (`battle_main.asm:58-60`). The Morph timer's Revert (`DecMorphCounter` `:2829`) and the run-away action (`CreateRunAwayAction` `:15094`) reach fourteen bytes and stop. A later stage's start runs `CheckPlayerAction` for every character (`InitBattle` `:6132`) and clears `$B1` (`:6072`); its script loads every sheet again as the scroll ends (`_c19275` `btlgfx_main.asm:22093`), starts battle time (`:22104`) and ends in four frames that each run the look step and the clock (`:22413-22418`), all before the loop's first wait. The command rows are the fill (`InitBattle` `:6061-6067`), which `UpdateCmdList` leaves for a slot with no character (`:13581-13611`), and `UpdateEquipBattle` writes the slot's Genji Glove byte (`:6749-6751`).

The rest of the stack is the field's. `Reset` sets the stack pointer to `$15FF` (`field/reset.asm:17-18`), and the field calls `ExecBattle` from its loop at that depth (`:124-128`), pushing the return `$0115`: relic 2 and relic 1. `ExecBattle` saves the flags, data bank 0 and direct page 0 (`field/battle.asm:77-79`): the armor, the helmet and the shield. It then calls `Battle_ext` (`:80`), pushing the return `$C0:C161`, which holds magic power `$C1` and stamina `$61`. `BattleMain` saves the flags, which hold the speed (`battle_main.asm:55-61`). The loop calls `UpdateCharProp` (`:74`), whose return's high byte is the vigor, 0. `UpdateCharProp` saves its two index bytes and calls `UpdateEquip` (`:5601-5602`, `:5623`), pushing the return `$C2:20CE`, whose low byte `$CE` is the first status byte. The weapon place, `$7F:15FA`, holds 0 on a machine parked at the reset code.

The wrap-up (`_c24903` `battle_main.asm:12062-12086`) closes the menus, waits 32 frames (`:12076-12080`) and jumps to `UpdateCharProp` (`:12086`). The loop's `jsr CheckBattleEnd` (`:113`) leaves its return at `$15F4-$15F5`, whose high byte is the vigor. After a win the end check calls `WinBattle` (`:11960`), which saves the flags (`:15284`) and calls the wrap-up (`:15296`); after a loss it calls `LoseBattle` (`:11921`), which saves the message (`:15589`) and calls it (`:15592`). Either way the end check's call return lies at `$15F2-$15F3`, the saved byte at `$15F1` and the wrap-up's call return at `$15EF-$15F0`, its low byte the first status byte. The end check reaches `BattleEnd_04` and `BattleEnd_06` with no call, by its jump table (`:11897`) or a branch; their calls of the wrap-up (`:11984`, `:12206`) leave its return at `$15F2-$15F3`, and `UpdateCharProp`'s two index bytes and `jsl UpdateEquip` then put that call's bank at `$15EF`. The wrap-up's frame waits are reached at a stack pointer of `$15E0` after a win or a loss and `$15E3` at a special ending, where `BattleNMI`'s saved accumulator (`:1632`) and X (`:1633`) put at `$15DB` the high byte of `$0001`, the frame flag `WaitVblank` loads (`:3567-3568`) under the high byte the graphics program's entry clears (`ExecBtlGfx_ext` `:78`), and the low byte of `$0002`, the frame wait's place in the graphics program's command table (`:80-81`). After each wait the status window's update (`UpdateCharText` `btlgfx_main.asm:9518-9536`) takes an HP or MP step and a gauge step whose calls push down to the cell. The last step's menu update and monster-name update (`BtlGfx_0b` `:293-316`, `BtlGfx_06` `:321-338`) each take a frame, so an Item-menu change can land then and keep its flag set until the wrap-up.

**Where the port keeps it.** It does the same. `applyEquipmentChanges()` in `src/battle/party_setup.cpp` refreshes every slot whose flag is set, an empty one included: it stores the slot's hands and first status byte into the record past the party's records (`BattleState::recordOf()`, `PastTheRecords::recordForNoRecord`) and works the slot out through the place its record index reaches (`RecordIndex::refreshRecordPlace()`), for an index of none the record below the first as a loop step leaves it, `recordBelowTheFirstAtALoopStep()` in `src/battle/past_the_records.cpp`: the field's frame and the battle's calls laid from the cartridge's call sites, and the weapon and the maxima's high bytes from `BattleState::pastTheRecords`, which in a battle the first member's sheet writes ([docs/engine/battle/start.md](engine/battle/start.md#a-seat-no-record-holds)). The actor is `BattleState::actorLeftBelowTheRecords`: the byte the host hands the battle for the frame's work (`BattleInput::actorLeftBelowTheRecords`), with the battle's own writers over it as the tick runs them — `takePlayerAction()` in `src/battle/player_intake.cpp` (`actorTheIntakeLeaves()`), and `tryToEscape()`, `queueDamageOverTime()` and `fillTheGauge()` in `src/battle/battle_clock.cpp` (`actorTheRunRollLeaves()`, `actorADamageOverTimeActionLeaves()`, `actorAMenuOpeningLeaves()`) — and, when nothing wrote it, the interrupt's, `kActorTheInterruptLeaves`. The port's presentation hands `kActorASheetLoadLeaves` on a frame whose look refresh loads a sheet (`refreshPartyMemberLook()` in `src/battle/party_looks.cpp`) and nothing for the opening's refreshes, and it plays the four frames that end every script (`kScriptTailFrames`), each refreshing a look with battle time running, so a member carried into a later stage under Morph has Esper Terra's sheet loaded before the stage's first step. On a cartridge whose calls have no known place (the Japanese cartridge) the battle writes no byte for a menu opening or a run roll, and a refresh that would read the cell throws. At the wrap-up, `wrapUpBattle()` and the end's put-away part in `src/battle/battle_end.cpp` pass the call that reached it (`WrapUpCaller`, `wrapUpCallerOf()`) to `applyEquipmentChanges()`, which composes the record with `recordBelowTheFirstAtTheWrapUp()`: the end check's call and the caller's own read from the cartridge's call sites (`RomAsset::BATTLE_LOOP_CHECK_BATTLE_END_CALL`, `WIN_BATTLE_WRAP_UP_CALL`, `LOSE_BATTLE_WRAP_UP_CALL`), and the actor the handed byte or the interrupt's at the wrap-up's waits, `kActorTheInterruptLeavesAtAWinOrLoss` or `kActorTheInterruptLeavesAtASpecialEnding`. An empty slot's rows keep `MenuCommand`'s default, the fill, and its `mayHoldTwoWeapons` starts as `kMayHoldTwoWeaponsFilled`. Where the empty slot is refreshed last, `BattleState::lastAttackLevel`, `lastAttackStat` and `lastAttackPhysical` hold its sums, and a Possess made as the stage's first action is made with them. `tests/test_battle_start.cpp` (`StartFinalBattle.AnEmptySlotAtTheNextStageHasItsMenuDrawnAgainAtTheFirstStep`) pins the menu, and `tests/oracle/test_battle_whole_oracle.cpp` checks the refresh against the cartridge three ways — the cartridge, the port and the listing's reading — in `BattleWholeOracleTest.AnEmptySlotsRefreshGivesItTheRecordBelowTheFirstsSums`, `AnEmptySlotsRefreshLeavesItsRowsTheFillsAndWritesItsGenjiGloveByte`, `AnEmptySlotsRefreshStoresItsHandsAndStatusInTheRecordPastTheRecords`, `AnEmptySlotsRefreshWritesTheBoostsBelowTheFirstInBank7F`, `ARefreshEndingOnAnEmptySlotLeavesItsSumsAsTheLastAttack` and `ALaterStagesEmptySlotIsRefreshedIntoTheFirstMembersSheet`, with `AFinalStageScrollsOnToTheNext` and the equipment-change suite (`tests/oracle/test_equipment_change_oracle.cpp`), whose sweep draws a byte left below the first record. `tests/test_refresh_places.cpp` pins the record per call (`RecordBelowTheFirst.AtALoopStepTheActorIsWhatTheFrameLeft`, `AtTheWrapUpItIsTheEndChecksCallAndItsCallersOwn`, `TheJapaneseCartridgesWrapUpThrows`), `tests/test_battle_end.cpp` the wrap-up's refresh and its caller (`WrapUp.ASlotWithNoRecordIndexIsRefreshedThroughTheWrapUpsFrame`, `BattleEnd.EachOutcomeNamesItsWrapUpsCaller`), `tests/test_party_setup.cpp` a loop step's with a byte handed (`EquipmentChanges.ALoopStepRefreshesASeatWithNoRecordIndexAsTheActorTheFrameLeft`) and `tests/test_battle_sim.cpp` the byte taken each tick (`BattleSim.TheActorTheFrameLeavesIsTakenEachTick`). `tests/oracle/test_interrupt_frame.cpp` checks the interrupt's byte at each of the three waits, and `tests/oracle/test_battle_end_oracle.cpp` runs the wrap-up, the win and the loss against the cartridge on their callers' frames with a flag pending and a byte left below the first record drawn, and in seven hand cases: an empty slot after a win, a loss and a special ending with the interrupt's byte (`AWinsWrapUpRefreshesAnEmptySlotThroughTheWinsFrame`, `ALossesWrapUpRefreshesAnEmptySlotThroughTheLossesFrame`, `ASpecialEndingsWrapUpRefreshesAnEmptySlotThroughItsFrame`) and with each byte the status window leaves (`AWinsWrapUpRefreshesAnEmptySlotAsTheGaugeCallLeftItsActor`, `AWinsWrapUpRefreshesAnEmptySlotAsTheBlankingCallLeftItsActor`, `ASpecialEndingsWrapUpRefreshesAnEmptySlotAsTheGaugeLettersLeftItsActor`, `ASpecialEndingsWrapUpRefreshesAnEmptySlotAsTheDigitsLeftItsActor`). `tests/test_player_intake.cpp`, `tests/test_party_setup.cpp` and `tests/test_battle_clock.cpp` pin each writer's byte and the last writer of a frame standing (`PlayerIntake.TakingACommandInLeavesItsByteBelowTheRecords`, `TakingASpellCommandInLeavesNothingButZero`, `TakingASpellCommandInUnderMimicLeavesTheCommand`; `ActorLeftBelowTheRecords.TheIntakeLeavesTheCommandAndNothingForASpellCost`, `TheRunRollLeavesTheLowByteOfRandAsCall`, `ADamageOverTimeActionLeavesTheSlotsOffset`, `AMenuOpeningLeavesTheQueueUpdatesPage`, `ASheetLoadLeavesTheDataBank`, `ARunRollLeavesItsByteBelowTheRecords`, `AGaugeFillingThatOpensTheMenuLeavesItsPageBelowTheRecords`, `TheMorphTimersRevertAndTheRunAwayActionLeaveNothing`, `TheLastWriterOfAFrameStands`), `tests/test_battle_presentation.cpp` the hand and the script's last four frames (`ALookRefreshsSheetLoadIsHandedToTheBattle`, `TheOpeningsAndAStagesLoadsHandNothing`, `AStagesScriptTailLoadsACarriedMorphsSheet`), and `tests/oracle/test_battle_whole_oracle.cpp` compares the byte at every step of a whole battle and checks each writer three ways (`AFramesRunRollLeavesItsByteBelowTheRecords`, `AFramesDamageOverTimeActionLeavesItsSlotBelowTheRecords`, `AFramesMenuOpeningLeavesItsPageBelowTheRecords`, `AFramesSheetLoadLeavesTheDataBankBelowTheRecords`, `AFramesLookLoadAndMenuOpeningLeaveTheOpeningsByte`, `ALaterStagesEmptySlotIsRefreshedWithTheWeaponACarriedMorphsSheetLeaves`), the intake's in `tests/oracle/test_intake_oracle.cpp` (`EachRecordIsTakenInAsTheListingSays`).

**If you want to change it.** Passing over a slot with no one in it, in `applyEquipmentChanges()`, before its flag is read leaves the empty slot's cells and the last attack's values as the refresh before left them. A host whose presentation leaves another byte below the first record on a frame hands it in `BattleInput::actorLeftBelowTheRecords` on that frame's tick; a writer the battle runs is added where it runs, setting `state.actorLeftBelowTheRecords` with a rule of its own in `src/battle/past_the_records.h`.

---

## The Chain Saw takes its kill roll from past the random number table

**What happens.** The Chain Saw is meant to kill outright one time in four: on a random number whose low two bits are clear. It takes that number from 256 × N bytes past the start of the random number table, where N is the byte the field's dialog keeps its text's x position in. That byte is 0 when the console is switched on. Each dialog, each new line and each new page set it to 4, and each letter adds its width. A map's title sets it to the title's centering. So a battle the field starts after any dialog has been shown rolls the Chain Saw from 256 other bytes of the cartridge: at 4, the battle graphics program's code from `$C1:0100`. The chance of a kill is whatever share of those bytes has its low two bits clear. A battle the world program starts — an encounter on the world map, a battle on a vehicle, one on the Magitek train ride — runs on the world program's own direct page, which that program clears each time it starts, so there the roll comes from the table. In the shipped game the byte holds 4 as the first fight in Narshe starts, and 4 again as the battle after it starts.

**Where the original does it.** `Rand` (`battle/battle_main.asm:12378-12384`) steps the position at `$BE` with `inc $be` and loads it with `ldx $be`, and sets no register width. `CalcItemEffect` widens the index registers (`:7015`) and calls the tool's effect before it narrows them (`jsr (ToolsEffectTbl,x)` `:7089`, the `plp` at `:7091`). The Chain Saw's effect is `jsr Rand` (`ToolsEffect_03` `:7127`), so there `ldx $be` loads `$BE` and `$BF` together and `lda f:RNGTbl,x` reads `RNGTbl + $BF × 256 + $BE`. The position still steps as a byte. Nothing in the battle program writes `$BF`. The field writes it as its dialog's x position (`InitDlgText`, `field/text.asm:54-55`; `ShowMapTitle` `:135-158`; `DrawDlgText` `:955-958`; `NewLine` `:973-974`; `NewPage` `:1005-1006`), and `ExecBattle` calls the battle on the field's direct page (`field/battle.asm:69-80`). The world program clears its direct page from `$19` up (`InitHWRegs`, `world/init.asm:1403-1407`) and calls the battle on it from three places: an encounter (`world/move.asm:882-908`), a vehicle's battle (`world/world_start.asm:156-164`) and the Magitek train ride's (`:569-577`).

**Where the port keeps it.** `addToolEffect()` in `src/battle/item_attack.cpp` rolls the Chain Saw with `BattleRng::nextFrom(state.chainSawRollEntries)` (`src/battle/battle_rng.h`), which steps the position as `next()` does and reads the entries it is given. `BattleStart::chainSawRollEntries` hands the battle its entries, and a later stage of the final battle keeps them. They are the cartridge's 256 bytes at the table's place plus 256 × the byte, read with `assets::HiRomImage::readWithIndexHighByte()` (`src/assets/rom_reader.h`); left as they are, they are the table's own (`kRngTableEntries`), as a battle the world program starts has them. `tests/test_item_attack.cpp` (`ItemAttack.TheChainSawRollsFromTheBattlesChainSawEntries`), `tests/test_battle_state.cpp` (`BattleRng.NextFromReadsTheEntriesItIsGivenAtTheNextPosition`), `tests/test_battle_start.cpp` (`StartBattle.TheChainSawRollsFromTheEntriesTheBattleStartsWith`, `StartFinalBattle.TheNextStageKeepsTheChainSawsEntries`) and `tests/test_cartridge.cpp` (`HiRomImage.TheRngTableReadWithAHighByteOfZeroIsTheTable`) pin it, and `tests/oracle/test_battle_whole_oracle.cpp` (`BattleWholeOracleTest.AChainSawsRollWithTheByteAboveThePositionAtOneReadsPastTheTable`) pins it against the cartridge.

**If you want to change it.** Rolling with `state.rng.next()` in `addToolEffect()` takes the Chain Saw's number from the table in every battle, one kill in four.

---

## An empty party slot's hands are read from the field's map

**What happens.** As a battle starts it makes a record for each party slot's two hands, a slot nobody fills included. For that slot it reads the shield and the weapon out of two bytes of the field's map: two tiles of the first layer of the map the party is on. Each byte names an item, and the slot's two hand records are made for those items, though nobody holds them. Nothing reads those records. A record made for an item also leaves that item's targeting as the last record's, and every record made for no item after it carries that targeting. The records made after the slot's weapon are the weapons of the slots below it and the inventory's, so the map's items reach another record only when none of those holds an item. Then every empty inventory record carries a map item's targeting, and so does the record the battle makes later for no item: a colosseum match won for a prize of nothing puts that record among the items obtained, where the next battle's start empties it. Each later stage of the final battle reads the two bytes again; by then the first party member's sprite sheet has been loaded over them, so a later stage reads that sheet's bytes, which the slot's refresh stores back as it found them.

**Where the original does it.** `InitBattle` fills `$2000-$341F` with `$FF` (`battle/battle_main.asm:6063-6067`), and `InitParty` writes a slot's record offset at `$3010,x` only for a member it seats (`:7910`), so an empty slot keeps `$FFFF`. `InitInventory` runs with both registers sixteen bits wide (`:13913`). It reads each slot's shield with `lda $1620,y` (`:13919-13920`) and weapon with `lda $161f,y` (`:13928-13929`); with Y at `$FFFF`, absolute indexed addressing carries the index into the bank, so the bytes come from `$7F:161F` and `$7F:161E`. `LoadItemProp` keeps the low byte as the item (`:13985-13992`), returns for `$FF` (`:13993-13994`), and for any other item writes its targeting into `$2E74` (`:13999-14000`). The records go shields from slot 3 down, then weapons from slot 3 down, then the inventory from slot 255 down (`:13917-13941`). The field keeps its first map layer's tiles from `$7F:0000` (`field/map.asm:429-430`, `:479`; read at `$7f0000,x` in `field/player.asm:873` and `field/obj.asm:699`) and calls the battle program directly (`field/battle.asm:80`). The colosseum's prize is made a record whatever it is (`:15300-15306`). A later final-battle stage's start reloads the inventory (`:6125`), and the empty slot's refresh stores the weapon hand's item at `$7F:161E` and the shield hand's at `$7F:161F` (`UpdateCharProp` `:5610-5618`).

**Where the port keeps it.** The two bytes are the weapon and shield of the record past the party's records, `PastTheRecords::recordForNoRecord` (`src/battle/past_the_records.h`), which a battle starts from `BattleStart::pastTheRecords` and hands back in `BattleResult::pastTheRecords`. `loadBattleInventory()` in `src/battle/battle_inventory.cpp` makes every slot's hands through `BattleState::recordOf()`, which for an empty slot is that record, so the slot's two records and the targeting they leave are the original's. A later stage reads them as the first member's sheet left them, which the presentation hands the battle (`BattleInput::pastTheRecords`). A `BattleStart` written by hand holds zeros there: the Dirk in both hands, whose targeting is `$41`. `tests/test_party_setup.cpp` (`BattleInventory.AnEmptySlotsHandsAreTheRecordPastTheRecordsWeaponAndShield`) and `tests/oracle/test_battle_whole_oracle.cpp` (`BattleWholeOracleTest.AColosseumWinForNoPrizeCarriesTheEmptySlotsHandsTargeting`, `BattleWholeOracleTest.AnEmptySlotsHandRecordsAreTheRecordPastTheRecordsItems`) check it, the last two against the cartridge with the same bytes laid there.

**If you want to change it.** Handing `loadBattleInventory()` the two bytes the field's map holds there, and making the empty slot's two hand records from them in the cartridge's order, carries their targeting as the shipped game does.

## A Jump's ready stance aims at the action pool's top slot's targets

**What happens.** As a battler's Jump comes up it takes a ready stance and leaps, and the stance is aimed at the targets of whatever action holds the battle's highest action slot, or last held it, not at the Jump's own. The jumper turns toward the first of those targets, and the leap's animation is aimed at them. The battle hands out its highest free action slot first, so when that slot is free as the Jump is chosen, the Jump takes it and the stance is aimed where the Jump is. When an action made earlier still holds it, the stance is aimed where that action is. It shows as the jumper's facing in a side or pincer attack from the leap to the landing. The landing turns the jumper twice: first by the targets the last animation left, the stance's when nothing played between, and then by the Jump's own targets, which its animation takes as the landing begins. The Jump lands on its own targets, and the facing the second turn leaves decides its damage there: in a side attack a party member's physical blow hits a monster in the back when the two face the same way, and in a pincer attack a monster's blow does the same to a party member, and a hit in the back adds one to the damage multiplier.

**Where the original does it.** `_gaugefull` (`battle/battle_main.asm:5731-5790`) takes Y as the actor's first action slot doubled (`:5743-5746`). For a party member's Jump it stores the landing's command and targets with Y still the slot (`$3F28`, `$3F2A`, `:5763-5766`), and for every Jump it calls `UpdateCharGfxBuf` (`:5773`). That routine narrows the index registers to eight bits (`:15259`) and counts Y down by two from 6 until it is `$FE` (`:15260-15274`); its `plp` (`:15275`) restores the width, not Y. Back at `:5779` the sixteen-bit `lda $3520,y` reads `$7E:361E-$7E:361F`, the targets of action slot 127, and `InitGfxParams` (`:14438-14443`) copies them into the stance's block as its targets and targets hit. Every other command reaches `:5779` with Y the slot (`:5753-5754`). `AddToQueue` (`:12815-12826`) hands out the first free slot from 127 down. In the graphics program, `GfxCmd_0c` (`btlgfx/btlgfx_main.asm:21841-21873`) runs `init_all_anim` (`:25493-25499`): `SetAnimTargets` (`:25505-25512`) takes the block's targets as the animation's, and `_c19aa2` (`:23256-23353`) turns the jumper toward them, a party member at `:23264-23318` and a monster at `:23321-23353`. The landing, `CmdAnim_16` (`:27536-27553`), runs `_c19aa2` first (`:27540`), before anything sets the animation's targets, so that turn is by the word the last animation left; its animation then runs `set_caster_animation` (`:27298-27332`), whose `SetAnimTargets` (`:27318`) takes the Jump's own targets, and the jumper turns by them — measured on the side attack recorded with the top slot's targets written `FFFF` (`tests/fixtures/battles/side-attack-jump-ffff.log`): the stance at frame 251 turns the jumper left toward monster slot 0, the landing at 437 writes the Jump's own targets and turns the jumper right toward monster slot 3. The battle program reads that facing back: `UpdateFacingDir` (`btlgfx/btlgfx_main.asm:39958-39976`) writes the sprites' facings into `$2F50-$2F51`, and `UpdateFacingDirection` (`battle/battle_main.asm:3218-3271`), called before an attack's effect (`:8274`), marks the targets hit in the back from them for a physical attack, the monsters in a side attack (`$3A55`, `:3226-3246`) and the party in a pincer attack (`$3A54`, `:3250-3270`).

**Where the port keeps it.** `BattleState::topActionSlot` (`src/battle/battle_state.h`) is the top place of the shipped game's table: which waiting action holds it, if any, and the targets it holds. Every action added and taken off goes through `src/battle/actions.cpp`, which keeps it as `AddToQueue` and its callers do: an action added while no waiting action holds the place takes it and writes its targets there, Palidor's jump at the front of its list among them; Mimic's copies and the re-aim of a turn's chosen actions write the holder's targets again; taking the holder off its list frees the place and leaves its targets. What an action writes is `storedTargets()` (`src/battle/actions.h`), the bytes its maker stored: a command its targets; a script's dialog, variable change and effect the step's own byte and the first byte of the step after it, which those three actions carry as `nextStepByte` (`src/battle/action_queue.h`), since the shipped game reads every script step four bytes wide (`GetNextAICmd :4255-4265`); a story event, a pose reset and the other actions made with the targets the battle last aimed with, those targets, `BattleState::targetsBeingMade`, which every maker and aim writes as the shipped game writes `$B8-$B9`. The battle message a back, pincer, side or preemptive attack opens with is one of these: it stores the slots the setup seats over the byte the field leaves (`BattleStart::targetsMonstersByteAtEntry`) and holds the top place until it runs, so a Jump answered in the opening faces them; at a later stage of the final battle the pose resets the start's checks make store the monsters' byte the stage before left, the same way. Until a battle's first action takes the top place it holds what the cell held before the battle (`BattleStart::topSlotTargetsAtEntry`; a later stage of the final battle, the stage before's), which nothing reads before that store. Inside an attack the targets being made are the attack's live targets, written at every re-aim (`setAttackTargets()` in `src/battle/attack.h`), so an action a target effect makes stores the targets as aimed. `startAdvanceWait()` in `src/battle/battle_loop.cpp` hands a Jump's `ReadyStance` the top place's targets, and `turnToFaceTargets()` in `src/battle/battle_layout.cpp` turns the jumper toward the battler they name by comparing the two centers, an empty monster slot's where it stands; at the landing it turns the jumper by the last animation's targets and then by the Jump's own (`tests/test_battle_layout.cpp`, `AJumpLandsTurningByTheLastAnimationsTargetsAndThenByItsOwn`). The script comparison in `tools/damage-trace` compares a Jump stance's targets on both sides, and the action list it lays holds each slot's stored targets. `tests/oracle/test_battle_whole_oracle.cpp` (`BattleWholeOracleTest.AJumpsReadyStanceAimsAtTheTopSlotsTargets`) reads a drawn colosseum match where an earlier Fight holds the top slot: the stance carries the Fight's targets and not the Jump's own, and the battle agrees with the port to its end. The port's hit in the back is `hitInTheBack()` in `src/battle/attack.cpp`, read from `BattleState::facingRight`.

**If you want to change it.** Handing a Jump's `ReadyStance` the Jump's own targets in `startAdvanceWait()`, as every other command's stance is handed, aims the stance where the Jump lands; `BattleState::topActionSlot` then has no reader.

---

## A dance of none with no last dance changes the field to the byte past the dance table

**What happens.** A Dance dances the dancer's own dance, or the last dance chosen when it has none of its own. When there is neither, the dance is none, and none matches no battlefield's dance. On the coin's heads the battlefield changes to the byte the cartridge holds 255 places past its table of each dance's battlefield, and the step attack is cast; on tails the dancer stumbles. On FF3 1.1 (U) that byte is `$00`, `FIELD_WOB`. Only Mimic copying a Dance for a member who has never danced reaches it, and only while the last dance is none, which follows only a Dance record carrying no dance. The battle menu never writes one, so the shipped game does not reach it.

**Where the original does it.** `Cmd_13` (`battle/battle_main.asm:3707-3736`) takes `$3a6f` for a dancer whose `$32e1,y` is negative (`:3713-3716`), leaving A `$FF` when both are, and compares A with the field's dance in `BattleBGDance`, which holds dances 0 to 7 (`:3717-3719`). On a set carry from `RandCarry` (`:3720-3721`), `tax` and `lda f:DanceBG,x` (`:3722-3723`), with the index registers eight bits wide from `BattleMain`'s `shortai` (`:56-57`), read `$D1:FAAA`, 255 bytes past `DanceBG` at `$D1:F9AB` and inside the map initialization events; `:3724-3726` make it the animation's new background and the field, and `Cmd_02` casts the step. A clear carry is the stumble (`:3727-3736`). Mimic (`_c201d9`, `:298-327`) queues the copied command word for the mimicker, whose `$32e1,y` is `$FF` from the start's fill (`:6061-6067`) until it dances. `$3a6f` is zero from the start's clear (`:6056-6060`) and takes each Dance record's byte (`FixPlayerAttack`, `:12732-12738`). The battle menu's Dance input refuses an entry of none (`btlgfx/btlgfx_main.asm:20364-20373`).

**Where the port keeps it.** `danceCommand()` in `src/battle/commands.cpp` dances none when `Battler::dance` and `BattleState::lastDance` are both empty: heads changes the battlefield to `BattleState::noDanceBackground` and casts the step; tails, the stumble. `ingestCartridge()` in `src/assets/cartridge.cpp` reads the byte from the region `RomAsset::DANCE_BG` at the dance byte of none as `IngestedContent::noDanceBackground`, and a battle takes it as `BattleStart::noDanceBackground`. `tests/test_commands.cpp` (`Commands.ADanceOfNoneChangesTheBattlefieldToTheBytePastTheTableOrStumbles`) pins the dance, `tests/test_cartridge.cpp` (`Cartridge.ReadingACartridgeYieldsItsContent`) the byte, and `tests/oracle/test_commands_oracle.cpp` (`CommandsOracleTest.EachBodyRunsAsTheListingSays`, its two rows for a dance of none) runs heads and tails against the cartridge.

**If you want to change it.** Having `danceCommand()` stumble on a dance of none, or keep the battlefield as it stands on heads, keeps the battlefield from taking a byte outside the dance table.

---

## A Blitz past the eighth is checked against the blitzes known around nine places

**What happens.** A Blitz record names its technique by a number, and the battle checks that the party has learned it before making the attack: a Blitz not learned becomes the plain attack. A number from 8 to 127 is checked too, against the place it lands on counting around the eight blitzes and one place more, which no blitz fills. So 12 is taken as the fourth blitz and is made as attack `$5D` + 12 when the fourth is learned, and 17 lands on the extra place and is never learned. The battle menu writes 0 to 7 for a Blitz that was input and `$FF` for one that was not, so no record in the shipped game carries 8 to 127.

**Where the original does it.** `FixPlayerAttack` (`battle/battle_main.asm:12749-12763`) skips the check for a number with bit 7 set (`bmi`, `:12754`) and otherwise calls `_c21e57` (`:5119-5126`) with the number in X. That routine clears A, sets the carry, and rotates A left X + 1 times (`rol`, `dex`, `bpl`), with A eight bits wide: the bit goes around the eight bits of A and the carry, nine places, so it lands on bit X mod 9, and on the carry, leaving A zero, when X mod 9 is 8. `bit $1d28` (`:12757`) tests it against the blitzes known, and a number whose bit is not set becomes `$FF` (`:12759-12760`), which the base `$5D` carries past 255 to the plain attack `$EE` (`:12764-12774`). The menu's Blitz input stores what `CheckBlitzCode` returns as the record's attack (`btlgfx/btlgfx_main.asm:17243-17247`): the blitz matched, 0 to 7, or `$FF` (`:17193-17204`).

**Where the port keeps it.** `settleCommand()` in `src/battle/player_intake.cpp` checks a Blitz number below `$80` as the place it lands on counting around nine places, the ninth never learned. `tests/test_player_intake.cpp` (`PlayerIntake.ABlitzCountPastTheEightIsCheckedAgainstTheKnownBlitzesAroundNinePlaces`) pins it, and `tests/oracle/test_intake_oracle.cpp` (`IntakeOracleTest.EachRecordIsTakenInAsTheListingSays`, its three rows for a Blitz count past the eight) runs it against the cartridge.

**If you want to change it.** Checking only the numbers 0 to 7 in `settleCommand()` and keeping a larger one as it is gives a number past the eight its own count from the base.

---

## A morph timer's Revert, an AI's turn and a stage start's Jump carry the attack byte of the action last made, and the party's escape carries the index register its maker left

**What happens.** Every action waiting in the battle's table holds a command and an attack. Four kinds of action are made knowing only their command, and take as their attack whatever the battle last made: a monster's turn chosen by its script, a counterattack script's turn, a Jump for a fighter still in the air as a later stage of the final battle starts, and the Revert a morph makes when its meter runs out. A Revert made after a party member stepped back from a Fight carries that member's place, twice its index, as its attack. A later stage starts with nothing made, so its Jump carries the place of a near-fatal member whose relic cast a spell as the stage started, or 0. The party's escape holds the place of the member who set it off, or, when the battle's own escape job made it, the job's place in the battle's table of jobs, `$0A`, and the AI turns made after it carry that. Nothing shown depends on the byte: the Revert's animation plays the same whatever it holds, and the escape and an AI's turn never read it.

**Where the original does it.** `CreateAction` (`battle/battle_main.asm:12944-12964`) copies `$3A7A-$3A7B`, the command and attack being made, into the new slot as a word (`:12958-12959`). `QueueAction` (`:504-505`), `CheckRetal` (`:12561-12562`), `InitBattle` (`:6175-6176`) and `DecMorphCounter` (`:2827-2828`) store the command byte alone, eight bits wide, so `$3A7B` holds the attack the last maker wrote. `CancelAction` (`:1595-1600`) makes a pose reset with X the character's offset, and `CreateImmediateAction` (`:12885-12886`) stores A as the command and X as the attack. `actioncounter` (`:2757-2766`) and `CheckRunAway` (`:15120-15132`) reach `CreateRunAwayAction` (`:15083-15094`) with X the member's offset; `DecCounters` (`:14886-14891`) dispatches the battle-wide jobs through `jmp (GlobalCounterTbl,x)` with X twice the job's number, and `GlobalCounter_05` (`:15067-15076`) falls into `CreateRunAwayAction` with X still `$0A`. `Cmd_04` (`:4031-4033`) sends the Revert to `ExecSelfAttack`, which puts the byte into its script command, and `CmdAnim_04` (`btlgfx/btlgfx_main.asm:27862-27865`) plays animation 1 for every Revert. `RestartBattle` (`:63-64`) runs `InitBattle` at every later stage, whose clear zeroes `$3A7A-$3A7B` (`:6056-6060`); its `AfterAction2` (`:6132`) has a near-fatal member's relic cast its spells with no caster (`NearFatalEffect` `:1619-1653`), which writes `$26` and twice the member's index, before the Jump is made (`:6175-6177`).

**Where the port keeps it.** `BattleState::commandBeingMade` and `attackBeingMade` (`src/battle/battle_state.h`) are the two bytes, 0 at the start of a battle and of each later stage of the final battle. `addAdvanceWait()`, `addAction()`, `addCounterAction()` and `addImmediateAction()` in `src/battle/actions.cpp` write them, the last three with what `storedWord()` (`src/battle/actions.h`) gives for the action added. `prepareTurn()` and `checkCounterattacks()` in `src/battle/battle_loop.cpp` give an `AiTurn` the attack being made, as `runDownMorph()` in `src/battle/morph.cpp` gives the Revert and `assembleBattle()` in `src/battle/battle_start.cpp` the stage start's Jump, after the stage's settle has made any relic spell. `PartyEscape::member` (`src/battle/action_queue.h`) names the member who set the escape off, and `storedWord()` gives `kEscapeJobOffset` when there is none. `tests/test_action_queue.cpp` (`AttackBeingMade`, `StoredWord`), `tests/test_morph.cpp` (`MorphRunDown.ARevertMadeByTheMeterRunningOutCarriesTheAttackLastMade`), `tests/test_battle_start.cpp` (`StartFinalBattle.TheNextStageStartsWithNothingMadeAndAJumpInTheAirTakesZero`, `StartFinalBattle.ANearFatalRelicsSpellAtAStagesStartIsTheAttackAJumpInTheAirTakes`) and `tests/test_battle_clock.cpp` (`Escape`) pin it, and `tests/oracle/test_battle_whole_oracle.cpp` (`BattleWholeOracleTest.AMorphTimersRevertCarriesTheAttackLastMade`, `BattleWholeOracleTest.AnEscapeTheJobMakesStoresTheJobsOffset`) runs two drawn battles against the cartridge with every slot's attack byte compared.

**If you want to change it.** Giving the four actions an attack of their own where they are made, and `storedWord()` a fixed byte for the escape, leaves `attackBeingMade` with no reader but the slot.

---

## A monster slot a formation change emptied drops an item from past the item table

**What happens.** A formation change mid-battle empties every monster slot before the new formation's monsters load, and a slot the new formation does not fill keeps the status its last monster had. When that monster had fallen and the party then wins, the win's drop takes the slot as a fallen monster and reads its item through the slot's emptied index, 64 KB past the item table: on FF3 1.1 (U) a Thunderblade seven times in eight and a Jewel Ring once in eight, for every such slot. A monster script that changes the formation after one of the monsters has fallen reaches it in the shipped game.

**Where the original does it.** `Cmd_20` (`battle/battle_main.asm:13219-13228`) writes `$FFFF` into every monster slot's index word (`$2001,y`, `:13222-13224`) and leaves the first status byte (`$3EEC,y`), and `InitMonsters` (`:7672-7709`) loads the new monsters over the slots they fill alone. `WinBattle`'s drop (`:15482-15497`) tests a slot's status for Wound, Petrify or Zombie and nothing else, puts the roll's carry in bit 15, adds the index word, shifts the sum left twice through the carry and reads `lda f:MonsterItems+2,x`: for `$FFFF`, X is `$FFFC` for a common drop and `$FFFD` for a rare one, so the read lands at `$D02FFE` or `$D02FFF`, two bytes of the attack animation scripts holding `$0F` and `$B5`.

**Where the port keeps it.** `changeFormation()` in `src/battle/battle_start.cpp` resets an emptied slot's `monster` and leaves its status, and `monsterIndexWord()` gives `kNoMonsterIndex` for it (`src/battle/battle_state.h`). `dropItems()` in `src/battle/battle_end.cpp` reads every fallen slot's drop with `droppedItem()` (`src/data/monster_items.h`) from `BattleState::monsterItemsRun`, the 65,536 bytes from the table's start that `ingestCartridge()` reads in place from `RomAsset::MONSTER_ITEMS_RUN` and a battle takes as `BattleStart::monsterItemsRun`; with no cartridge, `compiledMonsterItemsRun()` holds `ItemId::EMPTY` past the table and nothing drops from there. `tests/test_monster_tables.cpp` (`MonsterItems.ASlotHoldingNoMonsterReadsTheRunsLastTwoBytes`, `MonsterItems.TheOffsetIsFourTimesTheIndexKeptToSixteenBits`), `tests/test_battle_end.cpp` (`Win.AFallenSlotWithNoMonsterDropsTheByteReadPastTheTable`), `tests/test_status_start.cpp` (`StatusStart.ASlotAFormationChangeEmptiesKeepsItsWoundAndHoldsNoMonster`) and `tests/test_cartridge.cpp` (`Cartridge.TheMonsterItemsRunIsTheTableAndTheBytesAfterThem`) pin it, and `tests/oracle/test_battle_whole_oracle.cpp` (`BattleWholeOracleTest.AFallenSlotAFormationChangeEmptiedDropsTheItemReadPastTheTable`) runs a drawn battle with such a slot against the cartridge.

**If you want to change it.** Skipping a slot whose `monster` is none in `dropItems()` keeps the drops to the slots that hold a monster.

---

## The first party member's sprite carries bytes the battle writes

**What happens.** The 37 bytes a battle reads and writes past the party's records, for a seat no record holds and for an empty slot, lie in the first party member's battle sprite: the top-left tile of its frame 22 and the bottom-right tile of its frame 21. What the battle writes there shows whenever a pose uses those frames — the HP, MP and status a win writes back for a seat no record holds, the boosts an empty slot's refresh writes at a later stage of the final battle — until the sheet is loaded again, which lays its own tile and two tiles of zeros back over them. A party member whose Clear look was taken as a stage of the final battle ended keeps being drawn whole at the next stage, its sheet loaded whole, until Clear comes off and on again. Four bytes of the field's first map layer lie beside them in the sheet's place: a Clear redraw of a first member's sheet nothing has loaded masks the record's helmet and first relic with them and zeroes them, and a load of the sheet zeroes them.

**Where the original does it.** The battle reaches the bytes through the start's `$FFFF` record offset (`battle/battle_main.asm:6063-6067`), `$7F:15FF` and up. The battle graphics program keeps the first member's sheet there: a load (`InitCharGfxMain`, `btlgfx/btlgfx_main.asm:8418-8426`) lays the sheet's tile 67 and two tiles of zeros over them at the opening and as the final battle's scroll to its next stage ends, and the look step (`_c12f79`, `:6699-6785`) redraws them for the Clear look, keeping each pixel of color 1 and clearing the rest, without loading the sheet.

**Where the port keeps it.** `FirstSlotSheetTiles` (`src/battle/first_slot_sheet_tiles.h`) holds the three tiles and where each of the battle's bytes lies in them; `PartyLooks` (`src/battle/party_looks.h`) loads and redraws them and hands the bytes to the battle (`BattleInput::pastTheRecords`), and the first member is drawn from `CharacterBattleSheets::sheet(graphics, tiles)`. `tests/test_first_slot_sheet_tiles.cpp` pins the places, the loads and the Clear redraw, and `tests/oracle/test_battle_whole_oracle.cpp` compares the bytes against the cartridge at every step of a whole battle (`BattleWholeOracleTest.ASeatNoRecordHoldsIsWrittenBackIntoTheFirstMembersSheetAtAWin`, `BattleWholeOracleTest.ALaterStagesEmptySlotIsRefreshedIntoTheFirstMembersSheet`).

**If you want to change it.** Drawing the first member from `CharacterBattleSheets::sheet(graphics)` alone shows its own tiles, whatever the battle writes; the battle's reads are unchanged.

---

## A vanish fade the final battle's scroll cuts never ends

**What happens.** A party member's Clear look comes and goes under a fade, one member at a time, and while a fade runs no other member's Clear look changes. When a stage of the final battle is won while a fade runs, the scroll to the next stage zeroes every fade's count and leaves the fade marked as running. The fade then never ends: for the rest of the battle no member's Clear look comes or goes, and the cut member's own look is only ever swapped by a load, never redrawn.

**Where the original does it.** The scroll's battle graphics command clears the counts (`BtlGfx_0c`, `btlgfx/btlgfx_main.asm:144-148`); the fade ends only when a count steps down to 0 under the fade's own turn (`UpdateCharPal` `:6454-6459`), and the look step does nothing while the lock is set (`_c12f79` `:6751-6754`, `:6763-6766`).

**Where the port keeps it.** `tickBattlePresentation()` in `src/battle/presentation.cpp` zeroes every `PartyMemberLook::vanishFadeLeft` on `ScrollFinalBattleBackground` and leaves `PartyLooks::vanishFading`; `countVanishFade()` clears the lock only when a running count reaches 0 (`src/battle/party_looks.cpp`). `tests/test_battle_presentation.cpp` (`BattlePresentationTest.AFadeCutByTheFinalBattlesScrollLeavesClearLooksLockedForTheRestOfTheBattle`) pins it.

**If you want to change it.** Clearing `vanishFading` where the scroll zeroes the counts lets Clear looks change again at the next stage.

---

## A spell order of 6 or 7 reads the next table and writes most spells over the field's cells

**What happens.** The config menu offers six spell orders, but the setting keeps three bits, and a won battle's spell learning or an edited save can leave 6 or 7. With 6 or 7 the battle lays its spell list out from the next table's bytes, and most spells land past the list's fifty-four places: they are left out of every party member's magic menu, which is nearly empty, and each one's number is written over a cell of the field's. Under order 6, white magic lands on the byte after the battle background, the field's battle flags and the seven bytes after them: with Cure 2 known, its number sets the flags' Veldt and field-music bits and clears Gau's, so the battle is fought as on the Veldt — Leap offered, no experience, Gau kept away, the field's music playing on. Under order 7 white magic lands on nine cells of the field's scratchpad, and under 6 or 7 effect magic (and under 7 black magic too) on the field's map pointers and BG3's clip. The seven bytes after the flags are never cleared, so a write stands through every later battle until the console is switched off.

**Where the original does it.** `InitSpellList` (`battle/battle_main.asm:14101-14121`) takes `$1D54 & 7` as the setting and adds the band's table byte at that index (`BlackMagicOrderTbl`, `EffectMagicOrderTbl` and `WhiteMagicOrderTbl`, six bytes each, then `AddToSpellListTbl`, `:14342-14354`) to each spell's number in a byte, storing the number at `$11A0` plus the sum (`:14118-14120`). The compaction reads places 0-53 alone (`:14147`). The places past the list are `$11E3-$11EB` (white at 6), `$1224-$122C` (white at 7) and `$128B-$129F` (effect at 6 or 7, black at 7); `$1200-$12FF` holds the field's direct page while the battle runs (`PushDP` `field/battle.asm:69`, `PopDP` `:85`). `InitCmd_01` offers Leap on the flags' bit 1 (`:13857-13858`), the end skips every monster's experience on it (`:15329-15331`), and the graphics program plays no fanfare on bit 3 (`BtlGfx_08` `btlgfx/btlgfx_main.asm:259-261`).

**Where the port keeps it.** `buildSpellLists()` in `src/battle/spell_lists.cpp` lays every known spell at its byte place over the 256 places, reading the spell-order run in place from the cartridge (`BattleState::magicOrderRun`), keeps the list's fifty-four, and writes each spell placed past it into the field cell its place is: `BattleState::byteAfterTheBackground`, `fieldFlags` (`FieldBattleFlags`), `bytesAfterTheFieldFlags` and `fieldDirectPage` (`src/battle/field_direct_page.h`), all handed back in `BattleResult`. `tests/test_spell_lists.cpp` pins each band's places at 6 and 7, `tests/test_battle_start.cpp` the flags' bits and the nine bytes in and out, and `tests/oracle/test_battle_whole_oracle.cpp` draws battles with orders 6 and 7 against the cartridge.

**If you want to change it.** Reading the setting as `config.spellOrder % 6` in `buildSpellLists()` keeps every spell in the list and every field cell untouched.

---

## An esper byte past the esper table reads the bytes after it, and its learning lands past the spell tables

**What happens.** A character record's esper byte under 128 names a row of the esper table, which holds 27 espers. A byte of 27 to 127 — which no menu writes, but an edited save or a battle reading a record through memory past the party's records can hold — is read as a row of the bytes after the table: its five spells and learning rates and its level-up bonus. Its summon is the attack table's row the byte plus Ramuh's names. A win's learning with such an esper raises the progress at byte 54 × learner + spell of the party's spell-progress run for whatever spell byte the row holds, so a spell byte of 54 or more raises another learner's progress or a byte after the twelve tables: the Morph supply, the SwdTechs known and their names, the Blitzes, lores, rages and dances known, the configuration's ten bytes and the window palettes. A byte of 128 or more is no esper and goes through the battle untouched.

**Where the original does it.** `LearnGenjuMagic` reads row byte × 11 of `GenjuProp` for every byte to 127, and adds each pair's rate to the progress byte `54 × learner + spell` with no bound on the spell. `ValidateSpellList` (`battle/battle_main.asm:14221-14231`) reads the summon row at the byte plus `$36` in the attack table. A level up reads the row's bonus, and a bonus of `$11-$7F` jumps past the bonus table (`DoLevelUp` `:15786`).

**Where the port keeps it.** `EquippedEsper` (`include/ostinato/equipped_esper.h`) keeps the byte whole; `BattleState::esperProperties` is the esper table read in place from the cartridge over all 128 numbers (`esperPropertiesFrom()`, `RomAsset::GENJU_PROP`), and with no cartridge the 27 rows and zeros past them (`compiledEsperProperties()`). A win's learning lands through `game::spellProgressPlace()` and writes through the field that holds the byte ([docs/engine/game/party.md](engine/game/party.md#where-a-wins-spell-learning-lands)). A level up through a bonus past the table hands the battle to the cartridge's battle program kept running beside it, which takes the jump as the console does (`battle::BattleSim`, `src/battle/battle_sim.h`); the oracle compares the two battle programs from the jump to where they settle. `tests/test_esper_properties.cpp`, `tests/test_spell_lists.cpp` (`EquippedEsper.AnEsperIsItsNumberAndNoneIsFF`), `tests/test_spell_learning.cpp` and `tests/oracle/test_handed_to_the_cartridge_oracle.cpp` (`HandedToTheCartridgeOracleTest.ALevelUpThroughABonusPastItsTableRunsOnTheCartridge`) pin it.

**If you want to change it.** Treating a byte of 27 or more as no esper in `EquippedEsper::isEquipped()` keeps every read inside the table.

---

## A command byte past the command table takes its targeting and flags from the bytes after it

**What happens.** A record's four command bytes can hold any byte. One with bit 7 set is a removed row, grayed. One under 128 is a command, and the battle builds its menu row from the command table, which on the cartridge holds 32 rows: a command of `$20` to `$7F` takes its targeting and its flags from the bytes after the table, so an Imp's row is grayed or not by whatever byte lies there. Choosing such a command, or a random pick landing on one, jumps past the command handlers' table.

**Where the original does it.** `InitCmdList` (`battle/battle_main.asm:13786-13793`) writes each byte to the row and, for a byte under `$80`, the targeting at `BattleCmdProp + 2 × command + 1`; a byte with bit 7 is removed, targeting 0. `UpdateCmdList` grays a row for bit 7 (`:13583-13584`) and for an Imp unless the command's flags byte, read the same way, has the Imp bit (`:13586-13597`). `ExecCmd` jumps through its table at the command (`:3113`).

**Where the port keeps it.** `BattleState::commandProperties` is the command table read in place from the cartridge over every command byte (`battleCommandPropertiesFrom()`, `RomAsset::BATTLE_CMD_PROP`), the 32 rows and zeros past them with no cartridge. `buildCommandList()` in `src/battle/party_setup.cpp` builds each row from it and keeps a removed row's byte. A command past the table run hands the battle to the cartridge's battle program kept running beside it, which takes the jump as the console does; the oracle compares the two battle programs from the jump to where they settle. `tests/test_party_setup.cpp` (`BuildCommandList.ACommandPastTheTableTakesTheTargetingThatFarOn`, `BuildCommandList.AnImpsCommandPastTheTableIsGrayedByTheFlagsThatFarOn`) and `tests/oracle/test_handed_to_the_cartridge_oracle.cpp` (`HandedToTheCartridgeOracleTest.ACommandPastItsTableRunsOnTheCartridge`) pin it.

**If you want to change it.** Treating a byte of `$20` or more as removed in `buildCommandList()` keeps every row inside the table.

---

## A random pick allows a command row past its tables

**What happens.** A party member who acts on their own — Muddled, Berserk, Zombie, Charm — picks a command from their menu rows. The pick skips a row whose byte has bit 7 and tests the rest against two four-byte masks, one bit per command; a command of `$20` or more is tested against the bytes after the masks, the twelve bytes that follow them on the cartridge. So some commands past the menu's are let through: three of the battle's own — the formation change, the spell with no caster and the AI's effect, which run as the battle runs them — and twenty bytes from 54 to 121, whose run reads the command table past its end and jumps past the command handlers' table.

**Where the original does it.** `RandCharAction` skips a row with bit 7 (`battle/battle_main.asm:692`) and tests the command with `and f:ConfusedCmdTbl,x` (`:695`) and, for Berserk, `and f:BerserkCmdTbl,x` (`:702`), the byte `command >> 3` of each table and the bit `command & 7`; the tables are four bytes each and the twelve after them follow (`:754-764`).

**Where the port keeps it.** `chooseOwnCommand()` skips the bit-7 rows and tests with `confusedPickAllows()` and `berserkPickAllows()` (`src/data/battle_tables.h`) over `BattleState::randomPickRun`, the twenty bytes read in place from the cartridge (`RomAsset::CONFUSED_CMD_TBL`), and `ownActionOf()` (`src/battle/system_commands.h`) runs the battle's own commands from the action's bytes. A pick past the handlers' table hands the battle to the cartridge's battle program kept running beside it, which takes the jump as the console does; the oracle compares the two battle programs from the jump to where they settle. `tests/test_battle_commands.cpp` (`RandomPickRun.TheTestsLetThroughWhatTheCartridgesRunHolds`), `tests/test_automatic_actions.cpp` (`OwnCommand.ARowWithBit7IsSkippedBeforeEitherTest`) and `tests/oracle/test_handed_to_the_cartridge_oracle.cpp` (`HandedToTheCartridgeOracleTest.TheRandomPickOfARowPastTheCommandTableRunsOnTheCartridge`) pin it.

**If you want to change it.** Skipping a row whose command is `$20` or more in `chooseOwnCommand()` keeps the pick to the menu's commands.

---

## A dance with the background shown past its table reads the bytes after it

**What happens.** The background shown is a byte of the battle's picture, apart from the battle's own background: each later stage of the final battle steps it to the next of the stage's backgrounds, and a battle event's background change writes any byte to it. A dance that changes the battlefield leaves the picture as it is or moves it to the dance's battlefield by a table holding one byte per background, read at the background shown. A background shown past 55 reads past that table's 56 bytes, into the table of waiting poses and the tables after it. On FF3 1.1 (U) 178 of the 200 bytes after the table keep the picture and 22 let the dance change it, Magitek's waiting pose among them. A final battle started on FINAL_BATTLE_3, FINAL_BATTLE_4 or TENTACLES shows 56, 57 or 58 at a later stage, three bytes that keep the picture.

**Where the original does it.** `CmdAnim_13` (`btlgfx/btlgfx_main.asm:27728-27738`) loads the background shown (`w7eecb8`) into the accumulator, `tax`es it with the index registers sixteen bits wide, and reads `lda f:DanceNoChangeBGTbl,x`; the accumulator's high byte is 0 there, since the dispatch reaches the animation through `asl` and `tax` of the command byte (`GfxCmd_06 :27073-27077`) and `InitCmdAnim` (`:27939-27943`) leaves it so, so the read reaches the 256 bytes from the table at `$C2/E462`. A byte of 0 lets `land_nor_chg` (`:27680-27713`) write the dance's battlefield to the background shown (`:27699`). The final battle's next stage increments the background shown (`last_scene_chg :22044`), and `EventAnimCmd_0a` (`:41874-41881`) hands `land_nor_chg` the event script's next byte with no test of its own.

**Where the port keeps it.** `danceCommand()` in `src/battle/commands.cpp` reads `danceKeepsBackground()` (`src/data/battle_gfx_tables.h`) from `BattleState::danceKeptRun` at the background shown: the 256 bytes that `ingestCartridge()` reads in place from `RomAsset::DANCE_NO_CHANGE_BG_RUN` and a battle takes as `BattleStart::danceKeptRun`. With no cartridge, `compiledDanceKeptRun()` holds the table's flags and then a byte that keeps the picture to the end. `tests/test_battle_gfx_tables.cpp` (`BattleGfxTables.TheCompiledDanceKeptRunIsTheTableThenKept`), `tests/test_commands.cpp` (`Commands.ADanceWithTheBackgroundShownPastTheTableReadsTheRun`) and `tests/test_cartridge.cpp` (`Cartridge.TheDanceKeptRunIsTheTableAndTheBytesAfterThem`) pin it, and `tests/oracle/test_battle_whole_oracle.cpp` (`BattleWholeOracleTest.ADanceWithTheBackgroundShownPastTheTableReadsTheByteAfterIt`) runs a drawn final battle with a dance at a later stage against the cartridge.

**If you want to change it.** Reading `compiledDanceKeptRun()` in `danceCommand()` in place of `BattleState::danceKeptRun` keeps the picture for every background shown past the table.

---

## A level-up bonus or a command past its table jumps into the middle of other code

**What happens.** Two places in the battle program jump through a table of routines by an index the battle's state holds, and neither checks the index against the table. A level up reads the bonus byte of the leveled record's esper and jumps through the seventeen esper bonuses; a bonus byte of 17 to 127, which nine of the esper bytes past the esper table read, lands past them. A command run jumps through the fifty-two command bodies; a command of 52 to 127 lands past them, and a party member who picks a command on their own lets twenty of them through. Either landing runs whatever code or data lies at the address the index reads, and what the battle does next depends on the bytes it finds there. Measured on the console from two battles, the first fight and a second battle at another formation: espers 66 and 77 return through the level up and the battle goes on to its close; espers 87 and 91 jump to the battle program's own entry and start the battle over, nested inside the one under way, again and again; with A pressed at every menu, at the tenth nesting the frame interrupt's pushes reach the interrupt trampolines and the console crashes; the other five espers stall through a BRK. Of the commands, nineteen or twenty return and the battle goes on; `$52` runs the battle loop again one call deeper, never returning through the command; on the second battle `$6A` falls into the battle loop at its own depth and runs on, and `$78` stalls with its stack in the register space; the rest stall through a BRK, two of them on the second battle with no interrupt taken. None resets the console. A BRK stall is the console's crash: the BRK vector points at `$FFFF`, whose byte, `$FF`, runs as a subtract over the direct page's first bytes, then an `and` and another BRK, so the direct page runs as code, and each BRK's pushes, wrapping through bank 0, lay the BRK's own frame over the direct page; the picture stays as it stood.

**Where the original does it.** `DoLevelUp` reads the bonus at `GenjuProp+10`, skips a byte with bit 7 and jumps through `GenjuBonusTbl` at twice the byte (`battle/battle_main.asm:15782-15786`), a table of seventeen (`:15842-15859`). `ExecCmd` doubles the command at `$B5` and jumps through `CmdTbl` (`:3110-3113`), a table of fifty-two (`:4157-4209`); an attack's command is taken the same way by a `jmp` (`_c21554` `:3323-3328`). `RandCharAction` lets a command through when its bit in `ConfusedCmdTbl`, and for a Berserk member `BerserkCmdTbl`, is set, reading the twelve bytes after the two four-byte tables for a command of 32 or more (`:689-703`). Both native BRK and COP vectors hold `$FFFF` (the cartridge header's reserved bytes at `$FFE4-$FFE7`).

**Where the port keeps it.** Where the port's battle reaches either jump it records it (`BattleState::handedToTheCartridge`, `src/battle/past_a_table.h`) and runs nothing more of that step. A battle that can reach one — a seat no record holds, an esper byte past the espers, or a command row past the table (`jumpsArePossible()`) — runs the cartridge's own battle program beside the port's from its first frame on a machine hosting the player's cartridge, the port's state laid into it at every loop frame wait (`cartridge::BattleRun`, `src/cartridge/battle_run.h`); at the jump `BattleSim` undoes the step and shows the cartridge's battle from there, which takes the jump as the console does and goes where the console goes: on to its close, its result what the game keeps; or stalled, the picture staying; or reset (`BattleSim::handedCourse()`, [docs/engine/battle/handed-to-the-cartridge.md](engine/battle/handed-to-the-cartridge.md)). A battle that would jump with no cartridge image throws. The landing's course turns on the cells it reads, the battle program's own and the ones the graphics program, the field and the sound program left, so a drawn battle's course need not be the console's measured one; `$78` and `$6A` are reached only by a command written at the dispatch over the second battle's start, since that battle's party, in Magitek armor, picks no command at random and no random pick of any party lets `$6A` through. `tests/test_past_a_table.cpp`, `tests/test_leveling.cpp` (`Leveling.JumpsPastTheBonusTable`, `Leveling.ApplyingABonusPastTheTableThrows`) and `tests/test_battle_sim.cpp` (`BattleSimRun.AStepThatJumpsPastATableIsUndoneAndTheRunShown`, `BattleSimRun.AHandOverWithNoImageThrows`) pin it, and `tests/oracle/test_handed_to_the_cartridge_oracle.cpp` runs every one of the nine esper landings and twenty command landings, the two the second battle's start reaches and the trampolines from the first fight's start against the cartridge, the two battle programs agreeing from the jump to where they settle.

**If you want to change it.** Treating a bonus past the table as no bonus in `reachEarnedLevels()` (`src/battle/battle_end.cpp`) and a command past the table as one that runs nothing in `CommandExecutor::execute()` (`src/battle/command_executor.cpp`), with neither recording a jump, keeps both inside their tables, and no battle is handed to the cartridge.

---

## An equipment trade with the inventory full writes the old hand's record over the first party member's weapon hand

**What happens.** In a battle's Item menu, trading the item in a hand for one from the list puts the hand's old item back on its stack, or, where the list does not hold it, into the first empty place. With every place taken and the old item not on the list, what happens next depends on which the player selected first. Hand first, the old item is dropped and the trade goes through. List item first, the old hand's record is written over the first party member's weapon hand: that member's weapon is replaced by the traded-out item, or emptied when the traded-out hand was empty. When the hand being traded is the first party member's own weapon hand, the record it just took is written over by its own old one, so the hand ends as it was and the item taken from the list is gone.

**Where the original does it.** The list-item-first routines `hand_r2item` and `hand_l2item` (`btlgfx/btlgfx_main.asm:21621-21700`, `:21706-21785`) call `CheckInventoryFull` and copy the old record to the place it found without testing its carry (`:21687-21694`, `:21772-21779`). With no empty place the search leaves X at `$0500`, and the copy lands at `$2686 + $0500`, the first party member's weapon hand record (`$2B86-$2B8A`). The hand-first routines test the carry and skip the copy (`bcs`, `:21142`, `:21215`).

**Where the port keeps it.** `tradeAHandForAListPlace()` in `src/battle/item_menu_writes.cpp` writes the old record over `state.inventory.weaponHands[0]` when the player chose the list item first and drops it when the player chose the hand first. `tests/test_item_menu_writes.cpp` (`ItemMenuWrites.ATradeListItemFirstWithTheListFullWritesOverTheFirstWeaponHand`, `ItemMenuWrites.TheFirstSlotsWeaponHandTradedWithTheListFullLosesTheListItem`, `ItemMenuWrites.ATradeHandFirstWithTheListFullDropsTheOldRecord`) pins both orders.

**If you want to change it.** Dropping the record in both orders, as the hand-first routines do, is the one-line change in `tradeAHandForAListPlace()`: remove the branch that writes `weaponHands[0]`.
