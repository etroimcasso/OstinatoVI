// What a graphics call asks of the port's presentation (cartridge/read/requests.h).

#include "cartridge/read/requests.h"

#include <stdexcept>
#include <string>
#include <utility>

#include "battle/battle_end.h"
#include "battle/battle_script.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"

#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/graphics_commands.h"

namespace ostinato::cartridge {

namespace {

battle::BattlerSlot partySlot(int position) { return battle::BattlerSlot::character(position); }

// The celebration (BtlGfx_08 btlgfx_main.asm:243-274): every menu closes (:246), the Wait the menus' closing
// frame; nothing more where the fanfare is off (:248-250); otherwise the fanfare unless the field's music
// plays on (:259-270) and battle event 1 (:251-256, :273), which the presentation holds for the two frames
// before it (:257-258, kCelebrationFanfareFrames in battle/presentation.h).
void celebrate(const GraphicsCall& call, std::vector<battle::BattleRequest>& requests) {
    for (int position = 0; position < battle::kPartySlots; ++position) {
        requests.push_back(battle::CloseBattleMenu{.character = partySlot(position)});
    }
    requests.push_back(
        battle::RunBattleScript{.commands = {battle::Wait{.frames = battle::kCelebrationMenuCloseFrames}}});
    if ((call.formationFlags & cells::kFanfareOffBit) != 0) {
        return;
    }
    if ((call.fieldFlags & cells::kFieldMusicPlaysOnBit) == 0) {
        requests.push_back(battle::VictoryFanfare{});
    }
    requests.push_back(
        battle::RunBattleScript{.commands = {battle::BattleEventPlays{.event = battle::kVictoryEvent}}});
}

}  // namespace

std::vector<battle::BattleRequest> requestsOf(const GraphicsCall& call, std::span<const ScriptCommandRead> script) {
    using namespace graphics;
    std::vector<battle::BattleRequest> requests;
    switch (call.command) {
        case kOpenBattleScene: requests.push_back(battle::OpenBattleScene{}); break;
        case kOneFrame: break;
        case kOpenMenu:
            requests.push_back(battle::OpenBattleMenu{.character = partySlot(call.slot & ~kControllingMonsterBit),
                                                      .controllingMonster = (call.slot & kControllingMonsterBit) != 0});
            break;
        case kCloseMenu: requests.push_back(battle::CloseBattleMenu{.character = partySlot(call.slot)}); break;
        case kPlayBattleScript: {
            battle::RunBattleScript played;
            for (const ScriptCommandRead& read : script) {
                if (read.command) {
                    played.commands.push_back(*read.command);
                }
            }
            requests.push_back(std::move(played));
            break;
        }
        case kAddItemObtained: requests.push_back(battle::AddItemObtained{.item = battle::itemIn(call.item)}); break;
        case kRefreshMonsterNames: requests.push_back(battle::RefreshMonsterNames{}); break;
        case kDoesNothing: break;
        case kVictory: celebrate(call, requests); break;
        case kCloseBattle: requests.push_back(battle::CloseBattleScene{}); break;
        case kMergeItemsObtained: break;
        case kRefreshMenu: requests.push_back(battle::RefreshBattleMenu{.character = partySlot(call.slot)}); break;
        case kScrollFinalBattle: requests.push_back(battle::ScrollFinalBattleBackground{}); break;
        default:
            throw std::logic_error("the battle program asked the graphics program for command " +
                                   std::to_string(call.command) + ", which shows nothing of the port's");
    }
    return requests;
}

}  // namespace ostinato::cartridge
