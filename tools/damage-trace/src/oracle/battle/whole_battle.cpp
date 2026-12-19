// The cartridge's battle program run whole, a loop step at a time, with the graphics program's frames
// run as the scenario's model spends them.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/battler_set.h"
#include "data/attack_animations.h"
#include "data/battle_gfx_tables.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"

#include "battle/battle_script.h"

#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/menu_queue.h"
#include "cartridge/cells/battle/shown_party.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "oracle/battle/script_read.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::trace {

using namespace cartridge::cells;
using namespace cartridge::routines;

namespace {

// The play clock's frames run 1 to 60: a frame that finds 60 sets 0, then steps (IncGameTime
// menu/menu_common.asm:3488-3519).
constexpr std::uint8_t kPlayClockFramesPerSecond = 60;

// The level-up loop names the party slot being leveled in the message's second variable before it checks the
// slot's record (`tya; lsr; sta $2f38`, battle/battle_main.asm:15426-15428).
constexpr std::uint32_t kSlotBeingLeveled = kMessageAmount;
// A byte with bit 7 set: an esper byte for no esper, a bonus byte for no bonus. Each is skipped before its
// table is read (:15776, :15783).
constexpr std::uint8_t kNoneBit = 0x80;

// A formation change's fourth byte, the monsters it shows (GfxCmd_12 :22128-22130).
constexpr std::size_t kMonstersShownByte = 3;

// The escapes a whole battle arms for its stops, and the jumps they arm.
constexpr std::array<const char*, 3> kIndexKeys{kLevelUpBonusIndexKey, kCommandIndexKey, kAttacksCommandIndexKey};
constexpr std::array<const char*, 3> kStopKeys{kLevelUpBonusJumpKey, kCommandJumpKey, kAttacksCommandJumpKey};

}  // namespace

WholeBattleResult DamageOracle::wholeBattle(const BattleScenario& scenario, std::span<const std::uint16_t> facings) {
    writeStartScenario(scenario.start);
    return runWholeBattle(scenario.model, scenario.firstStep, scenario.frameCap, false, facings,
                          scenario.cartridgeWrites);
}

WholeBattleResult DamageOracle::wholeBattleAsItStands(const PresentationModel& model, std::uint64_t frameCap) {
    return runWholeBattle(model, FirstStepLaid{}, frameCap, false);
}

WholeBattleResult DamageOracle::wholeBattleInOneCall(const BattleScenario& scenario) {
    writeStartScenario(scenario.start);
    return runWholeBattle(scenario.model, scenario.firstStep, scenario.frameCap, true);
}

