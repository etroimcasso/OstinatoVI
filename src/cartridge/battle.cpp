// A running battle's graphics calls answered and its frames run, as the graphics program answers and runs them.

#include "cartridge/battle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battle_end.h"
#include "battle/battle_script.h"

#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/menu_queue.h"
#include "cartridge/cells/battle/shown_party.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/graphics_commands.h"
#include "cartridge/routines.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace graphics;
using namespace routines;

namespace {

// The play clock's frames run 1 to 60: a frame that finds 60 sets 0, then steps (IncGameTime
// menu/menu_common.asm:3488-3519).
constexpr std::uint8_t kPlayClockFramesPerSecond = 60;
// What a battle menu's sub-menu leaves in the time stop as it opens (`inc $2f41`, btlgfx_main.asm:18875, :18912).
constexpr std::uint8_t kTimeStoppedByMenuByte = 1;

}  // namespace

Battle::Battle(Machine& machine, CellWriter& cells, FieldStack& stack, BattleHooks& hooks, DanceKeptRun danceKeptRun)
    : vm_(machine.vm()),
      routines_(machine.routines()),
      cells_(cells),
      stack_(stack),
      hooks_(hooks),
      danceKeptRun_(danceKeptRun) {}

void Battle::begin(const FrameSource& frames) {
    begin();
    frames_ = &frames;
}

void Battle::begin() {
    course_ = HandedCourse::Running;
    stalledAtTheWait_.reset();
    running_ = true;
    frames_ = nullptr;
    underWay_ = UnderWay{};
    framesRun_ = 0;
    scripts_ = 0;
    atTheLoopsFrameWait_ = false;
    runningStopped_ = false;
    scrolling_ = false;
    clockOnTheLoopsFrame_ = false;
    answersUnderWay_ = 0;
    timeStoppedByMenu_ = false;
}

// The monsters' name data copied into the names last drawn where they differ (CopyMonsterNameBuffer :343-349): after
// the frame a name update spends, and as a menu window closes (:9434-9439).
bool Battle::menuWindowOpen() { return readByte(kMenuWindowOpen) != 0; }

void Battle::drawTheNamesIfTheyChanged() {
    const std::vector<std::uint8_t> data = readBytes(kMonsterNameData, kMonsterNameDataBytes);
    if (data != readBytes(kMonsterNamesDrawn, kMonsterNameDataBytes)) {
        writeBytes(kMonsterNamesDrawn, data);
    }
}

void Battle::end() {
    running_ = false;
    frames_ = nullptr;
}

Battle::Answer Battle::answer(const GraphicsCall& call) {
    // A call made while another's answer runs — the clock's, from inside a frame — is answered whole, and the answer
    // it was made in goes on after it.
    const UnderWay outer = std::exchange(underWay_, UnderWay{});
    struct PutBack {
        UnderWay& underWay;
        const UnderWay& outer;
        ~PutBack() { underWay = outer; }
    } putBack{underWay_, outer};
    const Answer taken = take(call);
    if (taken == Answer::None) {
        return taken;
    }
    if (frames_ == nullptr) {
        throw std::logic_error("an answer that spends frames runs inside the call only in a run begun with a "
                               "FrameSource");
    }
    for (const Frame& frame : framesTheSourceGives()) {
        spendAFrame(frame, frames_);
    }
    finish();
    return taken;
}

