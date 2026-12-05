#include "battle/battle_layout.h"

#include <bit>
#include <variant>

#include "data/battle_gfx_tables.h"
#include "data/char_ai.h"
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

// A setup's cast entry with this x gives its member no place of its own.
constexpr std::uint8_t kNoCastPlace = 0xFF;

// The scripted battle's cast member standing in `member`, and the place its setup gives it: by slot
// when the setup hides the party, else the first cast entry naming the member's character. None
// when the setup gives the member no place.
std::optional<PartyPlace> castPlace(const BattleState& state, int member, CharAiId scriptedSetup) {
    const CharAiSetup& setup = charAiSetup(scriptedSetup);
    const auto placeOf = [](const CharAiSlot& cast) -> std::optional<PartyPlace> {
        if (cast.x == kNoCastPlace) {
            return std::nullopt;
        }
        return PartyPlace{.angle = 2 * cast.x + kCastAngleBase, .y = 2 * cast.y};
    };
    if (setup.flags.hidesPartyCharacters()) {
        return placeOf(setup.slots[static_cast<std::size_t>(member)]);
    }
    const std::optional<CharacterPropId>& actor = state.at(BattlerSlot::character(member)).actor;
    if (!actor) {
        return std::nullopt;
    }
    for (const CharAiSlot& cast : setup.slots) {
        if (!cast.isEmpty() && cast.character.characterProperties() == *actor) {
            return placeOf(cast);
        }
    }
    return std::nullopt;
}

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

void layOutParty(BattleState& state, std::optional<CharAiId> scriptedSetup) {
    const PartyLayoutRow& row = partyLayout(state.battleType);
    const bool magitekTrain = state.background == BattleBackgroundId::MAGITEK_TRAIN;
    for (int position = 0; position < kPartySlots; ++position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        Battler& battler = state.at(slot);
        const auto at = static_cast<std::size_t>(position);
        battler.partyPlace = partyPlace(state.battleType, at, battler.backRow, magitekTrain, state.colosseum);
        if (scriptedSetup) {
            if (const std::optional<PartyPlace> cast = castPlace(state, position, *scriptedSetup)) {
                battler.partyPlace = *cast;
            }
        }
        battler.center = partyMemberCenter(battler.partyPlace);
        const PartyLayoutSlot& place = row.slots[at];
        battler.side = sideOfSlope(place.slope);
        face(state, slot, battler.actsAsEnemy ? opposite(place.facing) : place.facing);
    }
}

void changeRow(BattleState& state, BattlerSlot member) {
    Battler& battler = state.at(member);
    if (member.isMonster()) {
        battler.backRow = !battler.backRow;  // a monster's row moves nothing on the screen
        return;
    }
    const PartySlotPlacement& place =
        partyPlacement(static_cast<std::size_t>(state.battleType))[static_cast<std::size_t>(member.position())];
    battler.backRow = !battler.backRow;
    battler.partyPlace.angle += battler.backRow ? place.backRowAngle : -place.backRowAngle;
    battler.center = partyMemberCenter(battler.partyPlace);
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
            if (shown == BattleCommandId::JUMP) {
                turn(params.attacker, state.animationTargets);
                continue;
            }
        }
        state.animationTargets = params.targets;
        turn(params.attacker, params.targets);
    }
}

}  // namespace ostinato::battle
