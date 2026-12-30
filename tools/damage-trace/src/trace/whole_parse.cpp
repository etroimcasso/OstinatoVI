// readRecording(): a whole battle's recording read back from the lines --whole writes.

#include "trace/whole_parse.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <istream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "cartridge/calls.h"
#include "cartridge/graphics_commands.h"
#include "machine/machine_state.h"

namespace ostinato::trace {

namespace {

constexpr std::size_t kPastTheRecordsBytes = 44;
constexpr std::size_t kCallWords = 7;
constexpr std::uint8_t kOpeningCall = cartridge::graphics::kOpenBattleScene;
constexpr std::uint8_t kFrameWaitCall = cartridge::graphics::kOneFrame;
constexpr std::uint8_t kScriptCall = cartridge::graphics::kPlayBattleScript;

// The line in hand, for the errors, and the words it is read by.
class Lines {
public:
    void next(const std::string& text) {
        ++number_;
        text_ = text;
    }
    [[noreturn]] void fail(const std::string& why) const {
        throw std::runtime_error("recording line " + std::to_string(number_) + ": " + why + ": " + text_);
    }

    [[nodiscard]] std::uint64_t number(const std::string& word) const {
        std::size_t used = 0;
        unsigned long long value = 0;
        try {
            value = std::stoull(word, &used, 10);
        } catch (const std::exception&) {
            fail("not a number");
        }
        if (used != word.size()) {
            fail("not a number");
        }
        return value;
    }

    // A hex number of at most `most`.
    [[nodiscard]] std::uint32_t hex(const std::string& word, std::uint32_t most) const {
        std::size_t used = 0;
        unsigned long value = 0;
        try {
            value = std::stoul(word, &used, 16);
        } catch (const std::exception&) {
            fail("not a hex number");
        }
        if (used != word.size() || word.empty() || value > most) {
            fail("not a hex number");
        }
        return static_cast<std::uint32_t>(value);
    }

    // `$BB:AAAA`, a work-RAM address.
    [[nodiscard]] std::uint32_t address(const std::string& word) const {
        if (word.size() != 8 || word[0] != '$' || word[3] != ':') {
            fail("not an address $BB:AAAA");
        }
        return hex(word.substr(1, 2), 0xFF) << 16 | hex(word.substr(4), 0xFFFF);
    }

    // `$AAAA`, a cell of the battle's.
    [[nodiscard]] std::uint32_t cell(const std::string& word) const {
        if (word.size() != 5 || word[0] != '$') {
            fail("not a cell $AAAA");
        }
        return hex(word.substr(1), 0xFFFF);
    }

    // An even number of hex digits, two a byte; `exactly` bytes where given.
    [[nodiscard]] std::vector<std::uint8_t> run(const std::string& word, std::optional<std::size_t> exactly = {}) const {
        if (word.size() % 2 != 0) {
            fail("a run of an odd number of hex digits");
        }
        std::vector<std::uint8_t> bytes;
        bytes.reserve(word.size() / 2);
        for (std::size_t digit = 0; digit < word.size(); digit += 2) {
            bytes.push_back(static_cast<std::uint8_t>(hex(word.substr(digit, 2), 0xFF)));
        }
        if (exactly && bytes.size() != *exactly) {
            fail("a run of " + std::to_string(bytes.size()) + " bytes where " + std::to_string(*exactly) +
                 " were expected");
        }
        return bytes;
    }