WholeBattleResult DamageOracle::runWholeBattle(const PresentationModel& model, const FirstStepLaid& firstStep,
                                               std::uint64_t frameCap, bool inOneCall,
                                               std::span<const std::uint16_t> facings,
                                               std::span<const StepCellWrite> cartridgeWrites) {
    if (monsterSprites_ == nullptr) {
        throw std::logic_error("a whole battle needs the monsters' sprites (DamageOracle::useMonsterSprites)");
    }
    whole_.emplace();
    whole_->model = model;
    whole_->facings.assign(facings.begin(), facings.end());
    whole_->cartridgeWrites.assign(cartridgeWrites.begin(), cartridgeWrites.end());
    whole_->firstStep = firstStep;
    whole_->frameCap = frameCap;
    whole_->inOneCall = inOneCall;
    const WriteBackResult before = readWriteBack();
    whole_->result.veldtBattlesBefore = before.veldtBattles;
    whole_->result.fieldDirectPageBefore = *before.fieldDirectPage;
    writtenSincePoint_.clear();
    writtenBeyond_.clear();
    graphicsCalls_.clear();
    soundCalls_.clear();
    unansweredGraphics_.reset();
    keepTheStackPages();
    machine_.escapes()[kGraphicsKey].armed(true);
    machine_.escapes()[kSoundKey].armed(true);
    machine_.escapes()[kLoopFrameWaitKey].armed(true);
    machine_.escapes()[kBattleClosedKey].armed(true);
    machine_.escapes()[kTargetsCopyKey].armed(true);
    targetsCopy_ = TargetsCopy{};
    machine_.escapes()[kMagicEventUndodgeableKey].armed(true);
    magicEventUndodgeablePending_ = false;
    for (const char* key : kIndexKeys) {
        machine_.escapes()[key].armed(true);
    }
    stopArmed_.reset();
    if (!beyondArmed_) {
        machine_.watches()[kBeyondKey].armed(true);
        beyondArmed_ = true;
    }
    // A step that does not come back round to the loop's head or close the battle was abandoned at the
    // engine's guard on a bound call: the battle goes no further.
    bool abandoned = false;
    // The field's call of the battle, on the field's stack: in one call to BattleMain's last instruction, or a
    // loop step a call, each from the loop's head the last one ended at.
    call([&] {
        runOnTheFieldsStack([&] {
            if (inOneCall) {
                stepOnTheFieldsStack();
                whole_->result.ended = !graphicsCalls_.empty() && graphicsCalls_.back().command == kCloseBattle;
                abandoned = !whole_->result.ended && !whole_->result.stoppedPastATable;
                return;
            }
            while (!whole_->closed) {
                machine_.escapes()[kLoopHeadKey].armed(false);
                whole_->stepEnded = false;
                stepOnTheFieldsStack();
                if (!whole_->stepEnded) {
                    abandoned = true;
                    break;
                }
            }
        });
    });
    machine_.escapes()[kGraphicsKey].armed(false);
    machine_.escapes()[kSoundKey].armed(false);
    machine_.escapes()[kLoopFrameWaitKey].armed(false);
    machine_.escapes()[kLoopHeadKey].armed(false);
    machine_.escapes()[kBattleClosedKey].armed(false);
    machine_.escapes()[kTargetsCopyKey].armed(false);
    machine_.escapes()[kMagicEventUndodgeableKey].armed(false);
    // A stop stays armed through its own answer: the core reads what stands at the escape once the answer has run.
    for (const char* key : kIndexKeys) {
        machine_.escapes()[key].armed(false);
    }
    for (const char* key : kStopKeys) {
        machine_.escapes()[key].armed(false);
    }
    stopArmed_.reset();
    WholeBattleResult result = std::move(whole_->result);
    whole_.reset();
    result.calls = graphicsCalls_;
    result.soundCalls = soundCalls_;
    result.kept = readWriteBack();
    result.itemsObtainedTail = readItemsObtainedTail();
    if (inOneCall) {
        const std::vector<std::uint8_t> cells =
            machine_.read(retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(result.endCells.size())});
        std::copy(cells.begin(), cells.end(), result.endCells.begin());
        return result;
    }
    if (abandoned) {
        throw std::runtime_error("a loop step of the battle did not come back to the loop's head: the engine's "
                                 "guard on a bound call ended it at step " +
                                 std::to_string(result.steps.size()));
    }
    if (unansweredGraphics_) {
        throw std::runtime_error("the battle called graphics command " + std::to_string(*unansweredGraphics_) +
                                 ", which the oracle has no answer for");
    }
    return result;
}

