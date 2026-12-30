// The battle's layout: where each battler stands, which way it faces, and how attackers turn to
// face their targets.
//
// A battle is laid out when it starts. Each monster stands where its formation puts it, moved and
// mirrored by the battle type: on the left in a front attack, on the right in a back attack, split
// into a left and a right group in a pincer attack, and in the middle of the party in a side
// attack. The party stands opposite, between the two groups of a pincer, or split to both edges in
// a side attack, each member on a line that fans out from a point above the screen. Facings start
// toward the other side.
//
//     layOutMonsters(state, content.monsterSprites);   // every monster's place, center and facing
//     layOutParty(state);                              // every party member's place, center and facing
//     ...
//     turnToFaceTargets(state, script);                // as each action's script is handed out
//
// An attacker turns by comparing its center with its target's (Battler::center). Facings matter to
// the battle itself in a side or pincer attack, where an attacker hits a target in the back when
// both face the same way (battle/attack.h, hitInTheBack). The monster slots on each side of the field
// are BattleState::pincerSides. The screen draws every battler where these functions stand it
// (render/battle/battle_placement.h).
//
// The rules, and the line in the original each comes from, are in docs/contracts/battle_commands.md.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "data/monster_sprites.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/monster_vertical_alignment.h"

namespace ostinato::battle {

// Which way a battler faces.
enum class Facing : std::uint8_t {
    Left = 0,
    Right = 1,
};

// --- the party's places ------------------------------------------------------------------------

// One party member's place in a battle type: the way it faces when the battle starts, and how far
// its place leans from the middle of the field — above zero right of the middle, below zero left
// of it, zero on it.
struct PartyLayoutSlot {
    Facing facing;
    std::int16_t slope;
};

// The party's places in one battle type, party slot by party slot.
struct PartyLayoutRow {
    BattleType battleType;
    std::array<PartyLayoutSlot, kPartySlots> slots;
};

inline constexpr std::array<PartyLayoutRow, 4> kPartyLayout = {{
#include "data/generated/party_layout_data.inc"
}};

static_assert([] {
    for (std::size_t i = 0; i < kPartyLayout.size(); ++i) {
        if (static_cast<std::size_t>(kPartyLayout[i].battleType) != i) {
            return false;
        }
    }
    return true;
}(), "kPartyLayout rows must be in battle-type order");

// The party's places in battle type `type`.
constexpr const PartyLayoutRow& partyLayout(BattleType type) {
    return kPartyLayout[static_cast<std::size_t>(type)];
}

// The part of the field a party member whose place leans by `slope` stands in.
constexpr FieldSide sideOfSlope(int slope) {
    return slope > 0 ? FieldSide::Right : slope < 0 ? FieldSide::Left : FieldSide::Center;
}

// --- the monsters' places ----------------------------------------------------------------------

// Where a monster stands: the top-left corner of its sprite and its size, in pixels, the part of
// the field that puts it in, and the way it faces.
struct MonsterPlacement {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    FieldSide side = FieldSide::Left;
    Facing facing = Facing::Right;

