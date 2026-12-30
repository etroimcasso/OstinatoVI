// A recorded fight replayed through the port, replayRecording(): the start laid into the parked machine and read as a
// scenario, the port's BattleSim ticked once per run of the graphics program's interrupt with each run's facts read off
// the recording, the state compared at every loop step with the write-set and carried-read gates, the requests
// compared with the calls, and the write-back compared at the end.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <ostream>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

#include "battle/battle_core.h"
#include "battle/battle_hooks.h"
#include "battle/battle_requests.h"
#include "battle/battle_sim.h"
#include "battle/command_executor.h"
#include "battle/past_the_records.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/graphics_commands.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/read/records.h"
#include "cartridge/read/requests.h"
#include "cartridge/read/script.h"
#include "cartridge/routines.h"
#include "scenarios/battle/recording.h"
#include "scenarios/battle/whole_battle.h"
#include "trace/whole_parse.h"

namespace ostinato::trace {

namespace {

using namespace cartridge::cells;

constexpr std::uint32_t kFacings = kWorkRam + 0x2F50;
// The opening refreshes a look four times after the sheets load and once more on the loop's first wait's frame.
constexpr int kOpeningLooks = 5;

std::string named(const std::string& what, const std::string& lines) {
    return lines.empty() ? std::string{} : what + ":\n" + lines;
}

std::string requestDifferences(const std::vector<std::string>& port, const std::vector<std::string>& cartridge) {
    std::string lines;
    for (std::size_t i = 0; i < std::max(port.size(), cartridge.size()); ++i) {
        const std::string ours = i < port.size() ? port[i] : "nothing";
        const std::string theirs = i < cartridge.size() ? cartridge[i] : "nothing";
        if (ours != theirs) {
            lines += "request " + std::to_string(i) + ": port " + ours + " / cartridge " + theirs + "\n";
        }
    }
    return lines;
}

// The script a call played, read as the graphics program read it (cartridge::readScript()).
std::vector<ScriptCommandRead> scriptOf(const RecordedCall& call) {
    if (!call.script) {
        return {};
    }
    cartridge::ScriptBytes bytes{.queue = call.script->queue,
                                 .paramsBlocks = call.script->params,
                                 .numeralBuffers = call.script->numerals};
    std::copy_n(call.call.messageVariables.begin(), bytes.messageVariables.size(), bytes.messageVariables.begin());
    return cartridge::readScript(bytes);
}

// The calls from `first` to `last` (not reached) as the port's requests show them; in a battle's `end`, an item added
// once the wrap-up has merged the items obtained is merged at once and shows nothing (the ending check's rule).
std::vector<std::string> callsShown(const Recording& recording, std::size_t first, std::size_t last,
                                    const TextCorpus& text, bool end) {
    std::vector<std::string> shown;
    bool merged = false;
    for (std::size_t i = first; i < std::min(last, recording.calls.size()); ++i) {
        const RecordedCall& call = recording.calls[i];
        if (end && call.call.command == cartridge::graphics::kMergeItemsObtained) {
            merged = true;
        }
        if (end && merged && call.call.command == cartridge::graphics::kAddItemObtained) {
            continue;
        }
        const std::vector<ScriptCommandRead> script = scriptOf(call);
        if (const std::optional<std::string> shownCall = callShown(call.call, script, text)) {
            shown.push_back(*shownCall);
        }
    }
    return shown;
}

std::vector<std::string> requestsShownFrom(const std::vector<battle::BattleRequest>& requests, std::size_t first,
                                           const TextCorpus& text, bool won) {
    if (first >= requests.size()) {
        return {};
    }
    return requestsShown(std::span<const battle::BattleRequest>(requests).subspan(first), won, text);
}

}  // namespace

RecordingCheck DamageOracle::replayRecording(const Recording& recording, std::ostream* log) {
    const TextCorpus& corpus = text();
    RecordingCheck check;
    std::string& lines = check.differences;
    const auto note = [&](const std::string& line) {
        if (log != nullptr) {
            *log << line << '\n';
        }
    };

    // The start: the recording's cells laid into the parked machine and read as the field left them.
    restoreTheParkedMachine();
    for (const CellRun& run : recording.start) {
        writeBytes(retropp::MemoryRegion{.at = run.at, .size = static_cast<std::uint32_t>(run.bytes.size())}, run.bytes);
    }
    const StartScenario scenario = readStartScenario();
    const WriteBackResult before = readWriteBack();

    battle::BattleHooks hooks;
    battle::CommandExecutor executor{hooks, corpus, monsterSprites()};
    battle::BattleStart start = scenario.start;
    start.byteAboveRngPosition = scenario.byteAboveRngPosition;
    battle::BattleSim sim{start, scenario.cells.party, scenario.switches, corpus, monsterSprites(), executor};
    RecordedCells cells{recording.start};
    // The bytes past the records as the log last gave them, from the start's run on.
    std::array<std::uint8_t, 44> currentPast{};
    {
        const auto past = std::find_if(recording.start.begin(), recording.start.end(), [](const CellRun& run) {
            return run.at == kMaxHpHighByteBelowTheFirst;
        });
        if (past == recording.start.end()) {
            throw std::invalid_argument("the recording's start holds no run of the bytes past the records");
        }
        const std::vector<std::uint8_t>& bytes = past->bytes;
        const auto at = [&](std::uint32_t address) { return bytes.at(address - kMaxHpHighByteBelowTheFirst); };
        currentPast[0] = at(kMaxHpHighByteBelowTheFirst);
        currentPast[1] = at(kMaxMpHighByteBelowTheFirst);
        currentPast[2] = at(kWeaponBelowTheFirst);
        for (std::uint32_t i = 0; i < 37; ++i) {
            currentPast[3 + i] = at(kRecordForNoRecord + i);
        }
        for (std::uint32_t i = 0; i < 4; ++i) {
            currentPast[40 + i] = at(kUpperPlanesOfTheEquipmentRows + i);
        }
    }
    // A sheet's bytes past the records not yet handed to a tick.
    std::optional<std::array<std::uint8_t, 44>> pastToHand;
    std::vector<battle::BattleRequest> requests;
    std::size_t requestsAtTheLastStep = 0;
    std::size_t nextCall = 0;
    std::size_t nextWrite = 0;
    std::optional<battle::BattleState> lastStepState;
    BattleCells lastStepCells{};
    bool aStageStartsBeforeThisStep = false;
    bool returned = false;
    std::set<std::uint32_t> readsNotModeled;
    // The records the menu landed since the last step: their places' bytes hold the intake's reads of them.
    std::vector<RecordedRecord> landedSinceTheLastStep;
    // The battle menu window's flag as the recording last wrote it; none before its first `window` line.
    std::optional<bool> menuWindowOpen;
    // The frame of the last loop frame wait call: a return more than one frame after it is a wait the death fade's
    // frames ran inside.
    std::optional<std::uint64_t> loopsWaitCallFrame;

    const auto takeRequests = [&] {
        for (battle::BattleRequest& request : sim.takeRequests()) {
            if (std::holds_alternative<battle::ScrollFinalBattleBackground>(request)) {
                aStageStartsBeforeThisStep = true;
            }
            requests.push_back(std::move(request));
        }
    };
    takeRequests();

    for (const RecordedSpan& span : recording.spans) {
        for (const RecordedRead& read : span.reads) {
            if (!graphicsSideCellModeled(read.cell)) {
                readsNotModeled.insert(read.cell);
            }
        }
        check.looks += static_cast<int>(span.lookSlots.size());
        landedSinceTheLastStep.insert(landedSinceTheLastStep.end(), span.records.begin(), span.records.end());
        for (const RecordedPast& past : span.past) {
            currentPast = past.bytes;
            if (past.bySheet) {
                pastToHand = past.bytes;
            }
        }
        // The tool's writes landing before this frame, to the state and to the cells.
        while (nextWrite < recording.written.size() && recording.written[nextWrite].frame <= span.frame) {
            applyToolWrite(sim.state(), recording.written[nextWrite]);
            cells.apply(recording.written[nextWrite]);
            ++nextWrite;
        }
        if (!span.interruptRan) {
            continue;
        }
        if (!lines.empty() || returned) {
            break;
        }
        ++check.ticks;
        if (span.clocks > 1) {
            ++check.runsWithTwoClocks;
        }
        if (span.timeStop) {
            sim.state().timeStoppedByMenu = *span.timeStop != 0;
        }
        if (span.running) {
            sim.state().partyRunning = *span.running != 0;
        }
        // The window's flag as the recording last gave it, handed on every tick: the battle's own opening and closing
        // of it stand in for the window only where no host holds the window.
        if (span.menuWindow) {
            menuWindowOpen = *span.menuWindow != 0;
        }
        if (menuWindowOpen) {
            sim.state().menuWindowOpen = *menuWindowOpen;
        }
        if (span.step) {
            // The graphics side's cells of the step's window, applied before the tick so the port takes the menu's
            // writes whole: a trade that changes one byte of a record hands that byte alone.
            cells.apply(span.step->handed);
            takeHandedCells(sim.state(), span.step->handed, cells.cells());
        }
        // The port's idle tick runs a pass, or continues the pass it parked at a script or at a name update that drew
        // (BattleSim::tick(), stepBattle()): the ticks of the frames on which a call the port parks at returned — the
        // loop's wait, a script, the celebration, a name update's frame — are the idle ones. A call that spends a frame
        // and parks nothing in the port gives none.
        const bool aParkedCallReturned =
            span.bodyRuns && std::any_of(span.resumed.begin(), span.resumed.end(), [](std::uint8_t command) {
                return command == cartridge::graphics::kOneFrame || command == cartridge::graphics::kPlayBattleScript ||
                       command == cartridge::graphics::kVictory || command == cartridge::graphics::kRefreshMonsterNames;
            });
        battle::BattleInput input{.timeRunning = span.clocks > 0,
                                  .presentationIdle = aParkedCallReturned,
                                  .lookRefreshed = !span.lookSlots.empty()};
        for (const RecordedRecord& record : span.records) {
            if (const std::optional<battle::PlayerAction> action = cartridge::playerRecordOf(record.bytes)) {
                input.playerActions.push_back(*action);
            }
        }
        if (pastToHand) {
            input.pastTheRecords = pastTheRecordsOf(*pastToHand);
            pastToHand.reset();
        }
        if (span.sheetLoaded) {
            input.actorLeftBelowTheRecords = battle::kActorASheetLoadLeaves;
        }
        sim.tick(input);
        takeRequests();

        if (span.step) {
            const RecordedStep& step = *span.step;
            cells.apply(step.wrote);
            const std::string at = "step " + std::to_string(check.steps) + " (frame " + std::to_string(step.frame) + ")";
            // The wait this step's pass returned from, before this span's own wait call is seen below.
            const bool aFadeRan = loopsWaitCallFrame && span.frame > *loopsWaitCallFrame + 1;
            // The step's record is the state as the wait finds it: the first wait's with the loop's first advance made.
            battle::BattleState compared = sim.state();
            if (!sim.loopEntered()) {
                battle::enterTheLoop(compared);
            }
            // The calls of this step's window: from the one after the step before's wait to this step's wait.
            std::size_t waitCall = recording.calls.size();
            for (const std::size_t index : span.calls) {
                if (recording.calls[index].kind == CallKind::TheLoopsWait) {
                    waitCall = index;
                    loopsWaitCallFrame = recording.calls[index].frame;
                    break;
                }
            }
            lines += named(at + ", the requests before it",
                           requestDifferences(requestsShownFrom(requests, requestsAtTheLastStep, corpus, false),
                                              callsShown(recording, nextCall, waitCall, corpus, false)));
            lines += named(at, compareBattleState(compared, cells.cells()));
            lines += named(at + ", past the party's records",
                           differences(compared.pastTheRecords, pastTheRecordsOf(currentPast)));
            const std::uint16_t facings = static_cast<std::uint16_t>(cells.cells()[kFacings - kWorkRam] |
                                                                     cells.cells()[kFacings - kWorkRam + 1] << 8);
            if (facings != cartridge::detail::maskOf(compared.facingRight)) {
                char text[96];
                std::snprintf(text, sizeof text, "%s, the facings: port %04X cartridge %04X\n", at.c_str(),
                              cartridge::detail::maskOf(compared.facingRight), facings);
                lines += text;
            }
            // The byte below the records is compared except where the clock ran inside the graphics program's own
            // frame work, a nested frame wait about ten bytes deeper, whose clock's status byte stands at $15DB as the
            // refresh is entered: a menu window closing draws the names again before the loop's wait runs its look
            // step and its own clock, and a fallen monster's fade spends its frames inside the loop's wait, which then
            // returns more than one frame after its call. The port's presentation holds neither; both are counted.
            const bool aWindowClosed = !span.lookSlots.empty() && span.clocksBeforeTheLook > 0;
            if (span.below && aWindowClosed) {
                ++check.belowAtAWindowsClose;
            } else if (span.below && aFadeRan) {
                ++check.belowAfterAFade;
            } else if (span.below) {
                const std::uint8_t portsActor = compared.actorLeftBelowTheRecords.value_or(cartridge::byteTheInterruptLeaves(
                    kBelowTheRecordsActor, cartridge::routines::kLoopsFrameWaitStackPointer));
                if (portsActor != *span.below) {
                    char text[96];
                    std::snprintf(text, sizeof text, "%s, below the party's records: port %02X cartridge %02X\n",
                                  at.c_str(), portsActor, *span.below);
                    lines += text;
                }
            }
            std::set<std::uint32_t> written;
            for (const CellRun& run : step.wrote) {
                for (std::size_t i = 0; i < run.bytes.size(); ++i) {
                    written.insert(kWorkRam + run.at + static_cast<std::uint32_t>(i));
                }
            }
            lines += named(at + ", write-set gate", uncoveredWrites(compared, written, &cells.cells()));
            if (lastStepState) {
                std::vector<UnwrittenRead> carried;
                for (const CellRun& run : step.carried) {
                    for (std::size_t i = 0; i < run.bytes.size(); ++i) {
                        carried.push_back(
                            UnwrittenRead{.at = kWorkRam + run.at + static_cast<std::uint32_t>(i), .value = run.bytes[i]});
                    }
                }
                takeReadsHeldByTheLandedRecords(carried, landedSinceTheLastStep);
                lines += named(at + ", carried-read gate",
                               carriedReads(*lastStepState, carried, &lastStepCells,
                                            aStageStartsBeforeThisStep ? CarriedFrom::TheStart : CarriedFrom::AStep));
            }
            landedSinceTheLastStep.clear();
            note(at + (lines.empty() ? ": same" : ": differs"));
            lastStepState = compared;
            lastStepCells = cells.cells();
            aStageStartsBeforeThisStep = false;
            requestsAtTheLastStep = requests.size();
            nextCall = waitCall < recording.calls.size() ? waitCall + 1 : recording.calls.size();
            ++check.steps;
        }
        if (span.battleReturned) {
            returned = true;
        }
    }
    // The look refreshes the harness's model gives the same battle: the opening's, one for each frame wait, and four
    // for each script's tail, the celebration's event script among them.
    int scripts = 0;
    int waits = 0;
    for (const RecordedCall& call : recording.calls) {
        if (call.call.command == cartridge::graphics::kPlayBattleScript) {
            ++scripts;
        } else if (call.call.command == cartridge::graphics::kOneFrame) {
            ++waits;
        } else if (call.call.command == cartridge::graphics::kVictory) {
            for (const battle::BattleRequest& request : cartridge::requestsOf(call.call, {})) {
                if (const auto* script = std::get_if<battle::RunBattleScript>(&request);
                    script != nullptr && !battle::onlyAWait(*script)) {
                    ++scripts;
                }
            }
        }
    }
    check.looksTheModelRefreshes = kOpeningLooks + waits + battle::kScriptTailFrames * scripts;
    check.readsNotModeled.assign(readsNotModeled.begin(), readsNotModeled.end());
    check.requests = requests;
    if (!lines.empty()) {
        return check;
    }
    check.result = sim.result();
    const bool portClosed = sim.result().has_value();
    if (returned != portClosed) {
        lines += returned ? "the cartridge's battle returned to the field; the port's has not closed\n"
                          : "the port's battle closed; the recording's has not returned to the field\n";
        return check;
    }
    if (!returned) {
        return check;
    }
    // From the last step's wait to the close: the requests in order, a win's celebration as the one call shows it.
    const bool won = std::holds_alternative<battle::BattleWon>(sim.result()->outcome);
    lines += named("the requests from the last step to the close",
                   requestDifferences(requestsShownFrom(requests, requestsAtTheLastStep, corpus, won),
                                      callsShown(recording, nextCall, recording.calls.size(), corpus, true)));
    if (!lines.empty()) {
        return check;
    }
    // What the game keeps, read off the end's cells laid into the machine.
    for (const CellRun& run : recording.end) {
        writeBytes(retropp::MemoryRegion{.at = run.at, .size = static_cast<std::uint32_t>(run.bytes.size())}, run.bytes);
    }
    const WriteBackResult cartridge = readWriteBack();
    lines += named("what the game keeps",
                   differences(keptByThePort(*sim.result(), *before.fieldDirectPage, before.veldtBattles), cartridge));
    const battle::ItemsObtainedTail tail = readItemsObtainedTail();
    lines += named("the items obtained handed back", itemsObtainedTailDifferences(sim.result()->itemsObtainedTail, tail));
    return check;
}

}  // namespace ostinato::trace
