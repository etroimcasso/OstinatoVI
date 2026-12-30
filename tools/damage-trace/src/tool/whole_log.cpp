// WholeLog: the lines of whole.log beyond the seam's, kept from the seam's watch and escapes and the whole log's own.

#include "tool/whole_log.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "retropp/guest_escape.h"
#include "retropp/guest_watch.h"
#include "retropp/memory_region.h"
#include "retropp/vm.h"

#include "cartridge/routines.h"
#include "machine/machine_state.h"

namespace damage_trace {

using namespace retropp;
using namespace ostinato;
using namespace ostinato::cartridge::routines;

namespace {

// The look step (_c12f79 btlgfx_main.asm:6699-6705) and a party member's sheet load (LoadCharGfx :8511-8514), where
// the US cartridges hold them.
constexpr std::uint32_t kLookStep = 0xC12F76;
constexpr std::uint32_t kSheetLoad = 0xC13D40;
// The wrap-up's frame wait (battle_main.asm:12077-12080).
constexpr std::uint32_t kWrapUpFrameWait = 0xC2491E;

// Each escape's first instruction, as the cartridge holds it.
constexpr std::array<RoutineOpening, 5> kMarks{{
    {"the loop's frame wait", kLoopFrameWait, {0xA9, 0x01, 0x20, 0x11, 0x64}, 5},     // lda #$01; jsr ExecBtlGfx
    {"the wrap-up's frame wait", kWrapUpFrameWait, {0xA9, 0x01, 0x20, 0x11, 0x64}, 5},  // lda #$01; jsr ExecBtlGfx
    {"the look step", kLookStep, {0xAD, 0x78, 0x7B, 0x29, 0x03}, 5},                   // lda w7e7b78; and #$03
    {"the sheet load", kSheetLoad, {0xC9, 0xFF, 0xD0, 0x01, 0x60}, 5},                 // cmp #$ff; bne; rts
    {"the loop's refresh", kUpdateCharProp, {0xA2, 0x03, 0xBD, 0x30, 0x2F}, 5},        // ldx #3; lda $2f30,x
}};

// Where a bank $C0-$FF address lies in a HiROM image with no copier header.
std::size_t imageOffset(std::uint32_t at) { return ((at >> 16) - 0xC0u) * 0x10000u + (at & 0xFFFFu); }

void appendHex(std::string& line, std::uint8_t byte) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    line.push_back(kDigits[byte >> 4]);
    line.push_back(kDigits[byte & 0xF]);
}

std::string address(std::uint32_t at) {
    char text[16];
    std::snprintf(text, sizeof text, "$%02X:%04X", (at >> 16) & 0xFF, at & 0xFFFF);
    return text;
}

}  // namespace