Battle::Answer Battle::take(const GraphicsCall& call) {
    const std::uint8_t command = graphics::slotOf(call.command);
    if (underWay_.answer != Answer::None) {
        throw std::logic_error("a call's answer is taken while another's is taken and not finished");
    }
    // The loop's head is entered on the next step with the registers this call was made with, when the battle program
    // made it itself. A call made while another's answer runs is the clock's, from inside a frame wait, and ExecBtlGfx
    // gives the battle program back its registers as the outer call found them (`plp; ply; plx`,
    // battle_main.asm:16426-16428).
    if (answersUnderWay_ == 0) {
        stack_.graphicsCalled(call);
    }
    ++answersUnderWay_;
    struct Answered {
        int& underWay;
        ~Answered() { --underWay; }
    } answered{answersUnderWay_};
    if (command == kOpenBattleScene) {
        answerTheOpening();
        // The opening's frames, which a battle's start alone runs none of.
        underWay_.answer = Answer::TheOpening;
        return underWay_.answer;
    }
    // The loop's frame wait (:72-73): every path back to the loop's head passes it first.
    if (atTheLoopsFrameWait_ && command == kOneFrame) {
        atTheLoopsFrameWait_ = false;
        // The console's next interrupt crashes a wait whose handler reaches the trampolines, or whose stack lies in
        // the register space: the battle goes no further.
        const auto wait = static_cast<std::uint16_t>(call.stackPointer - kGraphicsProgramBytesToTheWait);
        if (theInterruptCrashesAtTheLoopsWait(wait) || aWaitsStackLiesOutsideWorkRam(wait)) {
            course_ = HandedCourse::Stalled;
            stalledAtTheWait_ = wait;
            return Answer::None;
        }
        hooks_.atTheLoopsFrameWait(call);
        // The interrupt that ends this wait leaves one byte of its frame below the records, $15DB at the loop's own
        // depth, which the loop's next equipment refresh reads for a slot with no record index. Its frame is laid
        // with this call's Y and with the status it pushes, this call's overflow over the bits its way to the wait
        // fixes.
        layWhatTheInterruptLeavesAtTheWait(call, true);
        loopsWaitCall_ = call;
        underWay_.answer = Answer::TheLoopsWait;
        return underWay_.answer;
    }
    // The wrap-up's frame waits (:12076-12080): the same routine as the loop's, a frame with the clock
    // whoever asks (BtlGfx_01 btlgfx_main.asm:392-409), whose interrupt leaves its byte at $15DB at the
    // wrap-up's depth.
    if (command == kOneFrame) {
        layWhatTheInterruptLeavesAtTheWait(call);
        underWay_.answer = Answer::AWrapUpWait;
        return underWay_.answer;
    }
    // A menu opening the clock makes on the loop's frame (BtlGfx_02 btlgfx_main.asm:463-486), unless the guard holds
    // it back (:464-465): BtlGfx_02's call of the menu queue update and that update's last call of _c102b2 (:481,
    // :513) leave their returns below the graphics call, the second's high byte at $15DB. A member queued already
    // never reaches this route. Outside the loop's frame the next wait's interrupt covers what they leave.
    if (command == kOpenMenu) {
        writeByte(kMenuWindowOpen, 1);
    }
    // A menu the battle closes ($03): the window closes, and the closing draws the names again if they changed.
    if (command == kCloseMenu) {
        writeByte(kMenuWindowOpen, 0);
        drawTheNamesIfTheyChanged();
    }
    // A name update (BtlGfx_06 btlgfx_main.asm:321-337): the names are drawn again, over one frame with the clock,
    // when the data differs from the names last drawn and no menu window is open; otherwise nothing happens.
    if (command == kRefreshMonsterNames) {
        if (!menuWindowOpen() &&
            readBytes(kMonsterNameData, kMonsterNameDataBytes) != readBytes(kMonsterNamesDrawn, kMonsterNameDataBytes)) {
            underWay_.answer = Answer::ANamesRedraw;
            return underWay_.answer;
        }
        return Answer::None;
    }
    if (command == kOpenMenu && clockOnTheLoopsFrame_ && readByte(kMenuQueueGuard) == 0) {
        std::uint16_t at = call.stackPointer;
        for (const std::uint8_t byte : frameOf({returnBytes(kBtlGfx02MenuQueueCall), returnBytes(kMenuQueueUpdateSlotCall)})) {
            writeByte(kWorkRam + at--, byte);
        }
        return Answer::None;
    }
    if (command == kPlayBattleScript) {
        takeTheScript(call);
        underWay_.answer = Answer::AScript;
        return underWay_.answer;
    }
    // The celebration (BtlGfx_08 :243-274): the party's running stops for the rest of the battle (:245),
    // the menus close with the clock called (:246), and, unless the fanfare is off (:248-250), two frames
    // pass with the clock called (:257-258), then battle event 1 plays — a script's own frames with time
    // stopped, then its tail (:273, G:38208-38237, G:22413-22418).
    if (command == kVictory) {
        runningStopped_ = true;
        underWay_.fanfare = (call.formationFlags & kFanfareOffBit) == 0;
        if (underWay_.fanfare) {
            underWay_.script = scripts_++;
        }
        underWay_.answer = Answer::TheCelebration;
        return underWay_.answer;
    }
    // The final battle's scroll (BtlGfx_0c :120-149) stops battle time (:135) and the party's running (:137)
    // until the scroll has played, partway through the script that follows it (_c19275 :22102-22104), and spends
    // its frames and the one the next stage's start crosses before its seed (battle::kFramesFromTheScrollToTheNextStage).
    if (command == kScrollFinalBattle) {
        runningStopped_ = true;
        scrolling_ = true;
        // Its last lines zero $6178-$6235, the four slots' vanish counts among them (:144-148).
        cutTheVanishFades();
        underWay_.answer = Answer::TheScroll;
        return underWay_.answer;
    }
    return Answer::None;
}

