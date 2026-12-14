# The battle's layout

Where each battler stands and which way it faces. Every battler has a center, the middle of its
sprite in pixels, and an attacker turns to face its target by comparing the two centers. The
layout also says which monster slots are on each side of the field, which decides who a single-target
attack can reach in a pincer, and in a side or pincer attack the facings decide whether a blow lands
in the target's back. Battlers turn to face whoever they attack, so a facing set at the start of a
battle can change with every action.

The rules, and the line of the original each is read from, are in
[`docs/contracts/battle_commands.md`](../../contracts/battle_commands.md) § The battle layout.

## Files

| File | Holds |
|---|---|
| `src/battle/battle_layout.h` | `Facing`, `PartyLayoutRow`/`kPartyLayout`, `placeMonster()`, `placeColosseumMonster()`, `partyMemberX()`, `partyPlace()`, `partyMemberCenter()`, `layOutMonsters()`, `layOutParty()`, `changeRow()`, `walkToTheOtherRow()`, `walkTheTargetsToTheOtherRow()`, `facedTarget()`, `turnToFace()`, `turnToFaceTargets()` |
| `src/battle/battle_state.h` | `FieldSide`, `BattlerCenter`, `PartyPlace`, `Battler::side`, `Battler::center`, `Battler::partyPlace`, `Battler::backRow`, `Battler::backRowShown`, `Battler::spriteSize`, `BattleState::facingRight`, `pincerSides`, `animationTargets` |
| `src/data/generated/party_layout_data.inc` | the party's facing and lean for each battle type, generated from the cartridge's tables |
| `src/render/battle/battle_placement.h` | where the screen draws each battler, from the same arithmetic |

## Where battlers stand

A monster slot stands where its formation puts the top-left corner of its sprite, moved and
mirrored by the battle type: as placed in a front attack, mirrored about the middle of the field in
a back attack, split into a left and a right group in a pincer attack, and 48 pixels right in a side
attack. Its center is that corner plus half its sprite's size. All six slots are placed, empty ones
too: an empty slot's size is the size of the sprite last loaded into it (`Battler::spriteSize`),
which is none at a battle's start, so it stands at its formation's corner. A formation change, or
the final battle's next stage, loads the new monsters' sizes and leaves a slot it empties with the
size it had.

A party member stands on a line fanning out from a point 104 pixels above the screen, at a depth
(`PartyPlace`): the slot's line and depth for the battle type, leaning by the slot's back-row angle
when the picture shows it in the back row (`Battler::backRowShown`). On the Magitek train car each slot has its own depth; in the colosseum
the fighter stands at depth 104; a scripted battle's setup can give its cast places of their own.
`partyMemberX()` is the x the line gives at a depth, and the member's center is 8 pixels right of
and below it.

```cpp
const battle::MonsterPlacement placed =
    battle::placeMonster(BattleType::Pincer, formation.positionX(slot), formation.positionY(slot), size);
placed.side;       // FieldSide::Left or Right
placed.facing;     // Facing::Right on the left, Facing::Left on the right
placed.center();   // the middle of its sprite, in pixels across
placed.centerY();  // and down

const battle::PartyPlace place = battle::partyPlace(BattleType::Front, 0, /*backRow=*/false,
                                                    /*magitekTrain=*/false, /*colosseum=*/false);
battle::partyMemberCenter(place);   // {203, 76}
```

Every battler also stands in a part of the field, `FieldSide::Left`, `Center` or `Right`. It is
what a hit in the back reads in a side attack:

| Battle type | Monsters | Party |
|---|---|---|
| Front | left | right |
| Back | right | left |
| Pincer | left or right, by where each slot stands | center |
| Side | center | slots 0 and 1 right, slots 2 and 3 left |

## The two sides

`BattleState::pincerSides` are the monster slots on each side of the field, all six counted
whether or not a monster is in them: every slot on the first side in a front attack, every slot on
the second in a back or side attack, and in a pincer attack each slot on the side it stands on.
In a pincer attack a party member's single-target attack whose monster targets reach both sides
keeps one side's, and a monster's keeps the monsters on its own side
(`src/battle/targeting.cpp`). The run check reads the two sides masked by the monsters standing.

`BattleState::facingRight` holds who faces right; anyone not in it faces left.

## Laying out a battle

`startBattle()` lays the battle out after the battle type is chosen; a formation change and the
final battle's next stage lay out the new monsters and keep the party as it was. To lay out a
battle built by hand:

```cpp
BattleState state = ...;                      // formation, battle type and battlers loaded
layOutMonsters(state, content.monsterSprites);
layOutParty(state);
state.at(BattlerSlot::monster(0)).center;     // the middle of its sprite
state.facingRight.has(BattlerSlot::character(0));
```

`layOutMonsters()` needs the monsters' sprite sizes (`MonsterSprites`, read from the cartridge): every center depends on them, whether a monster in a pincer joins the right group depends on how far its sprite reaches, and in a side attack which half of the field its middle is in decides its facing. `layOutParty()` reads the scene the state keeps ([start.md](start.md#the-scene)): a slot the setup's cast gives a place (`state.castPlaces`) stands on it, whatever its row, and every other slot on its own line in the row the picture shows it in (`Battler::backRowShown`) — the Magitek train's line when the background shown (`state.backgroundShown`) is the train. A seat no record holds is given no cast place, so it stands on its slot's own line. Run `showTheParty()` first on a state built by hand.

