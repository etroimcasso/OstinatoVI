// What a graphics call the cartridge's battle program made asks of the port's presentation: the battle
// requests (battle/battle_requests.h) the port's own battle makes where it does what the call does.
//
//     for (const battle::BattleRequest& request : cartridge::requestsOf(call, script)) {
//         std::visit(presentation, request);
//     }
//
// `script` is the battle script the call plays, read off the machine at the call (readScript() in
// cartridge/read/script.h), and is read only for a call to play one ($04). By command
// (cartridge/graphics_commands.h):
//
//   $00  OpenBattleScene.
//   $01  none: a frame wait, whose frame is the host's next.
//   $02  OpenBattleMenu for the slot byte's party slot, the monster's menu where kControllingMonsterBit is set.
//   $03  CloseBattleMenu for the slot byte's party slot.
//   $04  RunBattleScript holding the script's commands. A command whose handler returns at once ($00, $04, $05,
//        $08) and the params step ($07) show nothing and are left out; any other command the port's script has no
//        kind for — an attack's message text ($0A), a name of a kind the port has none for (3, and 6 on), or a slot
//        past the script table's 27 rows — throws std::logic_error naming the byte, since the console would show it.
//        A command's slot is its byte's low seven bits (scriptSlotOf() in cartridge/read/script_families.h).
//   $05  AddItemObtained of the item in the call's item record.
//   $06  RefreshMonsterNames.
//   $07  none: its handler returns at once (BtlGfx_07 btlgfx_main.asm:286-287).
//   $08  the celebration, as celebrate() in battle/battle_end.cpp asks for it (BtlGfx_08 :243-274):
//        CloseBattleMenu for party slots 0 to 3 and a RunBattleScript holding a Wait of
//        kCelebrationMenuCloseFrames; then, where the formation's fanfare bit ($7E:2F49 bit 1) is clear,
//        VictoryFanfare unless the field's music bit ($7E:11E4 bit 3) is set, and a RunBattleScript
//        holding battle event 1. The call names its names refresh too (:247), which redraws the
//        graphics program's own list and asks nothing of the presentation.
//   $09  CloseBattleScene.
//   $0A  none: the items obtained join the inventory, which the battle program reads back itself.
//   $0B  RefreshBattleMenu for the slot byte's party slot.
//   $0C  ScrollFinalBattleBackground.
//
// The command a call runs is its byte's slot, the low seven bits (slotOf() in cartridge/graphics_commands.h): $84
// plays the script as $04 does. $0D, which the battle program never asks for, and a slot of $0E or more, which the
// graphics program would jump through its table past the end with (BtlGfxTbl :87-101), throw std::logic_error naming
// the command and its slot.
#pragma once

#include <span>
#include <vector>

#include "battle/battle_requests.h"

#include "cartridge/calls.h"
#include "cartridge/read/script.h"

namespace ostinato::cartridge {

[[nodiscard]] std::vector<battle::BattleRequest> requestsOf(const GraphicsCall& call,
                                                            std::span<const ScriptCommandRead> script);

}  // namespace ostinato::cartridge