    constexpr int center() const { return left + width / 2; }
    constexpr int centerY() const { return top + height / 2; }
};

// A monster's sprite is laid out on a grid of 8-pixel tiles.
inline constexpr int kMonsterTilePx = 8;

// In a pincer attack a monster whose sprite reaches this far across, or further, stands with the
// right group; the right group is mirrored about kPincerRightMirrorPx and faces left.
inline constexpr int kPincerRightGroupEdgePx = 104;
inline constexpr int kPincerRightMirrorPx = 160;

// In a back attack every monster is mirrored about the middle of the field and faces left. The
// original holds the mirrored x in eight bits, so a slot with no monster at x 0 stays at 0.
inline constexpr int kBackAttackMirrorPx = 128;
inline constexpr int kMonsterXMask = 0xFF;

// In a side attack every monster moves this far right, and one whose middle is left of
// kFieldMiddlePx faces left.
inline constexpr int kSideAttackShiftPx = 48;
inline constexpr int kFieldMiddlePx = 128;

// Where a monster `size` tiles big stands in battle type `type`, when its formation puts the top-left
// corner of its sprite at (formationX, formationY) (Formation::positionX(), positionY()). The battle
// type moves it across the field; it stands at the same height in every one.
constexpr MonsterPlacement placeMonster(BattleType type, int formationX, int formationY, MonsterSpriteSize size) {
    const int width = size.width * kMonsterTilePx;
    const int height = size.height * kMonsterTilePx;
    const int right = formationX + width;
    MonsterPlacement placed{.left = formationX, .top = formationY, .width = width, .height = height,
                            .side = FieldSide::Left, .facing = Facing::Right};
    switch (type) {
    case BattleType::Front:
        break;
    case BattleType::Back:
        placed.left = (2 * kBackAttackMirrorPx - right) & kMonsterXMask;
        placed.side = FieldSide::Right;
        placed.facing = Facing::Left;
        break;
    case BattleType::Pincer:
        if (right >= kPincerRightGroupEdgePx) {
            placed.left = 2 * kPincerRightMirrorPx - right;
            placed.side = FieldSide::Right;
            placed.facing = Facing::Left;
        }
        break;
    case BattleType::Side:
        placed.left = formationX + kSideAttackShiftPx;
        placed.side = FieldSide::Center;
        placed.facing = placed.center() >= kFieldMiddlePx ? Facing::Right : Facing::Left;
        break;
    }
    return placed;
}

// The colosseum's one monster stands centered: its feet on the ground line, raised or lowered by
// its alignment, and its sprite centered across the field with a margin on the left. A ceiling
// monster hangs from the top of the screen.
inline constexpr int kColosseumGroundPx = 128;
inline constexpr int kColosseumFieldWidthPx = 128;
inline constexpr int kColosseumLeftMarginPx = 24;

// Where the colosseum's monster `size` tiles big stands, aligned by `alignment`
// (getMonsterAlignment()). Its side and facing are `formationPlace`'s, the place its formation gives
// it in the battle's type.
MonsterPlacement placeColosseumMonster(const MonsterPlacement& formationPlace, MonsterSpriteSize size,
                                       MonsterVerticalAlignment alignment);

// --- the party's lines -------------------------------------------------------------------------

// The party stands along lines from a point kPartyApexAboveScreenPx above the top of the screen at
// x = kPartyCenterXPx. A place's angle says which line: kAngleStraightDown points straight down, and
// each 128 either side is 45 degrees.
inline constexpr int kPartyApexAboveScreenPx = 104;
inline constexpr int kPartyCenterXPx = 120;
inline constexpr int kAngleStraightDown = 256;

// A scripted battle's setup (data/char_ai.h) stands its cast at x and y it gives in half-pixels; the
// line's angle is twice the x past kCastAngleBase (BattleState::castPlaces).
inline constexpr int kCastAngleBase = 128;

// The middle of a party member's sprite is kPartyCenterOffsetPx right of and below the x and depth
// its line gives it.
inline constexpr int kPartyCenterOffsetPx = 8;

// The colosseum's fighter stands at this depth.
inline constexpr int kColosseumFighterY = 104;

// The x a party member standing at depth `y` on the line at `angle` has. Exact to the original's
// arithmetic: the angle's lean from straight down, scaled by the distance from the apex and taken
// to whole pixels, is added to the center; a lean to the left is complemented before and after
// the scaling rather than negated.
int partyMemberX(int angle, int y);

// The line party slot `slot` stands on in battle type `type`. A back-row member's line leans by
// its slot's back-row angle; on the Magitek train's background every slot stands at its own depth;
// in the colosseum slot 0 stands at kColosseumFighterY.
PartyPlace partyPlace(BattleType type, std::size_t slot, bool backRow, bool magitekTrain, bool colosseum);

// The middle of a party member standing on `place`.
BattlerCenter partyMemberCenter(PartyPlace place);

// --- laying the battle out ---------------------------------------------------------------------

// Place all six monster slots: each one's side, center and facing from where the formation puts it
// and how big the sprite loaded into it is (`sprites`, kept in Battler::spriteSize), and the slots on
// each side of the field (BattleState::pincerSides). A slot with no monster is placed the same way
// with the size it last had, none if no monster was ever loaded into it. In the colosseum the one
// monster stands centered. Runs when the battle starts and when its formation changes; the party is
// left as it is.
void layOutMonsters(BattleState& state, const MonsterSprites& sprites);

// Place every party member, all four slots whether or not anyone stands in them: its line, center
// and side, and the way it faces as the battle starts. A party member fighting against the party
// faces the other way. The places come from the scene showTheParty() keeps (battle/party_setup.h): a
// slot the setup's cast gives a place (BattleState::castPlaces) stands on it, whatever its row; every
// other slot stands on its own line in the row the picture shows it in (Battler::backRowShown), the
// Magitek train's line when the background the scene shows is the train
// (BattleState::backgroundShown). A seat no record holds is given no cast place.
void layOutParty(BattleState& state);

// Battler `member` changes row in the battle (Battler::backRow), a party member or a monster alike:
// the Row command and R. Polarity on each target it hits. Nothing moves; the picture changes when
// the walk plays (walkToTheOtherRow()).
void changeRow(BattleState& state, BattlerSlot member);

// Party member `member` walks to the other row in the picture (Battler::backRowShown): its line leans
// by its slot's back-row angle toward the row it moves to, and its center moves with it. The Row
// command's walk and R. Polarity's walk. A monster slot is left as it is.
void walkToTheOtherRow(BattleState& state, BattlerSlot member);

// R. Polarity's walk: every party member the attack was aimed at walks to the other row, unless the
// attack bounced off it or it was shown blocking with a shield, whether the attack hit it or not.
// `params` are the attack's once its hit check has run.
void walkTheTargetsToTheOtherRow(BattleState& state, const AttackAnimationParams& params);

// --- turning to face a target ------------------------------------------------------------------

// The battler an animation aimed at a target list turns its attacker to face: the lowest monster
// bit when the monsters' byte has one, else the lowest party bit. `number` is the bit, 0-7, so a
// number past the six monsters or the four party members names no battler.
struct FacedTarget {
    bool monster = false;
    int number = 0;