WholeLog::WholeLog(Vm& machine, std::span<const std::uint8_t> image, const std::filesystem::path& directory,
                   const std::uint64_t& frame)
    : log_(directory / "whole.log", std::ios::app),
      frame_(frame),
      seam_(machine, log_, frame, *this),
      regions_(machine.registerRegions(regions(
          region(&Ranges::battleCells, MemoryRegion{.at = kBattleCells, .size = SeamLog::kCells}, "the battle's cells"),
          region(&Ranges::itemsObtained, MemoryRegion{.at = kItemsObtained, .size = kItemsObtainedSize},
                 "the items obtained"),
          region(&Ranges::itemsObtainedCounts, MemoryRegion{.at = kItemsObtainedCounts, .size = kItemsObtainedCountsSize},
                 "the items obtained's counts"),
          region(&Ranges::pastTheRecords, MemoryRegion{.at = kPastTheRecords, .size = kPastTheRecordsSize},
                 "the bytes past the records"),
          region(&Ranges::lookSlot, MemoryRegion{.at = kLookSlot, .size = 1}, "the look step's slot"),
          region(&Ranges::menuWindow, MemoryRegion{.at = kMenuWindow, .size = 1}, "the menu window's flag")))),
      ranges_{{
          {"the battle's cells", kBattleCells, std::vector<std::uint8_t>(SeamLog::kCells)},
          {"the items obtained", kItemsObtained, std::vector<std::uint8_t>(kItemsObtainedSize)},
          {"the items obtained's counts", kItemsObtainedCounts, std::vector<std::uint8_t>(kItemsObtainedCountsSize)},
          {"the bytes past the records", kPastTheRecords, std::vector<std::uint8_t>(kPastTheRecordsSize)},
          {"the look step's slot", kLookSlot, std::vector<std::uint8_t>(1)},
          {"the menu window's flag", kMenuWindow, std::vector<std::uint8_t>(1)},
      }} {
    for (const RoutineOpening& mark : kMarks) {
        const std::size_t offset = imageOffset(mark.at);
        if (offset + mark.length > image.size() ||
            !std::equal(mark.bytes.begin(), mark.bytes.begin() + static_cast<std::ptrdiff_t>(mark.length),
                        image.begin() + static_cast<std::ptrdiff_t>(offset))) {
            throw std::runtime_error(std::string{"the cartridge does not hold "} + mark.name +
                                     " where the US cartridges do");
        }
    }
    const auto mark = [](const char* key, std::uint32_t at, auto handler) {
        return GuestEscape{.key = key, .at = at, .handler = [handler](Vm&, std::uint32_t) { handler(); }};
    };
    machine.registerEscapes(escapes(mark("whole: the loop's frame wait", kLoopFrameWait, [this] { step(); }),
                                    mark("whole: the wrap-up's frame wait", kWrapUpFrameWait, [this] { wrapUp(); }),
                                    mark("whole: the look step", kLookStep, [this] { look(); }),
                                    mark("whole: the sheet load", kSheetLoad, [this] { load(); }),
                                    mark("whole: the loop's refresh", kUpdateCharProp, [this] { refresh(); })));
    // The seam watches the battle's cells; the other ranges are watched here.
    WatchMap watched;
    for (std::size_t i = 1; i < ranges_.size(); ++i) {
        watched.declarations.push_back(GuestWatch{
            .key = std::string{"whole: "} + ranges_[i].name,
            .at = MemoryRegion{.at = ranges_[i].at, .size = static_cast<std::uint32_t>(ranges_[i].bytes.size())},
            .onWrite = [this](Vm&, std::uint32_t at, std::uint8_t value) {
                if (at == kMenuWindow && inBattle_ && kept(at) != value) {
                    char text[32];
                    std::snprintf(text, sizeof text, "window %llu %02X", static_cast<unsigned long long>(frame_), value);
                    log_ << text << '\n';
                }
                keep(at, value);
                if (at >= kPastTheRecords && at < kPastTheRecords + kPastTheRecordsSize) {
                    pastWrittenByTheBattle_ = SeamLog::battleProgram(seam_.running());
                }
                return AccessVerdict::proceed();
            }});
    }
    machine.registerWatches(watched);
}

void WholeLog::beginRun(Vm& machine) {
    const std::array<MemoryRegion Ranges::*, 6> keys{&Ranges::battleCells,    &Ranges::itemsObtained,
                                                     &Ranges::itemsObtainedCounts, &Ranges::pastTheRecords,
                                                     &Ranges::lookSlot,       &Ranges::menuWindow};
    for (std::size_t i = 0; i < ranges_.size(); ++i) {
        ranges_[i].bytes = machine.read(regions_, keys[i]);
    }
    lastPast_ = pastTheRecords();
}

void WholeLog::toolWrite(const trace::CellWrite& write) {
    for (std::size_t i = 0; i < write.bytes.size(); ++i) {
        keep(write.at + static_cast<std::uint32_t>(i), write.bytes[i]);
    }
    if (write.frame == 0) {
        return;
    }
    std::string line = "written " + std::to_string(frame_) + ' ' + address(write.at) + ' ';
    for (const std::uint8_t byte : write.bytes) {
        appendHex(line, byte);
    }
    log_ << line << '\n';
}

