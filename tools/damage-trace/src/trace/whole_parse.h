// A whole battle's recording read back: the lines `--whole` writes (tool/whole_log.h), as the replay through the
// port takes them — the start's cells, one span of lines per run of the graphics program's interrupt, the graphics
// calls with what each hands the graphics program, the tool's later writes and the end's cells.
//
//     std::ifstream log{"tests/fixtures/battles/first-fight-won.log"};
//     const trace::Recording recording = trace::readRecording(log);
//     for (const trace::RecordedSpan& span : recording.spans) { ... }   // spans[0] is before the first interrupt
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <optional>
#include <string>
#include <vector>

#include "cartridge/calls.h"
#include "machine/machine_state.h"

namespace ostinato::trace {

// A run of bytes from an address: a `start` or `end` line's range ($BB:AAAA, a work-RAM address) or a `wrote`,
// `handed` or `carried` run ($AAAA, a cell of the battle's $7E:0000-3FFF).
struct CellRun {
    std::uint32_t at = 0;
    std::vector<std::uint8_t> bytes;
};

// How a graphics call was made: the loop's frame wait ($01 after `step`), one of the wrap-up's frame waits ($01 after
// `wrapup`), or any other command.
enum class CallKind : std::uint8_t { TheLoopsWait, AWrapUpWait, Other };

// A script as the graphics program found it when the battle asked for it to play ($04): the queue to its end, the
// params blocks, and one twenty-byte numeral buffer for each numerals-at-once command in the queue.
struct RecordedScript {
    std::vector<std::uint8_t> queue;
    std::vector<std::uint8_t> params;
    std::vector<std::uint8_t> numerals;
};

// One graphics call: the frame it was made on, what it handed the graphics program (the `call` line's cells on a
// cartridge::GraphicsCall), how it was made, and its script when it played one.
struct RecordedCall {
    std::uint64_t frame = 0;
    cartridge::GraphicsCall call;
    CallKind kind = CallKind::Other;
    std::optional<RecordedScript> script;
};

// A record the battle menu wrote into the player's records ring: the frame, the place and its eight bytes.
struct RecordedRecord {
    std::uint64_t frame = 0;
    std::uint8_t place = 0;
    std::array<std::uint8_t, 8> bytes{};
};

// The forty-four bytes past the records, and whether the first party member's sheet made the last change to them
// (the `past` line's writer `graphics`): then the replay hands them to the port's tick as the sheet's; the battle
// program's own writes (`battle`) the port makes itself, and the line is compared alone.
struct RecordedPast {
    std::array<std::uint8_t, 44> bytes{};
    bool bySheet = false;
};

// The loop's frame wait reached: the cells the battle program wrote last since the step before, the cells the
// graphics program or the interrupt wrote last and left changed, and the battle program's reads of cells nothing had
// written since, each as runs (`wrote`, `handed`, `carried`).
struct RecordedStep {
    std::uint64_t frame = 0;
    std::vector<CellRun> wrote;
    std::vector<CellRun> handed;
    std::vector<CellRun> carried;
};

// A read the battle program made of a cell the graphics side wrote last (the seam's `read` line): who read it, the
// cell, the byte found and who wrote it.
struct RecordedRead {
    std::uint64_t frame = 0;
    std::string reader;
    std::uint32_t cell = 0;
    std::uint8_t value = 0;
    std::string writer;
};

// The lines between one `tick` and the next: what one run of the graphics program's interrupt and the code after it
// did, the port's one tick. `spans[0]` holds the lines before the first interrupt, from the battle's entry; its
// `interruptRan` is false. The lines of a span name the frame after the tick's (the tool's frame counter steps between
// the interrupt and the code that follows it); `frame` is that frame.
struct RecordedSpan {
    std::uint64_t frame = 0;
    bool interruptRan = false;
    // The clock calls in the span (UpdateBattleTime): 0 where battle time stood, 1 on most frames, 2 where the
    // graphics program's frame wait returned twice in one interrupt's interval.
    int clocks = 0;
    // Of them, the calls made before the span's first look step: the loop's frame wait runs the look step before
    // its own clock, so a clock before it ran inside the graphics program's own frame work — a menu window closing
    // draws the names again through a nested frame wait — ten bytes deeper, where its pushes reach the byte below
    // the records.
    int clocksBeforeTheLook = 0;
    // The party slots the look step refreshed, in order.
    std::vector<std::uint8_t> lookSlots;
    bool sheetLoaded = false;
    std::vector<RecordedRecord> records;
    // The menu's time stop ($2F41), the party's running ($2F45) and the battle menu window's flag (w7e7bca, set as a
    // window opens and cleared as its close ends) as last written to another value in the span.
    std::optional<std::uint8_t> timeStop;
    std::optional<std::uint8_t> running;
    std::optional<std::uint8_t> menuWindow;
    // The byte at $15DB as the loop's refresh was entered, and who wrote it last as the seam classes writers:
    // `battle`, `clock`, `graphics`, or the interrupt by what it interrupted; `outside` before any write.
    std::optional<std::uint8_t> below;
    std::string belowWriter;
    std::vector<RecordedPast> past;
    // The graphics calls made in the span, by their place in Recording::calls.
    std::vector<std::size_t> calls;
    // The graphics program returned from calls made on earlier frames: the commands of those calls, in order.
    std::vector<std::uint8_t> resumed;
    // The battle program's own code ran in the span after a call that spent frames: a `resume` of any call but the
    // opening's ($00), and for a wrap-up's frame wait only the last of its run (no `wrapup` follows it in the span).
    bool bodyRuns = false;
    std::optional<RecordedStep> step;
    // The wrap-up's frame waits reached in the span.
    int wrapUpWaits = 0;
    std::vector<RecordedRead> reads;
    // The battle program returned to the field in this span (`battle returned`).
    bool battleReturned = false;
};

struct Recording {
    std::uint64_t enteredOn = 0;
    // The four ranges as the battle program was entered.
    std::vector<CellRun> start;
    std::vector<RecordedSpan> spans;
    std::vector<RecordedCall> calls;
    // The tool's writes after frame 0 (`written`), in order, each to land before its frame runs.
    std::vector<CellWrite> written;
    // The four ranges at the battle program's return; empty for a recording that stopped before it.
    std::vector<CellRun> end;
    std::optional<std::uint64_t> returnedOn;
};

// A recording read from its lines. Throws std::runtime_error naming the line for a line of a shape the log does not
// write: an unknown first word, a frame or byte that is not a number, a run of an odd number of hex digits, a `call`
// line with other than its seven words, a `$01` call made with no wait reached before it in its span, or a `script`
// line that follows no `$04` call.
[[nodiscard]] Recording readRecording(std::istream& log);

}  // namespace ostinato::trace
