// Where each battler stands on the screen, and the order they are drawn in.
//
// Every battler stands where the battle's layout stands it (battle/battle_layout.h): a monster where
// its formation puts it, moved and mirrored by the battle type, a colosseum monster centered, a party
// member on the line its slot, its row and the battle type give it. Battlers are drawn from the one
// whose feet are highest on the screen to the one whose feet are lowest, so a battler standing lower is
// in front.
//
//     const MonsterStanding monster = monsterStanding(type, formation.positionX(slot),
//                                                     formation.positionY(slot), size, overlap);
//     const PartyStanding member = partyMemberStanding(type, slot, backRow, actsAsEnemy, train, false);
//     for (BattlerSlot slot : battlerDrawOrder(bottomEdges)) { ... }   // back to front
//
// Nothing here draws: the results are pixels and flags for the components to take.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "battle/battle_layout.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "data/monster_sprites.h"
#include "ostinato/monster_vertical_alignment.h"

namespace ostinato::render {

// --- monsters ----------------------------------------------------------------------------------

// A monster's sprite is a grid of 8-pixel tiles.
inline constexpr int kMonsterTilePx = battle::kMonsterTilePx;

// A monster's feet, for the draw order: its bottom edge less one tile, plus its own overlap shift.
inline constexpr int kMonsterBottomEdgeRaisePx = 8;

// Where a monster stands: the top-left corner of its sprite, its size in tiles, whether its art is
// mirrored (unmirrored art faces right), and where its feet are for the draw order.
struct MonsterStanding {
    int x = 0;
    int y = 0;
    MonsterSpriteSize size;
    bool mirrored = false;
    int bottomEdge = 0;

    constexpr bool operator==(const MonsterStanding&) const = default;
};

// A monster its formation puts at (formationX, formationY), standing `size` tiles, in battle type
// `type`. `overlap` is the monster's own draw-order shift (data/attack_animations.h, monsterOverlap).
MonsterStanding monsterStanding(battle::BattleType type, int formationX, int formationY,
                                MonsterSpriteSize size, std::uint8_t overlap);

// The colosseum's one monster stands centered: battle::placeColosseumMonster places it.
MonsterStanding colosseumMonsterStanding(MonsterSpriteSize size, MonsterVerticalAlignment alignment,
                                         std::uint8_t overlap);

// --- the party ---------------------------------------------------------------------------------

// The party stands along lines that fan out from a point above the screen (battle::partyPlace,
// battle::partyMemberX). A party member's frame is drawn with its top kCharacterFrameRaisePx above
// its y, and its feet are kCharacterBottomEdgePx below its y.
inline constexpr int kCharacterFrameRaisePx = 8;
inline constexpr int kCharacterBottomEdgePx = 16;

// The colosseum's fighter stands at this y.
inline constexpr int kColosseumFighterY = battle::kColosseumFighterY;

// The x at the middle of the screen a party member on the line straight down stands at.
inline constexpr int kPartyCenterXPx = battle::kPartyCenterXPx;

// Where a party member stands: the point its frame is placed by (the frame's top is
// kCharacterFrameRaisePx above it), whether its art is mirrored (unmirrored art faces left), and
// where its feet are for the draw order.
struct PartyStanding {
    int x = 0;
    int y = 0;
    bool mirrored = false;
    int bottomEdge = 0;

    constexpr bool operator==(const PartyStanding&) const = default;
};

// Party slot `slot` in battle type `type`, on the line battle::partyPlace gives it; a member fighting
// against the party faces the other way.
PartyStanding partyMemberStanding(battle::BattleType type, std::size_t slot, bool backRow,
                                  bool actsAsEnemy, bool magitekTrain, bool colosseum);

// --- the draw order ----------------------------------------------------------------------------

// The battlers to draw, back to front: the one whose feet are highest first. Two with their feet
// level keep slot order, the earlier slot in front. A slot with no bottom edge is not drawn.
std::vector<battle::BattlerSlot> battlerDrawOrder(
    const std::array<std::optional<int>, battle::kBattlerSlots>& bottomEdges);

}  // namespace ostinato::render