void WholeLog::endFrame(Vm& machine) {
    const std::array<MemoryRegion Ranges::*, 6> keys{&Ranges::battleCells,    &Ranges::itemsObtained,
                                                     &Ranges::itemsObtainedCounts, &Ranges::pastTheRecords,
                                                     &Ranges::lookSlot,       &Ranges::menuWindow};
    for (std::size_t i = 0; i < ranges_.size(); ++i) {
        const std::vector<std::uint8_t> actual = machine.read(regions_, keys[i]);
        for (std::size_t cell = 0; cell < actual.size() && cell < ranges_[i].bytes.size(); ++cell) {
            if (actual[cell] != ranges_[i].bytes[cell]) {
                unseenWrites_.push_back(ranges_[i].at + static_cast<std::uint32_t>(cell));
                ranges_[i].bytes[cell] = actual[cell];
            }
        }
    }
    writePastIfChanged();
}

// The bytes past the records, when they have changed since the line before: at the battle program's first mark on a
// frame, so a sheet load's bytes stand in the log before the body that reads them, and at the frame's end.
void WholeLog::writePastIfChanged() {
    const std::array<std::uint8_t, kPastTheRecordsBytes> past = pastTheRecords();
    if (past == lastPast_) {
        return;
    }
    lastPast_ = past;
    std::string line = "past " + std::to_string(frame_) + ' ';
    for (const std::uint8_t byte : past) {
        appendHex(line, byte);
    }
    log_ << line << (pastWrittenByTheBattle_ ? " battle" : " graphics") << '\n';
}

bool WholeLog::endRun() {
    if (unseenWrites_.empty()) {
        return true;
    }
    std::fprintf(stderr, "%zu cells changed by writes the watches did not see:", unseenWrites_.size());
    for (std::size_t i = 0; i < unseenWrites_.size() && i < 16; ++i) {
        std::fprintf(stderr, " %s", address(unseenWrites_[i]).c_str());
    }
    std::fprintf(stderr, "%s\n", unseenWrites_.size() > 16 ? " ..." : "");
    return false;
}

void WholeLog::battleEntered() {
    inBattle_ = true;
    refreshIsTheLoops_ = false;
    openCalls_.clear();
    writtenSinceStep_.reset();
    battleWroteLast_.reset();
    graphicsWroteLast_.reset();
    carriedRead_.reset();
    belowWriter_ = SeamLog::Who::Outside;
    std::copy(ranges_[0].bytes.begin(), ranges_[0].bytes.end(), atTheLastStep_.begin());
    writeRanges("start");
}

void WholeLog::battleReturned() {
    writeRanges("end");
    inBattle_ = false;
}

void WholeLog::graphicsCommand(std::size_t command) {
    if (!inBattle_) {
        return;
    }
    writePastIfChanged();
    openCalls_.push_back(OpenCall{.command = command, .frame = frame_});
    writeCall(command);
    if (command == kScriptCall) {
        writeScript();
    }
}

// The cells the call hands the graphics program, as the handler finds them (cartridge/machine.cpp reads the same
// at the entry): what cartridge::requestsOf() reads for the menu calls, an item obtained and the celebration.
void WholeLog::writeCall(std::size_t command) {
    char head[32];
    std::snprintf(head, sizeof head, "call %llu %02zX ", static_cast<unsigned long long>(frame_), command);
    std::string line = head;
    appendHex(line, kept(kBattleCells + kCallSlot));
    line.push_back(' ');
    for (std::uint32_t at = kCallItem; at < kCallItem + kCallItemBytes; ++at) {
        appendHex(line, kept(kBattleCells + at));
    }
    line.push_back(' ');
    for (std::uint32_t at = kCallMessageVariables; at < kCallMessageVariables + kCallMessageVariableBytes; ++at) {
        appendHex(line, kept(kBattleCells + at));
    }
    line.push_back(' ');
    appendHex(line, kept(kBattleCells + kCallFormationFlags));
    line.push_back(' ');
    appendHex(line, kept(kBattleCells + kCallFieldFlags));
    log_ << line << '\n';
}

