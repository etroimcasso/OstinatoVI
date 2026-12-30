// What a whole battle's graphics program does with time, drawn once and applied to the cartridge's battle
// program and to the port's BattleSim alike: how many frames the opening and each battle script take,
// whether battle time runs on each, and the frame a story countdown runs out on.
//
// A frame is one run of the graphics program's interrupt: the frame counter ($0E) and the play clock's
// frames ($021E) step, and the battle program's clock (UpdateBattleTime) is called unless battle time is
// stopped. On the port's side a frame is one BattleSim::tick, its BattleInput::timeRunning the frame's
// clock.
//
//     const PresentationModel model = drawPresentationModel(seed);
//     for (const Frame frame : model.openingFrames()) { ... }               // the opening ($00)
//     for (const Frame frame : model.scriptFrames(3, ScriptTime::Running)) { ... }  // the fourth script ($04)
//
// A frame wait (graphics command $01) is always one frame with the clock called and a party member's look
// refreshed: the loop's, and each of the wrap-up's 32, whose port side is one BattleWait script of 32 frames
// taking no place among the scripts. The celebration ($08) takes the menus' closing frames with the clock
// called on each, whether or not the fanfare plays; the port's side gives them to the Wait script the
// Celebration part asks for, which takes no place among the scripts either. When the fanfare plays the
// celebration then takes the fanfare's two frames with the clock called, then battle event 1's script, in
// its place among the scripts; the port's side gives the same frames to the script holding event 1.
//
// A script ($04) takes its own frames, then its tail: four whole frames of the graphics program, each with a
// look refresh and the clock (btlgfx_main.asm:22413-22418). On its own frames the clock is called while time
// runs: on none of a script playing a battle event other than Gau's and Wrexsoul's (GfxCmd_0f :38208-38237),
// on every one of any other script, and, for the script that follows the final battle's scroll command
// ($0C), on none until the scroll has played (:135 to _c19275 :22104) and on every one after it, the
// monsters' exit and entry.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "battle/battle_script.h"
#include "battle/battler_set.h"
#include "battle/player_intake.h"

#include "cartridge/frame_source.h"

namespace ostinato::trace {

// One run of the interrupt's body, and whether battle time runs on a script's own frames (cartridge/frame_source.h).
using cartridge::Frame;
using cartridge::ScriptTime;

struct PresentationModel {
    // What every script's frames are drawn from: a script's frames depend on this and its place among
    // the battle's scripts only.
    std::uint64_t seed = 0;
    // The opening: frames with the interrupt running and no clock call, then frames with the clock
    // called, `openingWaitsMissed` of them falling where a wait took two frames (no clock in the second).
    int openingFramesBeforeClock = 0;
    int openingClockCalls = 0;
    int openingWaitsMissed = 0;
    // The frames the celebration's menus take to close (_c10105 btlgfx_main.asm:229-237): a frame wait,
    // again while a menu is still open, so at least one.
    int celebrationMenuCloseFrames = 1;
    // The frame, counted from the battle's first, on which a story countdown runs out ($1DD1 bit 5 and
    // BattleState::eventTimerExpired set as the frame begins); none for a battle with no countdown.
    std::optional<std::uint64_t> timerRunsOutAt;
    // The frame, counted from the battle's first, from which the player holds the run buttons (L and R)
    // to the battle's end; none for a battle in which they are never held.
    std::optional<std::uint64_t> runButtonsHeldFrom;
    // From the jump past a table on, the player presses A at every menu opened for a party member, as the console's
    // battle was played through the battles a landing restarts: pressedA() answers it on the next frame, the same
    // action on the port's side and the cartridge's. False for a battle no one plays.
    bool pressesAFromTheHandOver = false;

    // Whether the party runs on `frame`, as the graphics program's interrupt sets $2F45
    // (btlgfx_main.asm:1603-1614) and BattleState::partyRunning stands for it: the run buttons are held,
    // the formation allows running (FormationAux::runningDisabled(), $2F4B bit 0), the graphics program
    // has not stopped the running (`runningStopped`, w7e629a: from the celebration's first frame to the
    // battle's close, btlgfx_main.asm:245, and from the final battle's scroll to the next stage's first loop
    // step, :137 to :22102), and battle time runs on the frame.
    [[nodiscard]] bool partyRuns(std::uint64_t frame, bool runningDisabled, bool runningStopped, Frame played) const {
        return runButtonsHeldFrom && frame >= *runButtonsHeldFrom && !runningDisabled && !runningStopped &&
               played.clockCalled;
    }

