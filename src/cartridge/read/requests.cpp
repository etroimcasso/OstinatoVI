// What a graphics call asks of the port's presentation (cartridge/read/requests.h).

#include "cartridge/read/requests.h"

#include <algorithm>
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
#include "cartridge/read/script_families.h"

namespace ostinato::cartridge {

namespace {

battle::BattlerSlot partySlot(int position) { return battle::BattlerSlot::character(position); }

// A script command read as none of the port's that the console shows nothing for: one whose handler returns at once,
// and the params step, which moves the script on to its next params block (GfxCmd_07 :22594-22596).
bool showsNothing(const ScriptCommandRead& read) {
    const std::uint8_t slot = detail::scriptSlotOf(read.bytes[0]);
    return slot == detail::kParamsStepScriptCommand ||
           std::find(detail::kScriptCommandsThatDoNothing.begin(), detail::kScriptCommandsThatDoNothing.end(),
                     slot) != detail::kScriptCommandsThatDoNothing.end();
}

// Why a script command read as none of the port's, and shown by the console, cannot be played: a slot past the
// table, which the graphics program jumps through the words after it with; a name of a kind the port has none for,
// every kind drawing a window (GfxCmd_01 :22784-22794); or a command of the table the port's script has no kind
// for, an attack's message text ($0A).
std::string whyItCannotBeShown(const ScriptCommandRead& read) {
    const std::uint8_t slot = detail::scriptSlotOf(read.bytes[0]);
    const std::string byte = "byte $" + std::to_string(read.bytes[0]);
    if (slot >= detail::kScriptTableRows) {
        return byte + " runs slot " + std::to_string(slot) + ", past the script table's rows";
    }
    if (slot == detail::kNameScriptCommand) {
        return byte + " shows a name of kind " + std::to_string(read.bytes[1]) + ", which the port has none for";
    }
    return byte + " (" + std::to_string(read.bytes[1]) + ") shows something the port's script cannot";
}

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
    switch (slotOf(call.command)) {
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
                } else if (!showsNothing(read)) {
                    throw std::logic_error("the battle script graphics call $04 plays holds " + whyItCannotBeShown(read));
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
                                   std::to_string(call.command) + ", slot " + std::to_string(slotOf(call.command)) +
                                   ", which shows nothing of the port's");
    }
    return requests;
}

}  // namespace ostinato::cartridge