void DamageOracle::answerInWholeBattle(const GraphicsCall& call) {
    WholeBattleRun& run = *whole_;
    if (call.command == kOpenBattleScene) {
        answerTheOpening();
        // The opening's frames, which the start's answer runs none of.
        for (const Frame frame : run.model.openingFrames()) {
            runFrame(frame);
        }
        return;
    }
    // The loop's frame wait (:72-73): every path back to the loop's head passes it first. The cells are
    // read before its frame runs, and in a stepped battle the loop's head answers from here on.
    if (run.atFrameWait && call.command == kOneFrame) {
        run.atFrameWait = false;
        if (run.result.steps.empty()) {
            // The start's own read-set: everything it read before writing, up to its first frame wait.
            run.result.unwrittenReads = unwrittenReads();
            writeFirstStep(run.firstStep);
        }
        CartridgeStep step = std::move(run.pending);
        run.pending = CartridgeStep{};
        const std::vector<std::uint8_t> cells =
            machine_.read(retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(step.cells.size())});
        std::copy(cells.begin(), cells.end(), step.cells.begin());
        step.pastTheRecords = pastTheRecordsAsTheyStand();
        step.looks = looksAsTheyStand();
        step.shownParty = shownPartyAsItStands();
        step.frame = run.result.frames;
        step.firstCall = graphicsCalls_.size() - 1;
        run.result.steps.push_back(std::move(step));
        writtenSincePoint_.clear();
        for (const StepCellWrite& write : run.cartridgeWrites) {
            if (write.step + 1 == run.result.steps.size()) {
                writeBytes(retropp::MemoryRegion{.at = write.at, .size = static_cast<std::uint32_t>(write.bytes.size())},
                           write.bytes);
            }
        }
        if (!run.inOneCall) {
            machine_.escapes()[kLoopHeadKey].armed(true);
        }
        if (run.result.frames >= run.frameCap && !run.result.timedOut) {
            // Past the frame cap: the cartridge's own event 4 ends the battle at the loop's end check.
            run.result.timedOut = true;
            writeByte(kEndOfBattleEventsOn, kEventsOnByte);
            writeByte(kEndOfBattleEvent, kEndTheBattleNow);
        }
        // The interrupt that ends this wait leaves one byte of its frame at $15DB, the actor of the record below
        // the first, which the loop's next equipment refresh reads for a slot with no record index.
        if (call.stackPointer != kLoopsFrameWaitStackPointer + kGraphicsProgramBytesToTheWait) {
            throw std::logic_error("the loop's frame wait called the graphics program with its stack pointer at $" +
                                   std::to_string(call.stackPointer) + ", where the loop's frame does not end");
        }
        layWhatTheInterruptLeavesAtTheWait(call);
        runFrame(Frame{.clockCalled = true}, FrameWait::TheLoops);
        // What stands at $15DB once the frame's work is done, which the step's refresh reads.
        run.result.steps.back().actorLeftBelowTheRecords = readByte(kBelowTheRecordsActor);
        return;
    }
    // The wrap-up's frame waits (:12076-12080): the same routine as the loop's, a frame with the clock
    // whoever asks (BtlGfx_01 btlgfx_main.asm:392-409), whose interrupt leaves its byte at $15DB at the
    // wrap-up's depth.
    if (call.command == kOneFrame) {
        layWhatTheInterruptLeavesAtTheWait(call);
        runFrame(Frame{.clockCalled = true}, FrameWait::TheBattles);
        return;
    }
    // A menu opening the clock makes on the loop's frame (BtlGfx_02 btlgfx_main.asm:463-486), unless the guard holds
    // it back (:464-465): BtlGfx_02's call of the menu queue update and that update's last call of _c102b2 (:481,
    // :513) leave their returns below the graphics call, the second's high byte at $15DB. A member queued already
    // never reaches this route. Outside the loop's frame the next wait's interrupt covers what they leave.
    if (call.command == kOpenMenu && run.clockOnTheLoopsFrame && readByte(kMenuQueueGuard) == 0) {
        std::uint16_t at = call.stackPointer;
        for (const std::uint8_t byte : frameOf({returnBytes(kBtlGfx02MenuQueueCall), returnBytes(kMenuQueueUpdateSlotCall)})) {
            writeByte(kWorkRam + at--, byte);
        }
        return;
    }
    if (call.command == kPlayBattleScript) {
        const std::vector<ScriptCommandRead>& script = run.result.scripts[graphicsCalls_.size() - 1] =
            scriptAsItStands(call);
        toggleTheRowsTheScriptWalks(script);
        layTheBackgroundTheScriptChanges(script);
        const std::vector<std::uint8_t> queue = machine_.read(retropp::MemoryRegion{.at = kQueue, .size = kScriptQueueSpan});
        const bool formationChange = queue.front() == kFinalBattleScrollCommand;
        const bool nextStage = formationChange && (queue[1] & kNextStageBit) != 0;
        const ScriptTime time = run.scrolling           ? ScriptTime::StoppedThenRunning
                                : scriptStopsTime(queue) ? ScriptTime::Stopped
                                                         : ScriptTime::Running;
        const std::vector<Frame> frames = run.model.scriptFrames(run.scripts++, time);
        const auto tail = frames.end() - battle::kScriptTailFrames;
        auto frame = frames.begin();
        // The command whose second byte has bit 7 is the final battle's next stage (:22121-22124): it steps the
        // background shown to the next tier (_c19275 :22044), sets the scene up again, works the HUD's lines out
        // again and loads the party's sheets again (:22093, _c10076 :157-165) before the change's own lay.
        const auto layTheNextStage = [&] {
            writeByte(kBackgroundShown, static_cast<std::uint8_t>(readByte(kBackgroundShown) + 1));
            layTheMonsters();
            routines_.initCharMenuOrder(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
            loadThePartysSheets();
        };
        // The script that follows the final battle's scroll plays the scroll with time stopped, sets the next
        // stage up, and starts the party's running and battle time again (_c19275 :22102-22104) before the
        // monsters' exit and entry.
        const bool scrolled = run.scrolling;
        if (scrolled) {
            for (; frame != tail && !frame->clockCalled; ++frame) {
                runFrame(*frame);
            }
            if (nextStage) {
                layTheNextStage();
            }
            run.runningStopped = false;
            run.scrolling = false;
        }
        for (; frame != tail; ++frame) {
            runFrame(*frame);
        }
        // A formation change, the final battle's next stage among them (GfxCmd_12 :22118-22167): its lay comes as
        // the monsters' entry ends (:22166). A formation change inside a battle is the same command without the bit.
        if (formationChange) {
            if (nextStage && !scrolled) {
                layTheNextStage();
            }
            layTheFormationChange(queue[kMonstersShownByte]);
        }
        // The script's tail (:22413-22418).
        for (; frame != frames.end(); ++frame) {
            runFrame(*frame);
        }
        return;
    }
    // The celebration (BtlGfx_08 :243-274): the party's running stops for the rest of the battle (:245),
    // the menus close with the clock called (:246), and, unless the fanfare is off (:248-250), two frames
    // pass with the clock called (:257-258), then battle event 1 plays — a script's own frames with time
    // stopped, then its tail (:273, G:38208-38237, G:22413-22418).
    if (call.command == kVictory) {
        run.runningStopped = true;
        for (const Frame frame : run.model.celebrationMenuFrames()) {
            runFrame(frame);
        }
        if ((readByte(kFormationFlags) & kFanfareOffBit) == 0) {
            for (const Frame frame : run.model.celebrationFanfareFrames()) {
                runFrame(frame);
            }
            for (const Frame frame : run.model.scriptFrames(run.scripts++, ScriptTime::Stopped)) {
                runFrame(frame);
            }
        }
        return;
    }
    // The final battle's scroll (BtlGfx_0c :120-149) stops battle time (:135) and the party's running (:137)
    // until the scroll has played, partway through the script that follows it (_c19275 :22102-22104).
    if (call.command == kScrollFinalBattle) {
        run.runningStopped = true;
        run.scrolling = true;
        // Its last lines zero $6178-$6235, the four slots' vanish counts among them (:144-148).
        cutTheVanishFades();
    }
}