    friend constexpr bool operator==(const FacedTarget&, const FacedTarget&) = default;
};

// The target an animation aimed at `targets` faces, or none when both bytes are zero.
std::optional<FacedTarget> facedTarget(BattlerSet targets);

// Turn `attacker` to face the target of an animation aimed at `targets`, comparing the two centers.
// A party member turns only to face a monster: facing right, it turns left when its own center x is
// at or past the target's; facing left, it turns right when the target's is at or past its own. A
// monster turns only to face a party member, the same way by the way its sprite is drawn (its facing,
// mirrored once more while it is flipped by Control or Confuse). The comparison reads past the
// tables as the original does: a monster number 6 or 7 reads monster 0's or 1's center y in place of
// a center x, and a party number 4-7 names the member at that number less four. With no target, or
// the wrong kind, nothing changes.
void turnToFace(BattleState& state, BattlerSlot attacker, BattlerSet targets);

// Turn every attacker `script` shows to face its target, in the order the script plays, and
// remember the targets of the last animation shown. Called as each script is handed to the
// presentation.
//
// Every animation turns its attacker except Mimic's, Row's and Def's, which show nothing of the
// kind, and the roulette cursor. A party running away turns no party member for the rest of the
// script. A Jump's landing turns the jumper toward the targets of the last animation shown before
// it, not its own.
void turnToFaceTargets(BattleState& state, std::span<const BattleScriptCommand> script);

}  // namespace ostinato::battle
