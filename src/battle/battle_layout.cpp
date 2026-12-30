#include "battle/battle_layout.h"

#include <bit>
#include <cstddef>
#include <optional>
#include <variant>

#include "data/battle_gfx_tables.h"
#include "data/formations.h"
#include "data/monster_align.h"

namespace ostinato::battle {

namespace {

void face(BattleState& state, BattlerSlot slot, Facing facing) {
    if (facing == Facing::Right) {
        state.facingRight.add(slot);
    } else {
        state.facingRight.remove(slot);
    }
}

constexpr Facing opposite(Facing facing) {
    return facing == Facing::Right ? Facing::Left : Facing::Right;
}

// The animations that show nothing an attacker could turn for.
bool turnsNoOne(BattleCommandId command) {
    return command == BattleCommandId::MIMIC || command == BattleCommandId::ROW ||
           command == BattleCommandId::DEF;
}

// The original holds the x it compares in nine bits when a party member turns.
constexpr int kTurnCompareMask = 0x1FF;

// A monster number past the six reads into the table that follows the monsters' center x: their
// center y, from monster 0.
constexpr int kMonsterCenterYReadFrom = kMonsterSlots;

// A party number past the four is read as the member that number less four names.
constexpr int kPartyNumberMask = kPartySlots - 1;

}  // namespace

MonsterPlacement placeColosseumMonster(const MonsterPlacement& formationPlace, MonsterSpriteSize size,
                                       MonsterVerticalAlignment alignment) {
    MonsterPlacement placed = formationPlace;
    placed.width = size.width * kMonsterTilePx;
    placed.height = size.height * kMonsterTilePx;
    placed.left = (kColosseumFieldWidthPx - placed.width) / 2 + kColosseumLeftMarginPx;
    placed.top = alignment == MonsterVerticalAlignment::CEILING
                     ? 0
                     : kColosseumGroundPx - placed.height + colosseumAlignOffset(alignment);
    return placed;
}

int partyMemberX(int angle, int y) {
    // The original keeps the angle in nine bits, the distance in eight, and the scaled lean in
    // sixteen, complementing a leftward lean on both sides of the scaling.
    const int lean = (angle & 0x1FF) - kAngleStraightDown;
    const int distance = (y + kPartyApexAboveScreenPx) & 0xFF;
    if (lean >= 0) {
        return kPartyCenterXPx + ((lean * distance) >> 8);
    }
    const int scaled = ((~lean & 0xFFFF) * distance) >> 8;
    return kPartyCenterXPx + static_cast<std::int16_t>(~scaled);
}

PartyPlace partyPlace(BattleType type, std::size_t slot, bool backRow, bool magitekTrain, bool colosseum) {
    const PartySlotPlacement& place = partyPlacement(static_cast<std::size_t>(type))[slot];
    int y = magitekTrain ? magitekTrainPartyY(slot) : place.y;
    if (colosseum && slot == 0) {
        y = kColosseumFighterY;
    }
    return PartyPlace{.angle = place.angle + (backRow ? place.backRowAngle : 0), .y = y};
}

BattlerCenter partyMemberCenter(PartyPlace place) {
    return BattlerCenter{.x = partyMemberX(place.angle, place.y) + kPartyCenterOffsetPx,
                         .y = place.y + kPartyCenterOffsetPx};
}

void layOutMonsters(BattleState& state, const MonsterSprites& sprites) {
    const Formation& formation = getFormation(state.formation);
    state.pincerSides = {};
    for (int position = 0; position < kMonsterSlots; ++position) {
        const BattlerSlot slot = BattlerSlot::monster(position);
        Battler& battler = state.at(slot);
        const auto at = static_cast<std::size_t>(position);
        if (battler.monster) {
            const std::optional<MonsterSpriteSize> box = monsterSpriteBox(formation.vramMap(), at);
            battler.spriteSize = box ? sprites.size(*battler.monster, *box) : MonsterSpriteSize{};
        }
        MonsterPlacement placed =
            placeMonster(state.battleType, formation.positionX(at), formation.positionY(at), battler.spriteSize);
        if (state.colosseum && battler.monster) {
            placed = placeColosseumMonster(placed, battler.spriteSize, getMonsterAlignment(*battler.monster));
        }
        battler.side = placed.side;
        battler.center = BattlerCenter{.x = placed.center(), .y = placed.centerY()};
        face(state, slot, placed.facing);
        // A front attack puts every slot on the first side and a back or side attack every slot on the
        // second; a pincer attack puts each slot on the side it stands on.
        const bool firstSide = state.battleType == BattleType::Front ||
                               (state.battleType == BattleType::Pincer && placed.side == FieldSide::Left);
        state.pincerSides[firstSide ? 0 : 1].bits |= static_cast<std::uint8_t>(1u << position);
    }
}

void layOutParty(BattleState& state) {
    const PartyLayoutRow& row = partyLayout(state.battleType);
    // The train's places go by the background the scene shows (InitCharGfxMain btlgfx_main.asm:8205-8208).
    const bool magitekTrain = state.backgroundShown == BattleBackgroundId::MAGITEK_TRAIN;
    for (int position = 0; position < kPartySlots; ++position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        Battler& battler = state.at(slot);
        const auto at = static_cast<std::size_t>(position);
        battler.partyPlace = state.castPlaces[at].value_or(
            partyPlace(state.battleType, at, battler.backRowShown, magitekTrain, state.colosseum));
        battler.center = partyMemberCenter(battler.partyPlace);
        const PartyLayoutSlot& place = row.slots[at];
        battler.side = sideOfSlope(place.slope);
        face(state, slot, battler.actsAsEnemy ? opposite(place.facing) : place.facing);
    }
}

void changeRow(BattleState& state, BattlerSlot member) {
    Battler& battler = state.at(member);
    battler.backRow = !battler.backRow;
}

void walkToTheOtherRow(BattleState& state, BattlerSlot member) {
    if (member.isMonster()) {
        return;
    }
    Battler& battler = state.at(member);
    const PartySlotPlacement& place =
        partyPlacement(static_cast<std::size_t>(state.battleType))[static_cast<std::size_t>(member.position())];
    battler.backRowShown = !battler.backRowShown;
    battler.partyPlace.angle += battler.backRowShown ? place.backRowAngle : -place.backRowAngle;
    battler.center = partyMemberCenter(battler.partyPlace);
}

void walkTheTargetsToTheOtherRow(BattleState& state, const AttackAnimationParams& params) {
    for (int position = 0; position < kPartySlots; ++position) {
        const BattlerSlot member = BattlerSlot::character(position);
        if (params.targets.has(member) && !params.reflectedOff.has(member) &&
            params.blocks[static_cast<std::size_t>(position)] != BlockShown::Shield) {
            walkToTheOtherRow(state, member);
        }
    }
}

std::optional<FacedTarget> facedTarget(BattlerSet targets) {
    if (targets.monsters.bits != 0) {
        return FacedTarget{.monster = true, .number = std::countr_zero(targets.monsters.bits)};
    }
    if (targets.characters.bits != 0) {
        return FacedTarget{.monster = false, .number = std::countr_zero(targets.characters.bits)};
    }
    return std::nullopt;
}

void turnToFace(BattleState& state, BattlerSlot attacker, BattlerSet targets) {
    const std::optional<FacedTarget> target = facedTarget(targets);
    if (!target || attacker.isCharacter() != target->monster) {
        return;
    }
    const int own = state.at(attacker).center.x;
    if (attacker.isCharacter()) {
        const int theirs =
            target->number < kMonsterCenterYReadFrom
                ? state.at(BattlerSlot::monster(target->number)).center.x
                : state.at(BattlerSlot::monster(target->number - kMonsterCenterYReadFrom)).center.y;
        const int mine = own & kTurnCompareMask;
        const int aimedAt = theirs & kTurnCompareMask;
        if (state.facingRight.has(attacker)) {
            if (mine >= aimedAt) {
                face(state, attacker, Facing::Left);
            }
        } else if (aimedAt >= mine) {
            face(state, attacker, Facing::Right);
        }
        return;
    }
    // A monster's sprite is drawn mirrored when it faces left, and mirrored once more while it is
    // flipped by Control or Confuse; the comparison goes by the way it is drawn.
    const int member = state.at(BattlerSlot::character(target->number & kPartyNumberMask)).center.x;
    const bool drawnMirrored = !state.facingRight.has(attacker) != state.flippedByControl.has(attacker);
    if (drawnMirrored ? member >= own : own >= member) {
        face(state, attacker, state.facingRight.has(attacker) ? Facing::Left : Facing::Right);
    }
}

void turnToFaceTargets(BattleState& state, std::span<const BattleScriptCommand> script) {
    bool partyRanAway = false;
    const auto turn = [&](BattlerSlot attacker, BattlerSet targets) {
        if (partyRanAway && attacker.isCharacter()) {
            return;
        }
        turnToFace(state, attacker, targets);
    };

    for (const BattleScriptCommand& command : script) {
        if (const auto* stance = std::get_if<ReadyStance>(&command)) {
            state.animationTargets = stance->targets;
            turn(stance->actor, stance->targets);
            continue;
        }
        const auto* animation = std::get_if<AttackAnimation>(&command);
        if (animation == nullptr) {
            continue;
        }
        const AttackAnimationParams& params = animation->params;
        if (const auto* special = std::get_if<SpecialAnimation>(&animation->what)) {
            if (*special == SpecialAnimation::RouletteCursor) {
                continue;
            }
            if (*special == SpecialAnimation::PartyRunsAway) {
                partyRanAway = true;
            }
        } else {
            const BattleCommandId shown = std::get<BattleCommandId>(animation->what);
            if (turnsNoOne(shown)) {
                continue;
            }
            // A Jump's landing turns twice: CmdAnim_16 (G:27540) runs the turn before anything sets the animation's
            // targets, so the jumper turns by the word the last animation left — the stance's, when nothing played
            // between — and then its animation (set_caster_animation G:27306-27318, SetAnimTargets) takes the Jump's
            // own targets and turns the jumper by them.
            if (shown == BattleCommandId::JUMP) {
                turn(params.attacker, state.animationTargets);
            }
        }
        state.animationTargets = params.targets;
        turn(params.attacker, params.targets);
    }
}

}  // namespace ostinato::battle