void DamageOracle::toggleTheRowsTheScriptWalks(std::span<const ScriptCommandRead> script) {
    const auto toggleTheRow = [&](int position) {
        const std::uint32_t row = kPartyBlock + static_cast<std::uint32_t>(position) * kPartyBlockBytes + kPartyBlockRow;
        writeByte(row, static_cast<std::uint8_t>(readByte(row) ^ kPartyBlockBackRow));
    };
    for (const ScriptCommandRead& read : script) {
        const auto* animation = read.command ? std::get_if<battle::AttackAnimation>(&*read.command) : nullptr;
        if (animation == nullptr) {
            continue;
        }
        const auto* command = std::get_if<BattleCommandId>(&animation->what);
        const battle::AttackAnimationParams& params = animation->params;
        if (command == nullptr || *command == battle::kNothingShown) {
            continue;
        }
        // The Row command's animation walks its attacker; a monster attacker walks nowhere and writes nothing
        // (CmdAnim_14 :27184-27197).
        if (*command == BattleCommandId::ROW) {
            if (!params.attackerIsMonster && params.attacker.isCharacter()) {
                toggleTheRow(params.attacker.position());
            }
            continue;
        }
        // R. Polarity's animation runs a thread for each target in the aimed word, the reflect script for one it bounced
        // off and the shield script for a block of type 3 in its place (InitAnim :25747-25767); its script's $80/$54
        // toggles the row of the thread's target when that is a party member (:30661-30673).
        if (!animationWalksTheTargetsToTheOtherRow(animation->attack)) {
            continue;
        }
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::BattlerSlot member = battle::BattlerSlot::character(position);
            if (params.targets.has(member) && !params.reflectedOff.has(member) &&
                params.blocks[static_cast<std::size_t>(position)] != battle::BlockShown::Shield) {
                toggleTheRow(position);
            }
        }
    }
}