    // The line's words after its first, at least `atLeast` of them.
    [[nodiscard]] std::vector<std::string> words(std::size_t atLeast) const {
        std::istringstream in{text_};
        std::string word;
        in >> word;
        std::vector<std::string> found;
        while (in >> word) {
            found.push_back(word);
        }
        if (found.size() < atLeast) {
            fail("fewer words than the line takes");
        }
        return found;
    }

private:
    int number_ = 0;
    std::string text_;
};

template <std::size_t N>
void copyInto(const std::vector<std::uint8_t>& bytes, std::array<std::uint8_t, N>& into) {
    std::copy(bytes.begin(), bytes.end(), into.begin());
}

}  // namespace

Recording readRecording(std::istream& log) {
    Recording recording;
    recording.spans.emplace_back();
    Lines lines;
    std::string text;
    bool entered = false;
    // The last wait reached in the span in hand, for the kind of a `$01` call after it, and the kind of the last
    // `$01` call made, for the `resume` of it on the next frame.
    std::optional<CallKind> lastWaitReached;
    CallKind lastFrameWaitMade = CallKind::Other;
    // The kinds of the frame waits a span's `resume` lines returned from.
    std::vector<CallKind> resumedWaits;
    const auto span = [&]() -> RecordedSpan& { return recording.spans.back(); };
    // Whether the span in hand runs the battle program's own code after a call that spent frames.
    const auto settleTheBody = [&] {
        RecordedSpan& s = span();
        for (std::size_t i = 0; i < s.resumed.size(); ++i) {
            if (s.resumed[i] == kOpeningCall) {
                continue;
            }
            if (s.resumed[i] != kFrameWaitCall) {
                s.bodyRuns = true;
            } else if (resumedWaits[i] == CallKind::TheLoopsWait ||
                       (resumedWaits[i] == CallKind::AWrapUpWait && s.wrapUpWaits == 0)) {
                s.bodyRuns = true;
            }
        }
    };

    while (std::getline(log, text)) {
        lines.next(text);
        if (text.empty()) {
            continue;
        }
        std::istringstream head{text};
        std::string kind;
        head >> kind;

        if (kind == "battle") {
            const std::vector<std::string> rest = lines.words(2);
            if (rest[0] == "entered") {
                recording.enteredOn = lines.number(rest[1]);
                span().frame = recording.enteredOn;
                entered = true;
            } else if (rest[0] == "returned") {
                recording.returnedOn = lines.number(rest[1]);
                span().battleReturned = true;
            } else {
                lines.fail("not a battle line");
            }
        } else if (kind == "start" || kind == "end") {
            const std::vector<std::string> rest = lines.words(2);
            CellRun run{.at = lines.address(rest[0]), .bytes = lines.run(rest[1])};
            (kind == "start" ? recording.start : recording.end).push_back(std::move(run));
        } else if (kind == "tick") {
            const std::vector<std::string> rest = lines.words(1);
            settleTheBody();
            recording.spans.emplace_back();
            span().interruptRan = true;
            // The span's lines name the frame after the tick's.
            span().frame = lines.number(rest[0]) + 1;
            lastWaitReached.reset();
            resumedWaits.clear();
        } else if (kind == "clock") {
            (void)lines.words(1);
            ++span().clocks;
            if (span().lookSlots.empty()) {
                ++span().clocksBeforeTheLook;
            }
        } else if (kind == "look") {
            const std::vector<std::string> rest = lines.words(2);
            span().lookSlots.push_back(static_cast<std::uint8_t>(lines.number(rest[1])));
        } else if (kind == "load") {
            (void)lines.words(1);
            span().sheetLoaded = true;
        } else if (kind == "record") {
            const std::vector<std::string> rest = lines.words(3);
            RecordedRecord record{.frame = lines.number(rest[0]),
                                  .place = static_cast<std::uint8_t>(lines.number(rest[1]))};
            copyInto(lines.run(rest[2], record.bytes.size()), record.bytes);
            span().records.push_back(record);
        } else if (kind == "stop" || kind == "run" || kind == "window") {
            const std::vector<std::string> rest = lines.words(2);
            const auto byte = static_cast<std::uint8_t>(lines.hex(rest[1], 0xFF));
            (kind == "stop" ? span().timeStop : kind == "run" ? span().running : span().menuWindow) = byte;
        } else if (kind == "below") {
            const std::vector<std::string> rest = lines.words(3);
            span().below = static_cast<std::uint8_t>(lines.hex(rest[1], 0xFF));
            span().belowWriter = rest[2];
        } else if (kind == "past") {
            const std::vector<std::string> rest = lines.words(3);
            if (rest[2] != "graphics" && rest[2] != "battle") {
                lines.fail("a past line whose writer is neither graphics nor battle");
            }
            RecordedPast past{.bySheet = rest[2] == "graphics"};
            copyInto(lines.run(rest[1], kPastTheRecordsBytes), past.bytes);
            span().past.push_back(past);
        } else if (kind == "graphics") {
            // The seam's line; the `call` line beside it carries the call.
            (void)lines.words(2);
        } else if (kind == "call") {
            const std::vector<std::string> rest = lines.words(kCallWords);
            if (rest.size() != kCallWords) {
                lines.fail("a call line of other than its seven words");
            }
            RecordedCall call{.frame = lines.number(rest[0])};
            call.call.command = static_cast<std::uint8_t>(lines.hex(rest[1], 0xFF));
            call.call.slot = static_cast<std::uint8_t>(lines.hex(rest[2], 0xFF));
            copyInto(lines.run(rest[3], call.call.item.size()), call.call.item);
            copyInto(lines.run(rest[4], call.call.messageVariables.size()), call.call.messageVariables);
            call.call.formationFlags = static_cast<std::uint8_t>(lines.hex(rest[5], 0xFF));
            call.call.fieldFlags = static_cast<std::uint8_t>(lines.hex(rest[6], 0xFF));
            if (call.call.command == kFrameWaitCall) {
                if (!lastWaitReached) {
                    lines.fail("a frame wait made with no wait reached before it in its span");
                }
                call.kind = *lastWaitReached;
                lastFrameWaitMade = call.kind;
            }
            recording.calls.push_back(std::move(call));
            span().calls.push_back(recording.calls.size() - 1);
        } else if (kind == "script") {
            const std::vector<std::string> rest = lines.words(3);
            if (recording.calls.empty() || recording.calls.back().call.command != kScriptCall ||
                recording.calls.back().script) {
                lines.fail("a script line that follows no script call");
            }
            RecordedScript script{.queue = lines.run(rest[1]), .params = lines.run(rest[2])};
            if (rest.size() > 3) {
                script.numerals = lines.run(rest[3]);
            }
            recording.calls.back().script = std::move(script);
        } else if (kind == "resume") {
            const std::vector<std::string> rest = lines.words(2);
            const auto command = static_cast<std::uint8_t>(lines.hex(rest[1], 0xFF));
            span().resumed.push_back(command);
            resumedWaits.push_back(command == kFrameWaitCall ? lastFrameWaitMade : CallKind::Other);
        } else if (kind == "step") {
            const std::vector<std::string> rest = lines.words(1);
            span().step = RecordedStep{.frame = lines.number(rest[0])};
            lastWaitReached = CallKind::TheLoopsWait;
        } else if (kind == "wrote" || kind == "handed" || kind == "carried") {
            const std::vector<std::string> rest = lines.words(3);
            if (!span().step) {
                lines.fail("a step's run with no step before it in its span");
            }
            CellRun run{.at = lines.cell(rest[1]), .bytes = lines.run(rest[2])};
            RecordedStep& step = *span().step;
            (kind == "wrote" ? step.wrote : kind == "handed" ? step.handed : step.carried).push_back(std::move(run));
        } else if (kind == "wrapup") {
            (void)lines.words(1);
            ++span().wrapUpWaits;
            lastWaitReached = CallKind::AWrapUpWait;
        } else if (kind == "read") {
            const std::vector<std::string> rest = lines.words(5);
            span().reads.push_back(RecordedRead{.frame = lines.number(rest[0]),
                                                .reader = rest[1],
                                                .cell = lines.address(rest[2]),
                                                .value = static_cast<std::uint8_t>(lines.hex(rest[3], 0xFF)),
                                                .writer = rest[4]});
        } else if (kind == "written") {
            const std::vector<std::string> rest = lines.words(3);
            recording.written.push_back(readCellWrite(rest[0], rest[1], rest[2]));
        } else {
            lines.fail("not a line the whole log writes");
        }
    }
    settleTheBody();
    if (!entered) {
        throw std::runtime_error("the recording holds no battle entered line");
    }
    return recording;
}

}  // namespace ostinato::trace