void Battle::spend(const Frame& frame) { spendAFrame(frame, nullptr); }

void Battle::spendAFrame(const Frame& frame, const FrameSource* source) {
    if (underWay_.answer == Answer::None) {
        throw std::logic_error("a frame is spent with no answer taken");
    }
    ++answersUnderWay_;
    struct Answered {
        int& underWay;
        ~Answered() { --underWay; }
    } answered{answersUnderWay_};
    const bool first = underWay_.framesSpent == 0;
    ++underWay_.framesSpent;
    // The actions the player finished on this frame: the battle menus write their records inside the frame interrupt,
    // so they are in the records as the frame begins, whichever answer it belongs to, and its clock takes them in.
    const std::vector<battle::PlayerAction> finished = !frame.playerActions.empty() || source == nullptr
                                                           ? frame.playerActions
                                                           : source->playerActionsFinishedOn(framesRun_);
    if (!finished.empty()) {
        records_.layFinishedActions(finished);
        // The command lands as the menu window closes, and the closing redraws the names if they changed.
        writeByte(kMenuWindowOpen, 0);
        drawTheNamesIfTheyChanged();
    }
    // A menu's time stop under wait mode, as the menu sets and clears it inside the interrupt.
    const bool stopped = frame.timeStoppedByMenu || (source != nullptr && source->timeStoppedByMenuOn(framesRun_));
    if (stopped != timeStoppedByMenu_) {
        writeByte(kTimeStoppedByMenu, stopped ? kTimeStoppedByMenuByte : 0);
        timeStoppedByMenu_ = stopped;
    }
    // What the Item menu writes on this frame: the member's hands, the inventory and, for a trade or a hand swap, the
    // member's flag; and, for a trade with the list full and the list item chosen first, the first party slot's weapon
    // hand.
    const std::optional<ItemMenuChange> trade =
        frame.itemMenuChange || source == nullptr ? frame.itemMenuChange : source->itemMenuChangeOn(framesRun_);
    if (trade) {
        records_.writeInventory(trade->inventory);
        records_.writeHands(trade->slot, trade->weaponHand, trade->shieldHand);
        if (trade->firstWeaponHand) {
            records_.writeWeaponHand(0, *trade->firstWeaponHand);
        }
        if (trade->equipmentChangeFlagged) {
            writeByte(kEquipmentChanged + static_cast<std::uint32_t>(trade->slot), kEquipmentChangedByTheItemMenu);
        }
    }
    switch (underWay_.answer) {
        case Answer::TheLoopsWait:
            // The wait's own frame, its look refresh and clock run on the loop's frame; a fade the presentation plays
            // after it spends the graphics program's own frames.
            if (first) {
                runFrame(frame, FrameWait::TheLoops, source);
                loopsWaitCall_.reset();
                hooks_.afterTheLoopsFrame();
                return;
            }
            break;
        case Answer::AWrapUpWait:
            if (first) {
                runFrame(frame, FrameWait::TheBattles, source);
                return;
            }
            break;
        case Answer::AScript:
            layWhatComesBeforeTheScriptsFrame(frame);
            break;
        default:
            break;
    }
    runFrame(frame, FrameWait::TheGraphicsPrograms, source);
}