// The script as the graphics program finds it: the queue to its end, the params blocks, and one numeral buffer for
// each numerals-at-once command in the queue (cartridge/read/script.h).
void WholeLog::writeScript() {
    std::string line = "script " + std::to_string(frame_) + ' ';
    std::uint32_t numeralCommands = 0;
    for (std::uint32_t at = kScriptQueue; at < SeamLog::kCells; at += 4) {
        const std::uint8_t byte = kept(kBattleCells + at);
        if (byte == kScriptEnd) {
            appendHex(line, byte);
            break;
        }
        if ((byte & kScriptCommandSlotMask) == kNumeralsScriptCommand) {
            ++numeralCommands;
        }
        for (std::uint32_t i = 0; i < 4 && at + i < SeamLog::kCells; ++i) {
            appendHex(line, kept(kBattleCells + at + i));
        }
    }
    line.push_back(' ');
    for (std::uint32_t at = kScriptParams; at < kScriptParams + kScriptParamsSize; ++at) {
        appendHex(line, kept(kBattleCells + at));
    }
    line.push_back(' ');
    for (std::uint32_t at = kNumeralBuffers; at < kNumeralBuffers + numeralCommands * kNumeralBufferSize; ++at) {
        appendHex(line, kept(kBattleCells + at));
    }
    log_ << line << '\n';
}

void WholeLog::graphicsReturned() {
    if (openCalls_.empty()) {
        return;
    }
    const OpenCall call = openCalls_.back();
    openCalls_.pop_back();
    if (!inBattle_ || call.frame == frame_) {
        return;
    }
    writePastIfChanged();
    char text[32];
    std::snprintf(text, sizeof text, "resume %llu %02zX", static_cast<unsigned long long>(frame_), call.command);
    log_ << text << '\n';
}

void WholeLog::interruptEntered() {
    if (inBattle_) {
        log_ << "tick " << frame_ << '\n';
    }
}

void WholeLog::cellWritten(std::uint32_t cell, std::uint8_t value, SeamLog::Who who) {
    const std::uint8_t before = kept(kBattleCells + cell);
    keep(kBattleCells + cell, value);
    if (!inBattle_) {
        return;
    }
    writtenSinceStep_.set(cell);
    const bool battle = SeamLog::battleProgram(who);
    battleWroteLast_.set(cell, battle);
    graphicsWroteLast_.set(cell, !battle);
    if (cell == kActorBelowTheRecords) {
        belowWriter_ = who;
    }
    if (before != value && (cell == kTimeStoppedByMenu || cell == kPartyRunning)) {
        char text[32];
        std::snprintf(text, sizeof text, "%s %llu %02X", cell == kTimeStoppedByMenu ? "stop" : "run",
                      static_cast<unsigned long long>(frame_), value);
        log_ << text << '\n';
    }
    if (SeamLog::interrupt(who) && cell >= kPlayerRecords && cell < kPlayerRecords + kPlayerRecordSize * kPlayerRecordPlaces &&
        (cell - kPlayerRecords) % kPlayerRecordSize == 0 && value != kNoRecord) {
        const std::uint32_t place = (cell - kPlayerRecords) / kPlayerRecordSize;
        std::string line = "record " + std::to_string(frame_) + ' ' + std::to_string(place) + ' ';
        for (std::uint32_t i = 0; i < kPlayerRecordSize; ++i) {
            appendHex(line, kept(kBattleCells + cell + i));
        }
        log_ << line << '\n';
    }
}

void WholeLog::cellRead(std::uint32_t cell, std::uint8_t value, SeamLog::Who who) {
    if (!inBattle_ || !SeamLog::battleProgram(who) || writtenSinceStep_.test(cell) || carriedRead_.test(cell)) {
        return;
    }
    carriedRead_.set(cell);
    carriedValue_[cell] = value;
}

void WholeLog::step() {
    writePastIfChanged();
    log_ << "step " << frame_ << '\n';
    writeRuns("wrote", battleWroteLast_);
    for (std::uint32_t cell = 0; cell < SeamLog::kCells; ++cell) {
        if (graphicsWroteLast_.test(cell) && ranges_[0].bytes[cell] == atTheLastStep_[cell]) {
            graphicsWroteLast_.reset(cell);
        }
    }
    writeRuns("handed", graphicsWroteLast_);
    std::copy(ranges_[0].bytes.begin(), ranges_[0].bytes.end(), atTheLastStep_.begin());
    writeRuns("carried", carriedRead_, carriedValue_.data());
    writtenSinceStep_.reset();
    battleWroteLast_.reset();
    graphicsWroteLast_.reset();
    carriedRead_.reset();
    refreshIsTheLoops_ = true;
}