    // The opening's frames, in order.
    [[nodiscard]] std::vector<Frame> openingFrames() const;

    // The frames of the battle's `index`th script (from 0): its own, 0 to kScriptOwnFramesAtMost of them, then
    // its tail, battle::kScriptTailFrames frames each with the clock and a look refresh. Its own frames call
    // the clock as `time` says: all of them while it runs; none while it is stopped — a script playing a battle
    // event other than Gau's and Wrexsoul's (GfxCmd_0f btlgfx_main.asm:38208-38237), the celebration's event
    // among them; and for the script that follows the final battle's scroll, a stopped count and then a
    // running count, each 0 to kScriptOwnFramesAtMost (BtlGfx_0c :135 to _c19275 :22104, then the monsters'
    // exit and entry).
    //
    //     const std::vector<Frame> frames = model.scriptFrames(3, ScriptTime::StoppedThenRunning);
    //     // frames with !clockCalled first, then the running ones, then the tail's (refreshesALook)
    [[nodiscard]] std::vector<Frame> scriptFrames(std::size_t index, ScriptTime time) const;

    // The celebration's menus closing, the clock called on each frame (BtlGfx_08 btlgfx_main.asm:246),
    // whether or not the fanfare plays.
    [[nodiscard]] std::vector<Frame> celebrationMenuFrames() const;

    // The two frame waits as the fanfare starts, before battle event 1, the clock called on each
    // (btlgfx_main.asm:257-258).
    [[nodiscard]] std::vector<Frame> celebrationFanfareFrames() const;
};

// The frame waits the celebration makes as the fanfare starts.
inline constexpr int kCelebrationFanfareFrames = 2;
// The most frames the drawn model gives the celebration's menus to close.
inline constexpr int kLongestMenuClose = 8;

// The most frames the drawn model gives a script of its own, and of each kind for the script that follows the
// final battle's scroll.
inline constexpr int kScriptOwnFramesAtMost = 8;

// The most frames a script takes with time running or stopped throughout: its own and its tail.
inline constexpr int kLongestScript = kScriptOwnFramesAtMost + battle::kScriptTailFrames;

// The opening as the seven recorded fights measured it (docs/contracts/battle_core.md § What the
// graphics program hands the battle program): 38 runs of the interrupt's body before the first clock
// call, the 38th the first call's own frame, so 37 frames with no clock; then 36 clock calls, two of the
// waits taking two frames; 75 frames in all.
inline constexpr int kMeasuredFramesBeforeClock = 37;
inline constexpr int kMeasuredClockCalls = 36;
inline constexpr int kMeasuredWaitsMissed = 2;

// What the player of a battle with a player did on the port's side, by frame: the records finished on each frame, the
// frames a sub-menu stops battle time on, and the Item menu's trades. The cartridge's side is handed each on the same
// frame.
struct PlayedAnswers {
    std::map<std::uint64_t, std::vector<battle::PlayerAction>> records;
    std::set<std::uint64_t> timeStops;
    std::map<std::uint64_t, cartridge::ItemMenuChange> trades;
};

// A model's frames, with the facings handed on each frame and the player's answers, as the cartridge's side of a whole
// battle spends them: the facings of frame n are facings[n], the last of them on every frame after; none when there
// are none.
class ModelFrames final : public cartridge::FrameSource {
public:
    ModelFrames(PresentationModel model, std::vector<std::uint16_t> facings, PlayedAnswers played = {})
        : model_(std::move(model)), facings_(std::move(facings)), played_(std::move(played)) {}

    [[nodiscard]] const PresentationModel& model() const { return model_; }