void Battle::finish() {
    const bool aWaitWithNoFrame = (underWay_.answer == Answer::TheLoopsWait || underWay_.answer == Answer::AWrapUpWait) &&
                                  underWay_.framesSpent == 0;
    if (aWaitWithNoFrame || underWay_.scrollEndsPending || underWay_.formationChangePending) {
        throw std::logic_error("an answer ends before its frame wait's frame, or with a script's lay still to come");
    }
    if (underWay_.answer == Answer::ANamesRedraw) {
        drawTheNamesIfTheyChanged();
    }
    underWay_ = UnderWay{};
}

std::vector<Frame> Battle::framesTheSourceGives() const {
    switch (underWay_.answer) {
        case Answer::None:
            return {};
        case Answer::TheOpening:
            return frames_->openingFrames();
        case Answer::TheLoopsWait:
            return {Frame{.clockCalled = true}};
        case Answer::AWrapUpWait:
            return {Frame{.clockCalled = true}};
        case Answer::ANamesRedraw:
            return {Frame{.clockCalled = true}};
        case Answer::TheScroll:
            // The scroll's frames and the one the next stage's start crosses: the graphics program's own, battle time
            // stopped (BtlGfx_0c :135) and no clock called on any of them.
            return std::vector<Frame>(static_cast<std::size_t>(battle::kFramesFromTheScrollToTheNextStage),
                                      Frame{.clockCalled = false});
        case Answer::AScript:
            return frames_->scriptFrames(underWay_.script, underWay_.time);
        case Answer::TheCelebration: {
            std::vector<Frame> frames = frames_->celebrationMenuFrames();
            if (underWay_.fanfare) {
                for (const std::vector<Frame>& part : {frames_->celebrationFanfareFrames(),
                                                       frames_->scriptFrames(underWay_.script, ScriptTime::Stopped)}) {
                    frames.insert(frames.end(), part.begin(), part.end());
                }
            }
            return frames;
        }
    }
    return {};
}

void Battle::takeTheScript(const GraphicsCall& call) {
    const std::vector<ScriptCommandRead> script = scriptAsItStands(call);
    hooks_.scriptRead(script);
    toggleTheRowsTheScriptWalks(script);
    layTheBackgroundTheScriptChanges(script);
    const std::vector<std::uint8_t> queue = readBytes(kQueue, kScriptQueueSpan);
    const bool formationChange = queue.front() == kFinalBattleScrollCommand;
    underWay_.script = scripts_++;
    underWay_.time = scrolling_               ? ScriptTime::StoppedThenRunning
                     : scriptStopsTime(queue) ? ScriptTime::Stopped
                                              : ScriptTime::Running;
    // The script that follows the final battle's scroll plays the scroll with time stopped, sets the next stage up,
    // and starts the party's running and battle time again (_c19275 :22102-22104) before the monsters' exit and
    // entry. The command whose second byte has bit 7 is the final battle's next stage (:22121-22124).
    underWay_.scrollEndsPending = scrolling_;
    underWay_.nextStage = formationChange && (queue[1] & kNextStageBit) != 0;
    underWay_.formationChangePending = formationChange;
    underWay_.monstersShown = queue[kMonstersShownByte];
}

void Battle::layWhatComesBeforeTheScriptsFrame(const Frame& frame) {
    // The scroll's frames are the script's first, with time stopped: the first frame with the clock, or the tail's
    // first, follows the scroll's end.
    if (underWay_.scrollEndsPending && (frame.clockCalled || frame.refreshesALook)) {
        if (underWay_.nextStage) {
            layTheNextStage();
        }
        runningStopped_ = false;
        scrolling_ = false;
        underWay_.scrollEndsPending = false;
        underWay_.nextStage = false;
    }
    // A formation change, the final battle's next stage among them (GfxCmd_12 :22118-22167): its lay comes as the
    // monsters' entry ends (:22166), before the script's tail (:22413-22418). A formation change inside a battle is
    // the same command without the bit.
    if (underWay_.formationChangePending && frame.refreshesALook) {
        if (underWay_.nextStage) {
            layTheNextStage();
        }
        layTheFormationChange(underWay_.monstersShown);
        underWay_.formationChangePending = false;
        underWay_.nextStage = false;
    }
}