// The cells set, as runs, each byte from `bytes` or, with none given, as kept.
void WholeLog::writeRuns(const char* line, const std::bitset<SeamLog::kCells>& cells, const std::uint8_t* bytes) {
    for (std::uint32_t cell = 0; cell < SeamLog::kCells;) {
        if (!cells.test(cell)) {
            ++cell;
            continue;
        }
        std::uint32_t end = cell;
        while (end < SeamLog::kCells && cells.test(end)) {
            ++end;
        }
        char head[32];
        std::snprintf(head, sizeof head, "%s %llu $%04X ", line, static_cast<unsigned long long>(frame_), cell);
        std::string text = head;
        for (std::uint32_t at = cell; at < end; ++at) {
            appendHex(text, bytes != nullptr ? bytes[at] : kept(kBattleCells + at));
        }
        log_ << text << '\n';
        cell = end;
    }
}

void WholeLog::wrapUp() {
    writePastIfChanged();
    log_ << "wrapup " << frame_ << '\n';
    refreshIsTheLoops_ = false;
}

void WholeLog::look() {
    log_ << "look " << frame_ << ' ' << static_cast<unsigned>(kept(kLookSlot) & 0x03) << '\n';
}

void WholeLog::load() { log_ << "load " << frame_ << '\n'; }

void WholeLog::refresh() {
    if (!refreshIsTheLoops_) {
        return;
    }
    refreshIsTheLoops_ = false;
    writePastIfChanged();
    char text[64];
    std::snprintf(text, sizeof text, "below %llu %02X %s", static_cast<unsigned long long>(frame_),
                  kept(kBattleCells + kActorBelowTheRecords), SeamLog::name(belowWriter_));
    log_ << text << '\n';
}

void WholeLog::keep(std::uint32_t at, std::uint8_t value) {
    if (Range* range = rangeHolding(at)) {
        range->bytes[at - range->at] = value;
    }
}

WholeLog::Range* WholeLog::rangeHolding(std::uint32_t at) {
    for (Range& range : ranges_) {
        if (at >= range.at && at < range.at + range.bytes.size()) {
            return &range;
        }
    }
    return nullptr;
}

std::uint8_t WholeLog::kept(std::uint32_t at) const {
    for (const Range& range : ranges_) {
        if (at >= range.at && at < range.at + range.bytes.size()) {
            return range.bytes[at - range.at];
        }
    }
    return 0;
}

// The forty-four bytes the port reads as battle::PastTheRecords, in address order: the two maxima high bytes of
// the record below the first ($7F:15E7, $7F:15EB), its weapon ($7F:15FA), the record for no record
// ($7F:15FF-$1623) and the upper planes of the equipment rows ($7F:1630-$1633).
std::array<std::uint8_t, WholeLog::kPastTheRecordsBytes> WholeLog::pastTheRecords() const {
    std::array<std::uint8_t, kPastTheRecordsBytes> bytes{};
    std::size_t i = 0;
    bytes[i++] = kept(0x7F15E7);
    bytes[i++] = kept(0x7F15EB);
    bytes[i++] = kept(0x7F15FA);
    for (std::uint32_t at = 0x7F15FF; at <= 0x7F1623; ++at) {
        bytes[i++] = kept(at);
    }
    for (std::uint32_t at = 0x7F1630; at <= 0x7F1633; ++at) {
        bytes[i++] = kept(at);
    }
    return bytes;
}

void WholeLog::writeRanges(const char* line) {
    for (std::size_t i = 0; i < kRangesInStartAndEnd; ++i) {
        std::string text = std::string{line} + ' ' + address(ranges_[i].at) + ' ';
        for (const std::uint8_t byte : ranges_[i].bytes) {
            appendHex(text, byte);
        }
        log_ << text << '\n';
    }
}

}  // namespace damage_trace