A party member has two rows. The battle's (`Battler::backRow`) is the one attacks read; the picture's (`Battler::backRowShown`) is the one the member is shown and placed in. The start, and each later final-battle stage, sets the picture's row to the battle's once the battle type has changed the rows. From then on each changes on its own:

```cpp
changeRow(state, member);                     // the battle's row; nothing moves
walkToTheOtherRow(state, member);             // the picture's row; the line and center move
walkTheTargetsToTheOtherRow(state, params);   // every party member params aims at, as R. Polarity's walk
```

`walkToTheOtherRow()` moves a party member along its line by its back-row angle, toward the row it walks to, and its center with it; a monster slot is left as it is. The Row command calls both `changeRow()` and `walkToTheOtherRow()` for its user. R. Polarity calls `changeRow()` for each target it hits, and its animation walks every party member it was aimed at, hit or not, unless the attack bounced off it or it was shown blocking with a shield: `resolveAttack()` calls `walkTheTargetsToTheOtherRow()` with the attack's parameters once its hit check has run. A party member R. Polarity is aimed at is always hit, so in play the two rows agree.

## Turning to face a target

An animation aimed at a target list turns its attacker toward one battler (`facedTarget()`): the
lowest monster bit when the monsters' byte has one, else the lowest party bit. A party member turns
only to face a monster, a monster only to face a party member.

- A party member compares its center x with the monster's. Facing right, it turns left when its own
  is at or past the monster's; facing left, it turns right when the monster's is at or past its own.
- A monster compares its center x with the party member's the same way, by the way its sprite is
  drawn: mirrored when it faces left, and mirrored once more while Control or Confuse flips it.
- Equal centers turn the attacker whichever way it faces.

```cpp
turnToFace(state, BattlerSlot::character(1), BattlerSet::of(BattlerSlot::monster(1)));
```

The battle loop does this for you: `turnToFaceTargets()` runs over each action's script as it is
handed to the presentation, in the order the script plays. It also remembers whom the last
animation was aimed at (`BattleState::animationTargets`).

```cpp
turnToFaceTargets(state, script);   // every ReadyStance and AttackAnimation in it
```

## Gotchas

- **Some animations turn no one.** Mimic, Row, Def and the roulette cursor neither turn their
  attacker nor change `animationTargets`.
- **After the party runs, no party member turns** for the rest of that script. Monsters still do.
- **A Jump lands facing the last animation's targets**, not its own: whatever `animationTargets`
  holds when its landing plays.
- **A Jump's ready stance faces the top action slot's targets**, whatever action holds or last held
  it (`BattleState::topActionSlot`, [`docs/Bugs.md`](../../Bugs.md)). Those targets can name an
  empty monster slot, and the stance then compares against where that slot stands.
- **An empty slot has a place.** A stance aimed at a slot with no monster turns the attacker by the
  slot's center, and the empty slots count in `pincerSides`.
- **A number past the table is read as the original reads it.** A party member aimed at monster bit
  6 or 7 compares monster 0's or monster 1's center y in place of a center x, and a monster aimed at
  party bit 4-7 faces the member at that bit less four. No script in the game aims a word like that.
- **The x a party member compares is nine bits wide**, and the x of a line leaning left is
  complemented before and after the scaling rather than negated, as in the original.
- **A state built by hand sets both rows.** `layOutParty()` places a member by `backRowShown`, and the damage reads
  `backRow`; setting one leaves the other where it was.
- **Facings matter to the battle only in side and pincer attacks.** In a front or back attack they
  are what the player sees and nothing more; `hitInTheBack()` reads them only in the other two.
- **A pincer opens unrunnable.** The run check at a battle's start sees every monster on both
  sides, so even a pincer with all its monsters on one side cannot be run from until the check runs
  again ([`docs/Bugs.md`](../../Bugs.md)).
- **A party member that has stepped forward is compared where it stands.** `Battler::center` is
  the battler's standing place, not where an attack animation has walked it to. In two side-attack
  formations (Cephaler ×3, Orog + Power Demon ×2) the step carries party member 0 past a monster;
  the original, comparing where the step put it, turns it around there, and the port does not.

## Where to change

| To change | Edit |
|---|---|
| The party's facings or lines by battle type | regenerate `party_layout_data.inc` (`tools/asm_parser/parse_battle_layout.py`) |
| Where the monsters stand in each battle type | `placeMonster()` and its constants in `src/battle/battle_layout.h` |
| Where the party stands | `partyPlace()`, `partyMemberX()` and `partyMemberCenter()` in `src/battle/battle_layout.cpp` |
| How a member changes row | `changeRow()`, `walkToTheOtherRow()` and `walkTheTargetsToTheOtherRow()` in `src/battle/battle_layout.cpp`; the attack whose animation walks, `animationWalksTheTargetsToTheOtherRow()` ([attack-animations.md](../data-layer/attack-animations.md)) |
| The two sides | `layOutMonsters()` in `src/battle/battle_layout.cpp` |
| Which animations turn their attacker | `turnToFaceTargets()` in `src/battle/battle_layout.cpp` |
| Who an attacker faces | `facedTarget()` and `turnToFace()` in `src/battle/battle_layout.cpp` |
| When a blow lands in the back | `hitInTheBack()` in `src/battle/attack.cpp` |