void DamageOracle::layTheBackgroundTheScriptChanges(std::span<const ScriptCommandRead> script) {
    for (const ScriptCommandRead& read : script) {
        const auto* animation = read.command ? std::get_if<battle::AttackAnimation>(&*read.command) : nullptr;
        const auto* command = animation != nullptr ? std::get_if<BattleCommandId>(&animation->what) : nullptr;
        if (command == nullptr || *command != BattleCommandId::DANCE || !animation->newBackground) {
            continue;
        }
        // The dance's fourth byte, not $FF (the decode leaves newBackground empty for $FF), laid unless the
        // cartridge's run keeps the background shown as it stands, read at its byte past the table too (CmdAnim_13
        // :27730-27738).
        const auto shown = static_cast<BattleBackgroundId>(readByte(kBackgroundShown));
        if (!danceKeepsBackground(danceKeptRunOf(cartridge_), shown)) {
            writeByte(kBackgroundShown, static_cast<std::uint8_t>(*animation->newBackground));
        }
    }
}

void DamageOracle::runFrame(Frame frame, FrameWait wait) {
    WholeBattleRun& run = *whole_;
    if (run.model.timerRunsOutAt == run.result.frames) {
        writeByte(kFieldTimerFlags, static_cast<std::uint8_t>(readByte(kFieldTimerFlags) | kCountdownRanOutBit));
    }
    countTheVanishFade();
    // The interrupt's body (BattleNMI btlgfx_main.asm:1603-1617, :1751): the party running or not, the
    // frame counter steps, and the play clock's frames. Of what it pushes (:1630-1638) the battle reads one byte,
    // the direct page's high byte, which the loop's frame wait lays (answerInWholeBattle()).
    const bool runningDisabled = (readByte(kFormationAudioFlags) & kRunningDisabledBit) != 0;
    writeByte(kPartyRunning,
              run.model.partyRuns(run.result.frames, runningDisabled, run.runningStopped, frame) ? kPartyRunsByte : 0);
    writeByte(kFrameCounter, static_cast<std::uint8_t>(readByte(kFrameCounter) + 1));
    std::uint8_t played = readByte(kPlayClockFrames);
    if (played == kPlayClockFramesPerSecond) {
        played = 0;
    }
    writeByte(kPlayClockFrames, static_cast<std::uint8_t>(played + 1));
    // The facings the graphics program hands over on every frame wait, just before it calls the clock.
    if (!run.facings.empty()) {
        writeWord(kFacingRight, run.facings[std::min<std::size_t>(run.result.frames, run.facings.size() - 1)]);
    }
    ++run.result.frames;
    // A whole frame of the graphics program — the battle's own frame wait, or one of a script's tail — refreshes
    // a party slot's look once the frame has passed and before the clock (BtlGfx_01 :394-404). At the loop's frame
    // wait the refresh and the clock run on the loop's frame, so that what their pushes leave at $15DB is the real
    // machine's (runTheFrameWork()).
    if (wait == FrameWait::TheLoops) {
        routines_.copyStatusesForGraphics(0, kWideIndexStatus, kBattleDataBank, kBattleDirectPage);
        runTheFrameWork(frameWorkOnTheLoopsFrame(returnBytes(kRefreshALookCall), kRefreshALook, kBtlGfx01AfterTheLooksKey),
                        kWideIndexStatus);
    } else if (wait == FrameWait::TheBattles || frame.refreshesALook) {
        refreshALook();
    }
    if (frame.clockCalled) {
        // The clock is the battle program's: its reads and writes are the battle's, not the answer's.
        const bool wasAnswering = std::exchange(answering_, false);
        if (wait == FrameWait::TheLoops) {
            run.clockOnTheLoopsFrame = true;
            runTheFrameWork(
                frameWorkOnTheLoopsFrame(longReturnBytes(kBtlGfx01ClockCall), kUpdateBattleTimeExt, kBtlGfx01AfterTheClockKey),
                kByteWideStatus);
            run.clockOnTheLoopsFrame = false;
        } else {
            routines_.updateBattleTime(0, kByteWideStatus, kBattleDataBank, kBattleDirectPage);
        }
        answering_ = wasAnswering;
    }
}

