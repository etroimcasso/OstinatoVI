// A whole battle checked: the cartridge's against the port's, step by step — the state at each loop
// step's frame wait with the write-set and carried-read gates, the requests each step makes, and what the
// game keeps at the end.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "battle/battle_requests.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "battle/party_setup.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/cell_writers.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/frame/interrupt_frame.h"
#include "cartridge/read/write_back.h"
#include "cartridge/routines.h"

namespace ostinato::trace {

namespace {

std::string named(const std::string& what, const std::string& lines) {
    return lines.empty() ? std::string{} : what + ":\n" + lines;
}

std::string readLine(const char* what, const UnwrittenRead& read) {
    char text[96];
    std::snprintf(text, sizeof text, "%s $%02X:%04X (%02X)\n", what, (read.at >> 16) & 0xFF, read.at & 0xFFFF,
                  read.value);
    return text;
}

// The top of each of the stack's two pages, in hex from offset $E0: where the returns of the routines
// running sit.
std::string stackTops(const std::vector<std::uint8_t>& pages) {
    constexpr std::size_t kPage = 0x100;
    constexpr std::size_t kFrom = 0xE0;
    std::string text;
    for (std::size_t page = 0; page + kPage <= pages.size(); page += kPage) {
        text += page == 0 ? "" : " | ";
        for (std::size_t at = kFrom; at < kPage; ++at) {
            char byte[4];
            std::snprintf(byte, sizeof byte, "%02X ", pages[page + at]);
            text += byte;
        }
    }
    return text;
}

// The requests from `first` to `last` (none past the end) as each side shows them; on the port's side, a
// win's celebration as the cartridge shows it when `won`.
std::vector<std::string> portShown(const PortBattle& port, std::size_t first, std::size_t last, const TextCorpus& text,
                                   bool won = false) {
    const std::size_t end = std::min(last, port.requests.size());
    if (first >= end) {
        return {};
    }
    return requestsShown(std::span<const battle::BattleRequest>(port.requests).subspan(first, end - first), won, text);
}

// The graphics calls from `first` to `last` as the port's requests show them. In a battle's `end`, an item
// added once the wrap-up has merged the items obtained ($0A) — a drop, the colosseum's prize — is merged at
// once and shows only its message, as the ending's own check has it (guestCalls() in
// oracle/ending/ending.cpp): the port's end obtains and merges it with no request.
std::vector<std::string> cartridgeShown(const WholeBattleResult& cartridge, std::size_t first, std::size_t last,
                                        const TextCorpus& text, bool end = false) {
    std::vector<std::string> shown;
    bool merged = false;
    for (std::size_t i = first; i < std::min(last, cartridge.calls.size()); ++i) {
        const GraphicsCall& call = cartridge.calls[i];
        if (end && call.command == cartridge::graphics::kMergeItemsObtained) {
            merged = true;
        }
        if (end && merged && call.command == cartridge::graphics::kAddItemObtained) {
            continue;
        }
        const auto script = cartridge.scripts.find(i);
        const std::span<const ScriptCommandRead> played =
            script == cartridge.scripts.end() ? std::span<const ScriptCommandRead>{} : std::span{script->second};
        if (const std::optional<std::string> shownCall = callShown(call, played, text)) {
            shown.push_back(*shownCall);
        }
    }
    return shown;
}

// Every cell of $7E:0000-3FFF where the two sides' cells part, the first forty named, the rest counted. The stack's two
// pages are left out, as the state comparison leaves them out: each side's own returns lie there, and what the battle
// program reads of them ($15DB) is compared through the state.
std::string cellsDifferences(const BattleCells& port, const BattleCells& cartridge) {
    constexpr std::size_t kNamed = 40;
    constexpr std::size_t kResetStackPage = 0x0100;
    constexpr std::size_t kFieldStackPage = 0x1500;
    constexpr std::size_t kStackPageSize = 0x100;
    std::string lines;
    std::size_t differing = 0;
    for (std::size_t cell = 0; cell < port.size(); ++cell) {
        const bool onAStackPage = (cell >= kResetStackPage && cell < kResetStackPage + kStackPageSize) ||
                                  (cell >= kFieldStackPage && cell < kFieldStackPage + kStackPageSize);
        if (onAStackPage || port[cell] == cartridge[cell]) {
            continue;
        }
        if (differing++ < kNamed) {
            char text[64];
            std::snprintf(text, sizeof text, "$7E:%04zX: port %02X cartridge %02X\n", cell, port[cell], cartridge[cell]);
            lines += text;
        }
    }
    if (differing > kNamed) {
        lines += "... and " + std::to_string(differing - kNamed) + " more cells\n";
    }
    return lines;
}

const char* courseName(cartridge::HandedCourse course) {
    switch (course) {
        case cartridge::HandedCourse::Running: return "running";
        case cartridge::HandedCourse::Ended: return "ended";
        case cartridge::HandedCourse::Stalled: return "stalled";
        case cartridge::HandedCourse::Reset: return "reset";
    }
    return "?";
}

std::string jumpNamed(const battle::JumpPastATable& jump) {
    return std::string{jump.where == battle::PastATable::LevelUpBonus ? "a level up's bonus" : "a command"} + " " +
           std::to_string(jump.index);
}

// The first request made from the last loop frame wait on, on the port's side: its own last step's, or the run's last
// wait's once the battle was handed over.
std::size_t lastWaitsFirstRequest(const PortBattle& port) {
    if (!port.handedWaits.empty()) {
        return port.handedWaits.back().firstRequest;
    }
    return port.stepRequests.empty() ? 0 : port.stepRequests.back();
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

// Whether a final-battle stage starts between the frame wait of the step before `step` and its own: the
// stage's start runs InitBattle again inside that window (RestartBattle :63-64), so its reads are a
// start's.
bool aStageStartsBefore(const PortBattle& port, std::size_t step) {
    if (step == 0 || step >= port.stepRequests.size()) {
        return false;
    }
    const auto first = port.requests.begin() + static_cast<std::ptrdiff_t>(port.stepRequests[step - 1]);
    const auto last = port.requests.begin() + static_cast<std::ptrdiff_t>(port.stepRequests[step]);
    return std::any_of(first, last, [](const battle::BattleRequest& request) {
        return std::holds_alternative<battle::ScrollFinalBattleBackground>(request);
    });
}

}  // namespace

std::string DamageOracle::carriedTargetsCompared(const battle::BattleState& state,
                                                 const CartridgeStep& step) {
    if (step.cellsHoldingCarriedTargets.empty()) {
        return {};
    }
    const LaidState laid = layState(state, &step.cells);
    std::string lines;
    for (const std::uint32_t cell : step.cellsHoldingCarriedTargets) {
        if (!laid.cells.contains(cell) || comparedBits(laid, cell) == 0) {
            continue;
        }
        const std::uint32_t offset = cell - cartridge::cells::kActionTargets;
        const std::uint32_t word = offset & ~1u;
        char text[192];
        std::snprintf(text, sizeof text,
                      "slot %u, command $%02X: its targets' %s byte came from $B8 carried into the step "
                      "(CreateAction :12960-12961) and is compared\n",
                      word / 2, step.cells[cartridge::cells::kActionCommand + word - kWorkRam], (offset & 1u) != 0 ? "high" : "low");
        lines += text;
    }
    return lines;
}

BattleCheck DamageOracle::checkBattle(const BattleScenario& scenario,
                                      const std::function<PlayedAnswers(PlayedAnswers)>& handedToTheCartridge) {
    const TextCorpus& corpus = text();
    // The port's battle first: its facings and its player's answers are what the cartridge's frames are handed.
    PortBattle portRun = portBattle(scenario, corpus, monsterSprites(), characterSheetsOf(cartridge_));
    WholeBattleResult cartridgeRun = wholeBattle(
        scenario, portRun.facings, handedToTheCartridge ? handedToTheCartridge(portRun.played) : portRun.played);
    BattleCheck check{.differences = {},
                      .cartridge = std::move(cartridgeRun),
                      .port = std::move(portRun),
                      .landingReadsByHolder = {}};
    layer_.facingsHandedOver = true;
    layer_.byteAboveRngPosition = scenario.start.byteAboveRngPosition;
    struct HandBack {
        bool& handed;
        std::optional<std::uint8_t>& aboveRngPosition;
        ~HandBack() {
            handed = false;
            aboveRngPosition.reset();
        }
    } handBack{layer_.facingsHandedOver, layer_.byteAboveRngPosition};
    std::string& lines = check.differences;
    const WholeBattleResult& cartridge = check.cartridge;
    const PortBattle& port = check.port;
    if (cartridge.stackPointers.size() > 1) {
        lines += "the loop's steps left the stack pointer at " + std::to_string(cartridge.stackPointers.size()) +
                 " places\n";
    }
    // The start's own read-set gate, as the start check has it.
    std::string unhanded;
    for (const UnwrittenRead& read : cartridge.unwrittenReads) {
        if (!leftAsTheMachineHasIt(read.at)) {
            unhanded += readLine("read before written:", read);
        }
    }
    for (const UnwrittenRead& read : cartridge.readsBeyondTheBattlesCells) {
        unhanded += readLine("read past the battle's cells:", read);
    }
    lines += named("read-set gate", unhanded);
    const std::size_t steps = std::min(cartridge.steps.size(), port.steps.size());
    for (std::size_t step = 0; step < steps && lines.empty(); ++step) {
        const CartridgeStep& theirs = cartridge.steps[step];
        const battle::BattleState& ours = port.steps[step];
        const std::string at = "step " + std::to_string(step) + " (frame " + std::to_string(theirs.frame) + ")";
        if (port.stepFrames[step] != theirs.frame) {
            lines += at + ": the port reached it at frame " + std::to_string(port.stepFrames[step]) + "\n";
        }
        // The requests made since the step before's frame wait.
        const std::size_t portFrom = step == 0 ? 0 : port.stepRequests[step - 1];
        const std::size_t cartridgeFrom = step == 0 ? 0 : cartridge.steps[step - 1].firstCall;
        lines += named(at + ", the requests before it",
                       requestDifferences(portShown(port, portFrom, port.stepRequests[step], corpus),
                                          cartridgeShown(cartridge, cartridgeFrom, theirs.firstCall, corpus)));
        lines += named(at, compareBattleState(ours, theirs.cells));
        lines += named(at + ", past the party's records", differences(ours.pastTheRecords, theirs.pastTheRecords));
        lines += named(at + ", the party's looks", differences(port.looks[step], theirs.looks));
        lines += named(at + ", the party as shown", differences(shownPartyOf(ours), theirs.shownParty));
        // The byte below the records the step's refresh read: the port's own once its frame's work wrote one, the
        // frame interrupt's at the loop's wait when it wrote none.
        const std::uint8_t portsActor = ours.actorLeftBelowTheRecords.value_or(
            cartridge::byteTheInterruptLeaves(cartridge::cells::kBelowTheRecordsActor, cartridge::routines::kLoopsFrameWaitStackPointer));
        if (portsActor != theirs.actorLeftBelowTheRecords) {
            char text[96];
            std::snprintf(text, sizeof text, "%s, below the party's records: port %02X cartridge %02X\n", at.c_str(),
                          portsActor, theirs.actorLeftBelowTheRecords);
            lines += text;
        }
        lines += named(at + ", write-set gate", uncoveredWrites(ours, theirs.writes, &theirs.cells));
        if (step > 0) {
            // The carried reads are held by the step before's state, laid as that step is.
            const std::string carried =
                carriedReads(port.steps[step - 1], theirs.carriedReads, &cartridge.steps[step - 1].cells,
                             aStageStartsBefore(port, step) ? CarriedFrom::TheStart : CarriedFrom::AStep);
            lines += named(at + ", carried-read gate", carried);
            lines += named(at + ", the copy rule", carriedTargetsCompared(ours, theirs));
            if (!carried.empty() && !theirs.stackAtFirstCarriedRead.empty()) {
                lines += "the stack's top at the first such read, each page from $E0: " +
                         stackTops(theirs.stackAtFirstCarriedRead) + "\n";
                if (!theirs.tracedBeforeFirstCarriedRead.empty()) {
                    lines += "the trace's last line before it: " + theirs.tracedBeforeFirstCarriedRead + "\n";
                }
                if (!theirs.accessesBeforeFirstCarriedRead.empty()) {
                    lines += "the battle program's accesses before it:";
                    for (const std::string& access : theirs.accessesBeforeFirstCarriedRead) {
                        lines += " " + access + ",";
                    }
                    lines += "\n";
                }
            }
        }
    }
    if (!lines.empty()) {
        return check;
    }
    // The jump past a table, where either side took one: both take the same jump in the same step. From the
    // hand-over the port's battle is the cartridge's battle program kept beside it, and the two battle programs are
    // compared at every loop frame wait both reach, on their course and the frame they settled on, and where they
    // settled: the write-back where both ended, the cells where both stalled or reset.
    const std::size_t ownSteps = port.steps.size();
    const bool cartridgeJumped = !cartridge.jumpsPastATable.empty();
    if (port.handedOver.has_value() != cartridgeJumped) {
        lines += port.handedOver ? "the port's battle jumped past a table at " + jumpNamed(*port.handedOver) +
                                       ", the cartridge's did not\n"
                                 : "the cartridge's battle jumped past a table at " +
                                       jumpNamed(cartridge.jumpsPastATable.front().jump) + " in step " +
                                       std::to_string(cartridge.jumpsPastATable.front().step) +
                                       ", the port's did not\n";
        return check;
    }
    if (cartridgeJumped) {
        const JumpTaken& theirs = cartridge.jumpsPastATable.front();
        if (theirs.jump != *port.handedOver || (port.handedAtStep && theirs.step != *port.handedAtStep)) {
            lines += "the jump past a table: port " + jumpNamed(*port.handedOver) +
                     (port.handedAtStep ? " in step " + std::to_string(*port.handedAtStep) : std::string{}) +
                     ", cartridge " + jumpNamed(theirs.jump) + " in step " + std::to_string(theirs.step) + "\n";
            return check;
        }
    }
    const bool handed = port.handedOver.has_value() || port.shownFromTheStart;
    // The read-set gate over a landing: every cell the cartridge's battle program read after the jump that nothing
    // had written since the battle began — of its own cells ($7E:0000-3FFF) before any BRK or COP, and past them —
    // is one the port's state lays (held by the comparison at every step before the jump), one the comparison leaves
    // to the battle program, one the machine is left holding, or one whose byte another program or nothing since
    // power-on left there, named by the cell's measured writers (cartridge::cells::writersOf()) and counted by holder.
    // Every cell of work RAM has measured writers, so only a read outside work RAM is a difference.
    if (cartridgeJumped && !port.steps.empty()) {
        const LaidState laid = layState(port.steps.back(), &cartridge.steps[port.steps.size() - 1].cells);
        std::string outside;
        std::set<std::uint32_t> counted;
        const auto classify = [&](const UnwrittenRead& read) {
            const bool laidByTheState = laid.cells.contains(read.at) && !laid.leftOut.contains(read.at);
            if (laidByTheState || notComparedBits(read.at) != 0 || leftAsTheMachineHasIt(read.at) ||
                !counted.insert(read.at).second) {
                return;
            }
            if (read.at < cartridge::cells::kFirstWorkRamCell || read.at > cartridge::cells::kLastWorkRamCell) {
                outside += readLine("read before written after the jump, outside work RAM:", read);
                return;
            }
            const cartridge::cells::CellWriters& writers = cartridge::cells::writersOf(read.at);
            const cartridge::cells::LandingReadHolder holder = cartridge::cells::heldBy(writers.onTheFirstFight);
            ++check.landingReadsByHolder.cells[static_cast<std::size_t>(holder)];
            if (cartridge::cells::heldBy(writers.onTheSecondBattle) != holder) {
                ++check.landingReadsByHolder.holdersDiffer;
            }
        };
        for (const UnwrittenRead& read : cartridge.readsAfterTheJump) {
            classify(read);
        }
        for (const UnwrittenRead& read : cartridge.readsBeyondTheBattlesCellsAfterTheJump) {
            classify(read);
        }
        lines += named("the landing's read-set gate", outside);
        if (!lines.empty()) {
            return check;
        }
    }
    if (handed) {
        if (cartridge.steps.size() < ownSteps) {
            lines += "the cartridge's battle took " + std::to_string(cartridge.steps.size()) +
                     " steps, the port's own " + std::to_string(ownSteps) + " before the hand-over\n";
            return check;
        }
        const std::size_t waits = std::min(port.handedWaits.size(), cartridge.steps.size() - ownSteps);
        for (std::size_t wait = 0; wait < waits && lines.empty(); ++wait) {
            const std::size_t step = ownSteps + wait;
            const CartridgeStep& theirs = cartridge.steps[step];
            const HandedWait& ours = port.handedWaits[wait];
            const std::string at =
                "step " + std::to_string(step) + " (frame " + std::to_string(theirs.frame) + "), the run's";
            if (ours.frame != theirs.frame) {
                lines += at + ": the port's run reached it at frame " + std::to_string(ours.frame) + "\n";
            }
            const std::size_t portFrom = wait > 0 ? port.handedWaits[wait - 1].firstRequest
                                        : ownSteps > 0 ? port.stepRequests[ownSteps - 1]
                                                       : 0;
            const std::size_t cartridgeFrom = step == 0 ? 0 : cartridge.steps[step - 1].firstCall;
            // The run's requests show a celebration as the cartridge's one call shows it.
            lines += named(at + ", the requests before it",
                           requestDifferences(portShown(port, portFrom, ours.firstRequest, corpus, true),
                                              cartridgeShown(cartridge, cartridgeFrom, theirs.firstCall, corpus)));
            lines += named(at + ", the cells", cellsDifferences(ours.cells, theirs.cells));
        }
        if (!lines.empty()) {
            return check;
        }
        if (port.handedWaits.size() != cartridge.steps.size() - ownSteps) {
            lines += "the run reached " + std::to_string(port.handedWaits.size()) +
                     " loop frame waits on the port's side after the hand-over, " +
                     std::to_string(cartridge.steps.size() - ownSteps) + " on the cartridge's\n";
            return check;
        }
        const cartridge::HandedCourse portCourse = port.handedCourse.value_or(cartridge::HandedCourse::Running);
        if (portCourse != cartridge.course) {
            lines += std::string{"the run's course: port "} + courseName(portCourse) + " / cartridge " +
                     courseName(cartridge.course) + "\n";
            return check;
        }
        if (cartridge.course == cartridge::HandedCourse::Running) {
            lines += "the run did not settle within " + std::to_string(scenario.frameCap) + " frames on either side\n";
            return check;
        }
        if (cartridge.course != cartridge::HandedCourse::Ended) {
            if (port.handedStalledAtTheGuard != cartridge.stalledAtTheGuard) {
                lines += std::string{"the run stalled "} +
                         (cartridge.stalledAtTheGuard ? "where the engine's guard abandoned it" : "at a loop frame wait") +
                         " on the cartridge's side, " +
                         (port.handedStalledAtTheGuard ? "where the engine's guard abandoned it" : "at a loop frame wait") +
                         " on the port's\n";
                return check;
            }
            // A battle program the engine's guard abandoned ran on where the console runs on forever; the moment it
            // was abandoned is the guard's, not the console's, so its frame and its cells then are not compared: the
            // last loop frame wait both reached was. A stall at a loop frame wait by rule and a reset are the battle
            // program's own, compared on their frame and their cells.
            if (cartridge.stalledAtTheGuard) {
                return check;
            }
            if (port.handedCourseFrame != cartridge.frames) {
                lines += std::string{"the run "} + courseName(cartridge.course) + " on frame " +
                         std::to_string(cartridge.frames) + " on the cartridge's side, " +
                         std::to_string(port.handedCourseFrame) + " on the port's\n";
            }
            lines += named("the cells where the run settled", cellsDifferences(port.cellsAtTheSettle, cartridge.endCells));
            return check;
        }
    }
    // A battle past the frame cap: the cartridge's own event 4 ends one still in its loop at the next end check,
    // and the port's stops at the cap wherever it is. A battle whose outcome came before the cap and whose end
    // ran past it is told apart from one that never ends by the frame the port's battle had its outcome on.
    if (cartridge.timedOut || port.timedOut) {
        lines += "the battle did not end within " + std::to_string(scenario.frameCap) + " frames";
        if (port.outcomeFrame) {
            lines += ", the port's battle had its outcome at frame " + std::to_string(*port.outcomeFrame);
        }
        lines += "\n";
        return check;
    }
    if (cartridge.steps.size() != ownSteps + port.handedWaits.size()) {
        lines += "the cartridge's battle took " + std::to_string(cartridge.steps.size()) + " steps, the port's " +
                 std::to_string(ownSteps + port.handedWaits.size()) + "\n";
        return check;
    }
    if (!cartridge.ended || !port.result) {
        lines += "the battle did not end on both sides\n";
        return check;
    }
    // From the last step's frame wait to the close: the requests in order, and the frame the battle closed
    // on, every frame of its end with them.
    const bool won = std::holds_alternative<battle::BattleWon>(port.result->outcome);
    lines += named("the requests from the last step to the close",
                   requestDifferences(portShown(port, lastWaitsFirstRequest(port), port.requests.size(), corpus, won),
                                      cartridgeShown(cartridge, cartridge.steps.back().firstCall, cartridge.calls.size(),
                                                     corpus, true)));
    if (port.frames != cartridge.frames) {
        lines += "the cartridge's battle closed on frame " + std::to_string(cartridge.frames) + ", the port's on " +
                 std::to_string(port.frames) + "\n";
    }
    if (!lines.empty()) {
        return check;
    }
    // What the game keeps: the party's records, the inventory, the switches and the Veldt's battles; and the
    // field's cells a spell order of 6 or 7 writes, the field's direct page as it was saved before the battle with
    // the port's writes laid over.
    WriteBackResult kept;
    kept.cells.party = port.result->party;
    kept.pastTheRecords = port.result->pastTheRecords;
    kept.byteAfterTheBackground = port.result->byteAfterTheBackground;
    kept.fieldFlags = port.result->fieldFlags;
    kept.bytesAfterTheFieldFlags = port.result->bytesAfterTheFieldFlags;
    kept.fieldEquipmentEffects = port.result->fieldEquipmentEffects.bits;
    kept.fieldDirectPage = cartridge.fieldDirectPageBefore;
    for (std::size_t cell = 0; cell < battle::kFieldDirectPageCells; ++cell) {
        if (const auto byte = port.result->fieldDirectPage.cells[cell]) {
            (*kept.fieldDirectPage)[cell] = *byte;
        }
    }
    kept.inventory = port.result->party.inventory;
    kept.switches = port.result->switches;
    kept.veldtBattles = cartridge.veldtBattlesBefore;
    if (port.result->veldtFormation) {
        kept.veldtBattles.set(static_cast<std::size_t>(*port.result->veldtFormation));
    }
    lines += named("what the game keeps", differences(kept, cartridge.kept));
    // The last three places of the items obtained, handed to the next battle: every byte, since other
    // programs write them between battles and a battle hands back what it does not touch as it came. A
    // record made for no item reaches the items obtained only as the colosseum's prize, at the place its
    // count names from zero (BtlGfx_05 btlgfx_main.asm:357-373), and the graphics program's start zeroes
    // that count (:43456-43460), so it never stands in a place the battle hands on: the targeting an empty
    // party slot's hands leave (docs/Bugs.md) reaches none of these bytes.
    std::string tail;
    for (std::size_t place = 0; place < battle::kItemsObtainedTailPlaces; ++place) {
        const battle::ItemRecord& ours = port.result->itemsObtainedTail[place];
        const battle::ItemRecord& theirs = cartridge.itemsObtainedTail[place];
        for (std::size_t at = 0; at < battle::kItemRecordBytes; ++at) {
            if (ours[at] != theirs[at]) {
                char text[64];
                std::snprintf(text, sizeof text, "place %zu byte %zu: port %02X cartridge %02X\n", place, at, ours[at],
                              theirs[at]);
                tail += text;
            }
        }
    }
    lines += named("the items obtained handed back", tail);
    // The cartridge's battle program kept running beside the port's battle hands back what the port's does.
    if (port.runResult) {
        lines += named("the run's result", cartridge::resultDifferences(*port.result, *port.runResult, port.runPageBefore));
    }
    return check;
}

}  // namespace ostinato::trace
