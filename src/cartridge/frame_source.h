// What the graphics program spends time on while the cartridge's battle program runs a battle: how many frames
// the opening, each script and the celebration take, whether battle time runs on each, whether the party runs,
// the frame a story countdown runs out on, and on each frame the facings handed over, the actions the player
// finished choosing, whether a battle menu stops battle time and what the Item menu wrote into the records.
// cartridge::Battle reads it as it answers the battle's graphics calls; whoever runs the battle supplies it.
//
//     class Frames final : public cartridge::FrameSource {
//     public:
//         std::vector<cartridge::Frame> openingFrames() const override { ... }
//         ...
//     };
//
// A frame is one run of the graphics program's interrupt: the frame counter ($0E) and the play clock's frames
// ($021E) step, and the battle program's clock (UpdateBattleTime) is called unless battle time is stopped.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "battle/battle_inventory.h"
#include "battle/item_menu_writes.h"
#include "battle/items_obtained.h"
#include "battle/player_intake.h"

namespace ostinato::cartridge {

// What the battle's Item menu writes into the records on one frame (battle/item_menu_writes.h): an item used, a hand
// traded with a place of the list, two hands swapped or two places swapped. `slot` is the party slot whose hands are
// written; the hands and the inventory are the records as the menu leaves them (battle::recordOf()). A trade and a
// hand swap set the slot's equipment-change flag ($2F30) to kEquipmentChangedByTheItemMenu, which the loop's next
// step reads (`equipmentChangeFlagged`); a use and a list swap set none. A trade with the list full and the list item
// chosen first writes the hand's old record over the first party slot's weapon hand (battle::tradeAHandForAListPlace(),
// a bug of the original's in docs/Bugs.md): `firstWeaponHand` is that record, laid after the slot's own hands, for a
// slot other than the first.
struct ItemMenuChange {
    int slot = 0;
    battle::ItemRecord weaponHand{};
    battle::ItemRecord shieldHand{};
    std::array<battle::ItemRecord, game::kInventorySlots> inventory{};
    bool equipmentChangeFlagged = true;
    std::optional<battle::ItemRecord> firstWeaponHand;
    friend bool operator==(const ItemMenuChange&, const ItemMenuChange&) = default;
};
inline constexpr std::uint8_t kEquipmentChangedByTheItemMenu = battle::kEquipmentChangedByTheItemMenu;

// One run of the interrupt's body, whether the battle program's clock is called in it, whether a party member's look
// is refreshed in it, what the interrupt's body lays on it, and the actions the player finished choosing on it. A
// FrameSource answers the interrupt's three, the actions, the menus' time stop and the Item menu's trade for
// Battle::answer() as each frame runs, and the frames it gives leave them unset; a host spending frames one at a time
// sets them.
struct Frame {
    bool clockCalled = true;
    // A whole frame of the graphics program (BtlGfx_01 btlgfx_main.asm:392-409): one party member's look is
    // refreshed before the clock. The loop's frame wait, the wrap-up's, and the four frames of a script's tail.
    bool refreshesALook = false;
    // The party runs on the frame ($2F45, btlgfx_main.asm:1603-1614).
    bool partyRuns = false;
    // A story countdown runs out as the frame begins ($1DD1 bit 5).
    bool countdownRunsOut = false;
    // The battlers facing right as the frame begins, one mask ($2F50-$2F51's form); none where no facings are
    // handed.
    std::optional<std::uint16_t> facings;
    // The actions the player finished choosing on the frame, in the order they were chosen. The battle menus write
    // a finished action's record inside the frame interrupt, so whatever answer the frame belongs to — the loop's
    // frame wait, a script's own frame, its tail, the opening or the celebration — the record is in the player's
    // records as the frame begins, after any still waiting (StateLayer::layFinishedActions()), and the frame's clock
    // takes it in (UpdateBattleTime battle_main.asm:2671).
    std::vector<battle::PlayerAction> playerActions;
    // A battle menu stops battle time on the frame under wait mode ($2F41, which the clock tests after taking the
    // records in, UpdateBattleTime battle_main.asm:2671-2674): laid as the frame begins, and cleared as the first frame
    // after a stopped one begins.
    bool timeStoppedByMenu = false;
    // A trade the Item menu makes on the frame, laid as the frame begins.
    std::optional<ItemMenuChange> itemMenuChange;
    friend bool operator==(const Frame&, const Frame&) = default;
};

// Whether battle time runs on a script's own frames: on all of them, on none, or on none until the final
// battle's scroll has played and on all after it.
enum class ScriptTime : std::uint8_t { Running, Stopped, StoppedThenRunning };

class FrameSource {
public:
    virtual ~FrameSource() = default;

    // The opening's frames, in order.
    [[nodiscard]] virtual std::vector<Frame> openingFrames() const = 0;
    // The frames of the battle's `index`th script (from 0): its own, with the clock called as `time` says, then
    // its tail, battle::kScriptTailFrames frames each with the clock and a look refresh.
    [[nodiscard]] virtual std::vector<Frame> scriptFrames(std::size_t index, ScriptTime time) const = 0;
    // The celebration's menus closing, the clock called on each frame (BtlGfx_08 btlgfx_main.asm:246).
    [[nodiscard]] virtual std::vector<Frame> celebrationMenuFrames() const = 0;
    // The frame waits as the fanfare starts, before battle event 1, the clock called on each (:257-258).
    [[nodiscard]] virtual std::vector<Frame> celebrationFanfareFrames() const = 0;
    // Whether the party runs on frame `frame` (counted from the battle's first), as the interrupt sets $2F45
    // (btlgfx_main.asm:1603-1614): the formation's running disabled or not, the graphics program's having stopped
    // the running or not, and the frame `played`.
    [[nodiscard]] virtual bool partyRuns(std::uint64_t frame, bool runningDisabled, bool runningStopped,
                                         Frame played) const = 0;
    // The frame a story countdown runs out on ($1DD1 bit 5 set as the frame begins); none for a battle with none.
    [[nodiscard]] virtual std::optional<std::uint64_t> countdownRunsOutAt() const = 0;
    // The battlers facing right as frame `frame` begins, one mask ($2F50-$2F51's form), which the graphics program
    // hands the battle program on every frame wait; none where no facings are handed.
    [[nodiscard]] virtual std::optional<std::uint16_t> facingsOn(std::uint64_t frame) const = 0;
    // The actions the player finished choosing on frame `frame` (counted from the battle's first), in order, laid as
    // that frame begins (Frame::playerActions); none for a battle no one plays.
    [[nodiscard]] virtual std::vector<battle::PlayerAction> playerActionsFinishedOn(std::uint64_t frame) const = 0;
    // Whether a battle menu stops battle time on frame `frame` (Frame::timeStoppedByMenu); never for a battle no one
    // plays.
    [[nodiscard]] virtual bool timeStoppedByMenuOn(std::uint64_t frame) const = 0;
    // The Item menu's trade on frame `frame` (Frame::itemMenuChange); none for a battle no one plays.
    [[nodiscard]] virtual std::optional<ItemMenuChange> itemMenuChangeOn(std::uint64_t frame) const = 0;
};

}  // namespace ostinato::cartridge