void DamageOracle::writeFirstStep(const FirstStepLaid& laid) {
    for (int index = 0; index < battle::kBattlerSlots; ++index) {
        const std::uint32_t at = cartridge::detail::slotIndex(battle::BattlerSlot::fromIndex(index));
        const StatusSet& added = laid.statusesAdded[static_cast<std::size_t>(index)];
        const std::array<std::uint32_t, 4> statusCells{kStatus12 + at, kStatus12 + at + 1, kStatus34 + at,
                                                       kStatus34 + at + 1};
        for (std::size_t byte = 0; byte < statusCells.size(); ++byte) {
            if (added.bytes[byte] != 0) {
                writeByte(statusCells[byte], static_cast<std::uint8_t>(readByte(statusCells[byte]) | added.bytes[byte]));
            }
        }
        // Muddled with what its set handler leaves (SetStatus_0d :11366-11383), as layFirstStep() lays it.
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
        if (added.has(StatusId::CONFUSE)) {
            const std::uint16_t mask = cartridge::detail::maskOf(battle::BattlerSet::of(slot));
            writeWord(kFlippedSet, static_cast<std::uint16_t>(readWord(kFlippedSet) | mask));
            if (slot.isCharacter()) {
                writeWord(kStatusChangedSet, static_cast<std::uint16_t>(readWord(kStatusChangedSet) | mask));
            }
        }
        if (const std::optional<std::uint16_t> hp = laid.hp[static_cast<std::size_t>(index)]) {
            writeWord(kHp + at, *hp);
        }
    }
    // A morph under way, as UpdateMorph leaves a member it has just morphed (:1679-1756), as layFirstStep()
    // lays it: the status, Morph traded for Revert in the member's commands, the member, the meter and its
    // speed; told to the presentation, the member's two status words copied for the graphics program as
    // UpdateCharGfxBuf copies them (:15269-15272).
    if (laid.morph) {
        const std::uint32_t at = cartridge::detail::slotIndex(laid.morph->member);
        const StatusSet morph = StatusSet::of(StatusId::MORPH);
        writeByte(kStatus34 + at, static_cast<std::uint8_t>(readByte(kStatus34 + at) | morph.bytes[2]));
        writeByte(kStatus34 + at + 1, static_cast<std::uint8_t>(readByte(kStatus34 + at + 1) | morph.bytes[3]));
        const std::uint32_t rows = kCommandMenus + at / 2 * kCommandMenuSize;
        for (std::uint32_t row = rows; row < rows + kCommandMenuSize; row += kCommandRowSize) {
            if (readByte(row) == static_cast<std::uint8_t>(BattleCommandId::MORPH)) {
                writeByte(row, static_cast<std::uint8_t>(BattleCommandId::REVERT));
            }
        }
        writeByte(kMorphedPartyMember, static_cast<std::uint8_t>(at));
        writeWord(kMorphMeter, laid.morph->counter);
        writeWord(kMorphCounterSpeed, laid.morph->speed);
        if (laid.morph->toldToThePresentation) {
            writeWord(kStatusesForTheGraphics12 + at, readWord(kStatus12 + at));
            writeWord(kStatusesForTheGraphics34 + at, readWord(kStatus34 + at));
        }
    }
    // A member's ATB gauge, the word the time update fills (_c211bb :2755-2763).
    if (laid.gauge) {
        writeWord(kGauge + cartridge::detail::slotIndex(laid.gauge->member), laid.gauge->counter);
    }
}