void Battle::layTheNextStage() {
    // It steps the background shown to the next tier (_c19275 :22044), sets the scene up again, works the HUD's lines
    // out again and loads the party's sheets again (:22093, _c10076 :157-165) before the change's own lay.
    writeByte(kBackgroundShown, static_cast<std::uint8_t>(readByte(kBackgroundShown) + 1));
    layTheMonsters();
    routines_.initCharMenuOrder(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
    loadThePartysSheets();
}

bool Battle::runTheCommandsRoutine(const GraphicsCall& call) {
    // The handlers are entered as the graphics program's entry leaves them: the slot's place in its table in X, the
    // accumulator narrow and the index registers wide.
    const std::uint8_t slot = graphics::slotOf(call.command);
    const auto tableIndex = static_cast<std::uint16_t>(slot * 2);
    switch (slot) {
        case kAddItemObtained:
            routines_.addItemObtained(tableIndex, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
            return true;
        case kMergeItemsObtained:
            routines_.mergeItemsObtained(tableIndex, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
            return true;
        case kMenuQueuePosition:
            return false;
        default:
            // Every other command waits on the screen or the sound, or does nothing on a parked machine.
            return true;
    }
}

void Battle::layWhatTheInterruptLeavesAtTheWait(const GraphicsCall& call, bool theLoopsWait) {
    layTheInterruptsFrameAtAWait(static_cast<std::uint16_t>(call.stackPointer - kGraphicsProgramBytesToTheWait),
                                 theLoopsWait ? std::optional<RegistersAtTheLoopsCall>{RegistersAtTheLoopsCall{
                                                    .y = call.y, .status = call.status}}
                                              : std::nullopt);
}

void Battle::layTheInterruptsFrameAtAWait(std::uint16_t waitStackPointer,
                                          std::optional<RegistersAtTheLoopsCall> loopsCall) {
    // The frame lies from the wait's stack pointer down; the bytes it holds that are not known (the program counter
    // always, the statuses and Y away from the loop's wait) are left as the machine holds them.
    constexpr std::uint16_t kFrameBytes = 16;
    for (std::uint16_t below = 0; below < kFrameBytes && below <= waitStackPointer; ++below) {
        const std::uint32_t cell = kWorkRam + waitStackPointer - below;
        if (theInterruptLeavesAByteThere(cell, waitStackPointer, loopsCall)) {
            writeByte(cell, byteTheInterruptLeaves(cell, waitStackPointer, loopsCall));
        }
    }
    // The frame's own work, when it pushes as deep, writes the byte after the interrupt has: as far below a loop frame
    // wait as $15DB lies below the loop's own, and at $15DB at a wrap-up's.
    if (handedBelowTheRecords_) {
        constexpr auto kHandedByteBelowTheLoopsWait =
            static_cast<std::uint16_t>(kLoopsFrameWaitStackPointer - (kBelowTheRecordsActor & 0xFFFF));
        writeByte(loopsCall ? kWorkRam + waitStackPointer - kHandedByteBelowTheLoopsWait : kBelowTheRecordsActor,
                  *handedBelowTheRecords_);
    }
}

std::vector<ScriptCommandRead> Battle::scriptAsItStands(const GraphicsCall& call) {
    const std::vector<std::uint8_t> queue = readBytes(kQueue, kScriptQueueSpan);
    const std::vector<std::uint8_t> blocks = readBytes(kParamsBlocks, kParamsBlocksSpan);
    const std::vector<std::uint8_t> numerals = readBytes(kNumeralBuffer, kNumeralBuffersSpan);
    ScriptBytes bytes{.queue = queue, .paramsBlocks = blocks, .numeralBuffers = numerals};
    std::copy_n(call.messageVariables.begin(), bytes.messageVariables.size(), bytes.messageVariables.begin());
    return readScript(bytes);
}

void Battle::runFrame(const Frame& frame, FrameWait wait, const FrameSource* source) {
    if (source != nullptr ? source->countdownRunsOutAt() == framesRun_ : frame.countdownRunsOut) {
        writeByte(kFieldTimerFlags, static_cast<std::uint8_t>(readByte(kFieldTimerFlags) | kCountdownRanOutBit));
    }
    countTheVanishFade();
    // The interrupt's body (BattleNMI btlgfx_main.asm:1603-1617, :1751): the party running or not, the
    // frame counter steps, and the play clock's frames. Of what it pushes (:1630-1638) the battle reads one byte,
    // the direct page's high byte, which the loop's frame wait lays (take()).
    const bool runningDisabled = (readByte(kFormationAudioFlags) & kRunningDisabledBit) != 0;
    const bool partyRuns =
        source != nullptr ? source->partyRuns(framesRun_, runningDisabled, runningStopped_, frame) : frame.partyRuns;
    writeByte(kPartyRunning, partyRuns ? kPartyRunsByte : 0);
    writeByte(kFrameCounter, static_cast<std::uint8_t>(readByte(kFrameCounter) + 1));
    std::uint8_t played = readByte(kPlayClockFrames);
    if (played == kPlayClockFramesPerSecond) {
        played = 0;
    }
    writeByte(kPlayClockFrames, static_cast<std::uint8_t>(played + 1));
    // The facings the graphics program hands over on every frame wait, just before it calls the clock.
    if (const std::optional<std::uint16_t> facings = source != nullptr ? source->facingsOn(framesRun_) : frame.facings) {
        writeWord(kFacingRight, *facings);
    }
    ++framesRun_;
    // A whole frame of the graphics program — the battle's own frame wait, or one of a script's tail — refreshes
    // a party slot's look once the frame has passed and before the clock (BtlGfx_01 :394-404). At the loop's frame
    // wait the refresh and the clock run on the loop's frame, so that what their pushes leave at $15DB is the real
    // machine's (FieldStack::runTheFrameWork()).
    if (wait == FrameWait::TheLoops) {
        routines_.copyStatusesForGraphics(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
        stack_.runTheFrameWork(stack_.frameWorkOnTheLoopsFrame(*loopsWaitCall_, returnBytes(kRefreshALookCall), kRefreshALook,
                                                                kBtlGfx01AfterTheLooksKey),
                               kWideIndexStatus);
    } else if (wait == FrameWait::TheBattles || frame.refreshesALook) {
        refreshALook();
    }
    if (frame.clockCalled) {
        // The clock is the battle program's: its reads and writes are the battle's, not the answer's.
        hooks_.clockRuns(true);
        if (wait == FrameWait::TheLoops) {
            clockOnTheLoopsFrame_ = true;
            stack_.runTheFrameWork(stack_.frameWorkOnTheLoopsFrame(*loopsWaitCall_, longReturnBytes(kBtlGfx01ClockCall),
                                                                    kUpdateBattleTimeExt, kBtlGfx01AfterTheClockKey),
                                   kByteWideStatus);
            clockOnTheLoopsFrame_ = false;
        } else {
            routines_.updateBattleTime(0, kByteWideStatus, kBattleDataBank, kBattleDirectPage);
        }
        hooks_.clockRuns(false);
    }
}

void Battle::writeByte(std::uint32_t at, std::uint8_t value) {
    const std::array<std::uint8_t, 1> bytes{value};
    writeBytes(at, bytes);
}

void Battle::writeWord(std::uint32_t at, std::uint16_t value) {
    const std::array<std::uint8_t, 2> bytes{static_cast<std::uint8_t>(value & 0xFF),
                                            static_cast<std::uint8_t>(value >> 8)};
    writeBytes(at, bytes);
}

void Battle::writeBytes(std::uint32_t at, std::span<const std::uint8_t> bytes) {
    cells_.write(at, bytes, CellWrite::State);
}

std::uint8_t Battle::readByte(std::uint32_t at) { return readBytes(at, 1)[0]; }

std::uint16_t Battle::readWord(std::uint32_t at) {
    const std::vector<std::uint8_t> bytes = readBytes(at, 2);
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

std::vector<std::uint8_t> Battle::readBytes(std::uint32_t at, std::uint32_t count) {
    return vm_.read(retropp::MemoryRegion{.at = at, .size = count});
}

}  // namespace ostinato::cartridge
