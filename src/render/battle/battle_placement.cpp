#include "render/battle/battle_placement.h"

#include <algorithm>
#include <cstdint>

#include "data/battle_gfx_tables.h"

namespace ostinato::render {

MonsterStanding monsterStanding(battle::BattleType type, int formationX, int formationY,
                                MonsterSpriteSize size, std::uint8_t overlap) {
    const battle::MonsterPlacement placed = battle::placeMonster(type, formationX, formationY, size);
    return MonsterStanding{
        .x = placed.left,
        .y = placed.top,
        .size = size,
        .mirrored = placed.facing == battle::Facing::Left,
        .bottomEdge = placed.top + placed.height - kMonsterBottomEdgeRaisePx + overlap,
    };
}

MonsterStanding colosseumMonsterStanding(MonsterSpriteSize size, MonsterVerticalAlignment alignment,
                                         std::uint8_t overlap) {
    const battle::MonsterPlacement placed = battle::placeColosseumMonster({}, size, alignment);
    return MonsterStanding{
        .x = placed.left,
        .y = placed.top,
        .size = size,
        .mirrored = false,
        .bottomEdge = placed.top + placed.height - kMonsterBottomEdgeRaisePx + overlap,
    };
}

PartyStanding partyMemberStanding(battle::BattleType type, std::size_t slot, bool backRow,
                                  bool actsAsEnemy, bool magitekTrain, bool colosseum) {
    const battle::PartyPlace place = battle::partyPlace(type, slot, backRow, magitekTrain, colosseum);
    return PartyStanding{
        .x = battle::partyMemberX(place.angle, place.y),
        .y = place.y,
        .mirrored = partyPlacement(static_cast<std::size_t>(type))[slot].mirrored != actsAsEnemy,
        .bottomEdge = place.y + kCharacterBottomEdgePx,
    };
}

std::vector<battle::BattlerSlot> battlerDrawOrder(
    const std::array<std::optional<int>, battle::kBattlerSlots>& bottomEdges) {
    std::vector<battle::BattlerSlot> order;
    for (int index = 0; index < battle::kBattlerSlots; ++index) {
        if (bottomEdges[static_cast<std::size_t>(index)]) {
            order.push_back(battle::BattlerSlot::fromIndex(index));
        }
    }
    // Back to front is ascending by bottom edge; level feet keep slot order with the earlier slot in
    // front, so among equals the later slot comes first.
    std::stable_sort(order.begin(), order.end(), [&](battle::BattlerSlot a, battle::BattlerSlot b) {
        const int edgeA = *bottomEdges[static_cast<std::size_t>(a.index())];
        const int edgeB = *bottomEdges[static_cast<std::size_t>(b.index())];
        if (edgeA != edgeB) {
            return edgeA < edgeB;
        }
        return a.index() > b.index();
    });
    return order;
}

}  // namespace ostinato::render