    [[nodiscard]] std::vector<Frame> openingFrames() const override { return model_.openingFrames(); }
    [[nodiscard]] std::vector<Frame> scriptFrames(std::size_t index, ScriptTime time) const override {
        return model_.scriptFrames(index, time);
    }
    [[nodiscard]] std::vector<Frame> celebrationMenuFrames() const override { return model_.celebrationMenuFrames(); }
    [[nodiscard]] std::vector<Frame> celebrationFanfareFrames() const override {
        return model_.celebrationFanfareFrames();
    }
    [[nodiscard]] bool partyRuns(std::uint64_t frame, bool runningDisabled, bool runningStopped,
                                 Frame played) const override {
        return model_.partyRuns(frame, runningDisabled, runningStopped, played);
    }
    [[nodiscard]] std::optional<std::uint64_t> countdownRunsOutAt() const override { return model_.timerRunsOutAt; }
    [[nodiscard]] std::optional<std::uint16_t> facingsOn(std::uint64_t frame) const override;
    // The actions the player finished on frame `frame`, in order: the played answers', then each press of A made on the
    // frame before (pressedAOn()), read as the frame begins; none for a battle no one plays.
    [[nodiscard]] std::vector<battle::PlayerAction> playerActionsFinishedOn(std::uint64_t frame) const override {
        const auto found = played_.records.find(frame);
        std::vector<battle::PlayerAction> actions =
            found == played_.records.end() ? std::vector<battle::PlayerAction>{} : found->second;
        if (const auto pressed = presses_.find(frame); pressed != presses_.end() && readPress_) {
            for (const std::uint8_t slot : pressed->second) {
                if (const std::optional<battle::PlayerAction> action = readPress_(slot)) {
                    actions.push_back(*action);
                }
            }
        }
        return actions;
    }
    [[nodiscard]] bool timeStoppedByMenuOn(std::uint64_t frame) const override {
        return played_.timeStops.contains(frame);
    }
    [[nodiscard]] std::optional<cartridge::ItemMenuChange> itemMenuChangeOn(std::uint64_t frame) const override {
        const auto found = played_.trades.find(frame);
        return found == played_.trades.end() ? std::nullopt : std::optional{found->second};
    }
    // The harness's player pressed A at the menu of party slot `slot` before frame `frame` began: the action is read off
    // the battle as that frame begins (readPressesWith()), the moment the port's side reads its own, and laid then.
    void pressedAOn(std::uint64_t frame, std::uint8_t slot) { presses_[frame].push_back(slot); }
    // How a press of A is read: the action at the menu of a party slot, off the battle as it stands, or none.
    void readPressesWith(std::function<std::optional<battle::PlayerAction>(std::uint8_t)> read) {
        readPress_ = std::move(read);
    }

private:
    PresentationModel model_;
    std::vector<std::uint16_t> facings_;
    PlayedAnswers played_;
    std::map<std::uint64_t, std::vector<std::uint8_t>> presses_;
    std::function<std::optional<battle::PlayerAction>(std::uint8_t)> readPress_;
};

// What the harness's player presses A to at `member`'s menu (PresentationModel::pressesAFromTheHandOver), read off
// the battle program's cells `battleCells` ($7E:0000-3FFF, as a machine holds them): the member's first menu row that
// holds a command — its byte below $80, so neither the start's fill (BattleCommandId::NONE) nor a removed row — its
// attack the first place (0), aimed at the lowest monster slot in `monstersStanding` (none when none stands). None
// when no row holds a command. It is the harness's player, not the graphics program's cursor: both sides of a check
// lay the same action at the same wait.
[[nodiscard]] std::optional<battle::PlayerAction> pressedA(battle::BattlerSlot member,
                                                           std::span<const std::uint8_t> battleCells,
                                                           battle::BattlerSet monstersStanding);

// The opening as measured, scripts drawn from `seed`, the celebration's menus closed in one frame, and no
// countdown.
[[nodiscard]] PresentationModel measuredPresentationModel(std::uint64_t seed);

// Every count drawn from `seed`: each of the opening's counts from 0 to twice the measured one, the
// celebration's menus closing in 1 to kLongestMenuClose frames, and a countdown on one battle in eight,
// running out within `framesAtMost` frames.
[[nodiscard]] PresentationModel drawPresentationModel(std::uint64_t seed, std::uint64_t framesAtMost);

}  // namespace ostinato::trace