void DamageOracle::targetsCopyNext() {
    if (whole_ && !answering_) {
        targetsCopy_ = TargetsCopy{.stage = TargetsCopy::Stage::Reading};
    }
}

void DamageOracle::magicEventUndodgeableNext() {
    if ((whole_ || commandAfterARefresh_) && !answering_) {
        magicEventUndodgeablePending_ = true;
    }
}

void DamageOracle::reachedTheFrameWait() {
    if (whole_) {
        whole_->atFrameWait = true;
    }
}

std::vector<ScriptCommandRead> DamageOracle::scriptAsItStands(const GraphicsCall& call) {
    const std::vector<std::uint8_t> queue = machine_.read(retropp::MemoryRegion{.at = kQueue, .size = kScriptQueueSpan});
    const std::vector<std::uint8_t> blocks =
        machine_.read(retropp::MemoryRegion{.at = kParamsBlocks, .size = kParamsBlocksSpan});
    const std::vector<std::uint8_t> numerals =
        machine_.read(retropp::MemoryRegion{.at = kNumeralBuffer, .size = kNumeralBuffersSpan});
    ScriptBytes bytes{.queue = queue, .paramsBlocks = blocks, .numeralBuffers = numerals};
    std::copy_n(call.messageVariables.begin(), bytes.messageVariables.size(), bytes.messageVariables.begin());
    return readScript(bytes);
}

void DamageOracle::stepEnded(std::uint16_t stackPointer, bool closed) {
    if (!whole_) {
        return;
    }
    WholeBattleRun& run = *whole_;
    run.result.stackPointers.insert(stackPointer);
    run.stepEnded = true;
    if (closed) {
        run.closed = true;
        run.result.ended = true;
        const std::vector<std::uint8_t> cells = machine_.read(
            retropp::MemoryRegion{.at = kWorkRam, .size = static_cast<std::uint32_t>(run.result.endCells.size())});
        std::copy(cells.begin(), cells.end(), run.result.endCells.begin());
    }
}

void DamageOracle::indexAboutToBeTaken(PastATable where, const char* stopKey) {
    if (!whole_ || answering_) {
        return;
    }
    std::optional<std::uint8_t> past;
    switch (where) {
        case PastATable::LevelUpBonus: {
            // The leveled record's esper (`lda $161e,x` with the record's place in X, :15775), and its bonus byte
            // in the esper table (:15780-15782). A record a slot holds through no record is the one past the
            // records, its place $FFFF: the read crosses into bank $7F.
            const std::uint8_t slot = readByte(kSlotBeingLeveled);
            const std::uint16_t place = readWord(kRecordOffset + 2u * slot);
            const std::uint8_t esper = readByte(static_cast<std::uint32_t>(kCharacterRecords + place + kRecordEsper));
            if ((esper & kNoneBit) != 0) {
                return;
            }
            const std::uint8_t bonus = readByte(kEsperTable + esper * kEsperRowBytes + kEsperBonusByte);
            if ((bonus & kNoneBit) == 0 && bonus >= kLevelUpBonuses) {
                past = bonus;
            }
            break;
        }
        case PastATable::Command: {
            // The command doubled in the narrow index register (:3110-3112, :3325-3327).
            const std::uint8_t command = readByte(kCommand);
            if (static_cast<std::uint8_t>(command << 1) >= 2 * kCommandTableRows) {
                past = command;
            }
            break;
        }
    }
    if (past) {
        stopArmed_ = StoppedPastATable{.where = where, .index = *past};
        machine_.escapes()[stopKey].armed(true);
    }
}

std::uint16_t DamageOracle::stopPastATable(std::uint16_t stackPointer) {
    WholeBattleRun& run = *whole_;
    run.result.stoppedPastATable = stopArmed_;
    run.stepEnded = true;
    run.closed = true;
    return leaveTheStep(stackPointer);
}

}  // namespace ostinato::trace
