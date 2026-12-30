// What the battle asks of its presentation.
//
// The battle never draws, plays sound or opens a window itself. It records each thing it needs
// shown as a BattleRequest on BattleState::requests, in order, and the presentation drains them
// once per frame. A RunBattleScript request is the one the battle waits on: the battle loop takes
// no further step until the presentation reports that the script has finished playing.
//
//     for (const BattleRequest& request : state.requests) {
//         std::visit(presentation, request);
//     }
//     state.requests.clear();
//
// A battle script is the sequence of things one action shows — its name, its animation, the
// numbers — as BattleScriptCommand values (battle/battle_script.h).
#pragma once

#include <variant>
#include <vector>

#include "battle/battle_script.h"
#include "battle/battler_set.h"
#include "ostinato/item_id.h"

namespace ostinato::battle {

// Open the battle menu for a character. `controllingMonster` shows the menu of the monster the
// character is controlling instead of the character's own.
struct OpenBattleMenu {
    BattlerSlot character = BattlerSlot::character(0);
    bool controllingMonster = false;
};

// Close a character's battle menu.
struct CloseBattleMenu {
    BattlerSlot character = BattlerSlot::character(0);
};

// Redraw a character's battle menu: its commands or what they offer changed.
struct RefreshBattleMenu {
    BattlerSlot character = BattlerSlot::character(0);
};

// Play a battle script. The battle loop waits until it has finished.
struct RunBattleScript {
    std::vector<BattleScriptCommand> commands;
};

// The monsters' names or numbers changed: redraw the list of them. The redraw takes one frame, the clock running and
// no look refreshed, when the list differs from the names last drawn and no battle menu is open; the battle's pass
// waits that frame out (ScriptResume::AfterTheNamesRefresh). Otherwise nothing is drawn and no frame passes.
struct RefreshMonsterNames {
    bool takesAFrame = false;
};

// The battle begins: its background, the party and the monsters come on screen.
struct OpenBattleScene {};

// In the final battle, a stage has been won: the background scrolls on toward the next.
struct ScrollFinalBattleBackground {};

// The battle is over: the scene fades out and the game goes back to where the battle started.
struct CloseBattleScene {};

// A party member came away holding an item — one kept after using it, a stolen or a metamorphed
// one, or one still in hand when the battle ends: one of it joins the items obtained
// (BattleState::itemsObtained), which reach the party's battle inventory when they are merged.
// The request carries the item alone.
struct AddItemObtained {
    ItemId item = ItemId::EMPTY;
};

// The battle is won: the victory fanfare starts. It is not asked for when the field's music plays on
// through the battle, nor when the fanfare is off.
struct VictoryFanfare {};

using BattleRequest = std::variant<OpenBattleMenu, CloseBattleMenu, RefreshBattleMenu, RunBattleScript,
                                   RefreshMonsterNames, OpenBattleScene, ScrollFinalBattleBackground,
                                   CloseBattleScene, AddItemObtained, VictoryFanfare>;

}  // namespace ostinato::battle
