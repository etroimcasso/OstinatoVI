// A whole battle with a player: the menus played over drawBattle()'s battle.

#include "scenarios/battle/played.h"

#include <cstddef>
#include <random>

#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"

#include "scenarios/battle/start.h"

namespace ostinato::trace {

PlayedMenus drawPlayedMenus(std::mt19937& rng, const BattleScenario& scenario, const TextCorpus& text,
                            const MonsterSprites& sprites) {
    PlayedMenus menus;
    const battle::BattleState started = portStart(scenario.start, text, sprites);
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& member = started.at(battle::BattlerSlot::character(position));
        const StatusSet& laid = scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)];
        const bool choosesForItself = laid.has(StatusId::BERSERK) || laid.has(StatusId::CONFUSE) ||
                                      member.status.has(StatusId::BERSERK) || member.status.has(StatusId::CONFUSE);
        const bool waits = member.actor && member.record && !started.colosseum &&
                           *member.actor != CharacterPropId::UMARO && !choosesForItself;
        if (!waits || rng() % 2 != 0) {
            continue;
        }
        PlayedMember& played = menus.members[static_cast<std::size_t>(position)];
        played.played = true;
        played.answerAfterFrames = kMenuOpeningFrames + static_cast<int>(rng() % (kAnswerAfterTheOpeningAtMost + 1));
        played.itemMenuTrade = rng() % kItemMenuTradeOneIn == 0;
        if (rng() % 2 == 0) {
            played.subMenuFrames = 1 + static_cast<int>(rng() % kSubMenuFramesAtMost);
            played.menuClosingFrames = 1 + static_cast<int>(rng() % kMenuClosingFramesAtMost);
        }
        if (rng() % kAbandonedWindowOneIn == 0) {
            played.abandonedWindow = AbandonedWindow{
                .frames = 1 + static_cast<int>(rng() % kAbandonedWindowFramesAtMost),
                .endsBeforeTheStop = 1 + static_cast<int>(rng() % kAbandonedWindowGapAtMost),
            };
        }
    }
    menus.seed = static_cast<std::uint32_t>(rng());
    return menus;
}

AimedBattle drawPlayedBattle(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                             BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    AimedBattle drawn = drawBattle(rng, text, sprites, noDanceBackground, cartridge);
    drawn.scenario.played = drawPlayedMenus(rng, drawn.scenario, text, sprites);
    return drawn;
}

}  // namespace ostinato::trace
