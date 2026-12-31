// runAnimations(): each requested animation played by the cartridge's graphics program in place of the battle's
// first script call, its threads, dispatches, frames and sprite records logged by frame.

#include "tool/animation_log.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "retropp/guest_escape.h"
#include "retropp/guest_watch.h"
#include "retropp/memory_region.h"
#include "retropp/snes.h"
#include "retropp/vm.h"

#include "machine/machine_state.h"
#include "oracle/damage_oracle.h"

namespace damage_trace {

using namespace retropp;
using namespace ostinato;

namespace {

// Where the US cartridges hold each escape, with the instruction found there.
struct Opening {
    const char* name;
    std::uint32_t at;
    std::array<std::uint8_t, 6> bytes;
    std::size_t length;
};
// The script call's handler (BtlGfx_04), the battle program's instruction after its graphics call, ExecAnimCmd (btlgfx_main.asm:32628-32637: and #$7f; asl; stx w7e7af6; tax;
// ldy $5b) and the step storing the place after a frame (ExecAnimScript :29450-29453: longa; lda $5b; inc;
// sta w7e6a31,x).
constexpr std::uint32_t kScriptCall = 0xC1950F;
constexpr std::uint32_t kGraphicsReturn = 0xC26429;
constexpr std::uint32_t kExecAnimCmd = 0xC1D9D4;
constexpr std::uint32_t kFrameStored = 0xC1C755;
constexpr std::array<Opening, 3> kOpenings{{
    {"the script call", kScriptCall, {0x20, 0xE2, 0x94, 0xA2, 0x6E, 0x2D}, 6},     // jsr CopyPal; ldx #$2d6e
    {"ExecAnimCmd", kExecAnimCmd, {0x29, 0x7F, 0x0A, 0x8E, 0xF6, 0x7A}, 6},        // and #$7f; asl; stx $7af6
    {"the step's frame store", kFrameStored, {0xC2, 0x20, 0xA5, 0x5B, 0x1A, 0x9D}, 6},  // longa; lda $5b; inc; sta
}};

// The cells the recorder keeps.
constexpr std::uint32_t kScriptPointer = 0x7E005B;   // $5b-$5d: the thread's place in its script, as the step runs it
constexpr std::uint32_t kScriptPointerSize = 3;
constexpr std::uint32_t kSprites = 0x7E0300;         // the sprite records the interrupt uploads, low and high tables
constexpr std::uint32_t kSpritesSize = 0x220;
constexpr std::uint32_t kScriptCells = 0x7E2C6E;     // the params blocks ($2C6E), then the queue ($2D6E)
constexpr std::uint32_t kQueue = 0x7E2D6E;
constexpr std::uint32_t kParamsBytes = 16;
constexpr std::uint32_t kQueueCommandBytes = 4;
// The params blocks and the queue's cells a request of `commands` commands fills, its end byte included.
constexpr std::uint32_t scriptCellsSize(std::size_t commands) {
    return kQueue - kScriptCells + kQueueCommandBytes * static_cast<std::uint32_t>(commands) + 1;
}
static_assert(kQueue - kScriptCells == kMostAnimationCommands * kParamsBytes);
constexpr std::uint8_t kScriptEnd = 0xFF;
constexpr std::uint32_t kThreads = 0x7E64DE;         // wAnimThread: four blocks of 85 threads × 16 bytes
constexpr std::uint32_t kThreadCount = 85;
constexpr std::uint32_t kThreadBytes = 16;
constexpr std::uint32_t kBlockSize = kThreadCount * kThreadBytes;
constexpr std::uint32_t kThreadsSize = 4 * kBlockSize;
constexpr std::uint32_t kCurrentThread = 0x7E7AF6;   // w7e7af6: the thread ExecAnimCmd runs, as its offset
constexpr std::uint32_t kCurrentThreadSize = 2;
// The thread's active flag (w7e6a2e, the second block's first byte), written last as a thread is made.
constexpr std::uint32_t kActive = kThreads + kBlockSize;
// The script pointer's high byte in the second block (w7e6a31 + 1): the frame store's second byte.
constexpr std::uint32_t kScriptPointerHigh = kThreads + kBlockSize + 4;

// The frames a call may take before the log ends (ten minutes), and the ticks the run may take to reach the call.
constexpr std::uint64_t kCapFrames = 36000;
constexpr std::uint64_t kReachTicks = 30000;
// A log past this many bytes is reported as over the recording cap.
constexpr std::uintmax_t kCapBytes = 1u << 20;
// A battle event's dialogs wait for A (BattleEventCmd_01 btlgfx_main.asm:22648-22650 and the window it opens), so
// a battle event's call has A pressed for one frame in every kEventPressEvery; nothing is pressed for any other
// request.
constexpr std::uint8_t kBattleEventCommand = 0x0F;
constexpr std::uint64_t kEventPressEvery = 16;

// A thread's fields, by what each holds, as the step and the commands read and write them (btlgfx_ram.inc:401-449;
// InitThread btlgfx_main.asm:26472-26604; ExecAnimScript :29368-29461). The `work` fields are cells a few commands
// keep their own counts and places in.
struct Field {
    const char* name;
    std::uint32_t block;
    std::uint32_t offset;
    std::uint32_t size;
};
constexpr std::array<Field, 46> kFields{{
    {"shown", 0, 0, 1},             {"spriteX", 0, 1, 2},          {"spriteY", 0, 3, 2},
    {"spriteFrame", 0, 5, 1},       {"spriteTile", 0, 6, 1},       {"spriteFlip", 0, 7, 1},
    {"spritePriorityPalette", 0, 8, 1}, {"spriteLayer", 0, 9, 1},  {"work1", 0, 10, 2},
    {"work2", 0, 12, 2},            {"work3", 0, 14, 2},
    {"active", 1, 0, 1},            {"frameWidth", 1, 1, 1},       {"frameHeight", 1, 2, 1},
    {"script", 1, 3, 3},            {"speed", 1, 6, 1},            {"frameCounter", 1, 7, 1},
    {"index", 1, 8, 1},             {"graphicIndex", 1, 9, 1},     {"attacker", 1, 10, 1},
    {"target", 1, 11, 1},           {"x", 1, 12, 2},               {"y", 1, 14, 2},
    {"attackerX", 2, 0, 2},         {"attackerY", 2, 2, 2},        {"targetX", 2, 4, 2},
    {"targetY", 2, 6, 2},           {"layerPriority", 2, 8, 1},    {"flip", 2, 9, 1},
    {"direction", 2, 10, 1},        {"loopStart", 2, 11, 2},       {"loopCount", 2, 13, 1},
    {"frameOffset", 2, 14, 1},      {"frameOffsetCounter", 2, 15, 1},
    {"xOffset", 3, 0, 2},           {"yOffset", 3, 2, 2},          {"targetWidth", 3, 4, 1},
    {"targetHeight", 3, 5, 1},      {"flag", 3, 6, 1},             {"palette", 3, 7, 1},
    {"work4", 3, 8, 1},             {"vectorX", 3, 9, 1},          {"vectorSpeed", 3, 10, 1},
    {"vectorPosition", 3, 11, 2},   {"vectorAngle", 3, 13, 1},     {"vectorMagnitude", 3, 14, 2},
}};
static_assert([] {
    std::array<std::uint32_t, 4> bytes{};
    for (const Field& field : kFields) {
        bytes[field.block] += field.size;
    }
    return bytes == std::array<std::uint32_t, 4>{kThreadBytes, kThreadBytes, kThreadBytes, kThreadBytes};
}());

// Where a bank $C0-$FF address lies in a HiROM image with no copier header.
std::size_t imageOffset(std::uint32_t at) { return ((at >> 16) - 0xC0u) * 0x10000u + (at & 0xFFFFu); }

void appendHex(std::string& line, std::uint8_t byte) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    line.push_back(kDigits[byte >> 4]);
    line.push_back(kDigits[byte & 0xF]);
}

std::string hexBytes(std::span<const std::uint8_t> bytes) {
    std::string text;
    for (const std::uint8_t byte : bytes) {
        appendHex(text, byte);
    }
    return text;
}

std::string place(std::uint32_t at) {
    char text[16];
    std::snprintf(text, sizeof text, "$%02X:%04X", (at >> 16) & 0xFF, at & 0xFFFF);
    return text;
}

std::optional<std::uint8_t> hexByte(std::string_view text) {
    std::uint8_t value = 0;
    for (const char c : text) {
        value = static_cast<std::uint8_t>(value << 4);
        if (c >= '0' && c <= '9') {
            value |= static_cast<std::uint8_t>(c - '0');
        } else if (c >= 'A' && c <= 'F') {
            value |= static_cast<std::uint8_t>(c - 'A' + 10);
        } else if (c >= 'a' && c <= 'f') {
            value |= static_cast<std::uint8_t>(c - 'a' + 10);
        } else {
            return std::nullopt;
        }
    }
    return value;
}

template <std::size_t N>
bool readHex(std::string_view text, std::array<std::uint8_t, N>& bytes) {
    if (text.size() != 2 * N) {
        return false;
    }
    for (std::size_t i = 0; i < N; ++i) {
        const std::optional<std::uint8_t> byte = hexByte(text.substr(2 * i, 2));
        if (!byte) {
            return false;
        }
        bytes[i] = *byte;
    }
    return true;
}

// The cells read back at the end, to find a byte a write the watches did not see changed.
struct Kept {
    MemoryRegion scriptPointer, sprites, scriptCells, threads, currentThread;
    using Map = RegionMapId<Kept>;
};

// One animation's run: the escapes and watches on a fresh machine, the kept bytes and the log.
class Recorder {
public:
    Recorder(Vm& machine, std::span<const std::uint8_t> image, const AnimationRequest& request, std::ostream& log)
        : image_(image), request_(request), log_(log), scriptCellsSize_(scriptCellsSize(request.commands.size())),
          writes_(request.writes), instead_(request.instead) {
        const auto mark = [](const char* key, std::uint32_t at, auto handler) {
            return GuestEscape{.key = key, .at = at, .handler = [handler](Vm&, std::uint32_t) { handler(); }};
        };
        machine.registerEscapes(escapes(mark("animations: the script call", kScriptCall, [this] { open(); }),
                                        mark("animations: the graphics return", kGraphicsReturn, [this] { close(); }),
                                        mark("animations: ExecAnimCmd", kExecAnimCmd, [this] { dispatchPending_ = true; }),
                                        mark("animations: the frame store", kFrameStored, [this] { framePending_ = true; })));
        const auto kept = [this](const char* key, std::uint32_t at, std::uint32_t size, bool substitute) {
            GuestWatch watch{.key = key,
                             .at = MemoryRegion{.at = at, .size = size},
                             .onWrite = [this](Vm&, std::uint32_t cell, std::uint8_t value) {
                                 written(cell, value);
                                 return AccessVerdict::proceed();
                             }};
            if (substitute) {
                watch.onRead = [this](Vm&, std::uint32_t cell, std::uint8_t) {
                    return open_ && !closed_ ? AccessVerdict::instead(script_[cell - kScriptCells])
                                             : AccessVerdict::proceed();
                };
            }
            return watch;
        };
        WatchMap watched = watches(kept("animations: the script pointer", kScriptPointer, kScriptPointerSize, false),
                                   kept("animations: the sprite records", kSprites, kSpritesSize, false),
                                   kept("animations: the script's cells", kScriptCells, scriptCellsSize_, true),
                                   kept("animations: the threads", kThreads, kThreadsSize, false),
                                   kept("animations: the current thread", kCurrentThread, kCurrentThreadSize, false));
        // A laid cell answers the guest's reads with the request's byte while the call is open; a work-RAM cell
        // takes the guest's writes in its place, a cartridge byte is only read.
        const auto laid = [this](std::string key, LaidBytes& run, bool takesWrites) {
            GuestWatch watch{.key = std::move(key),
                             .at = MemoryRegion{.at = run.at, .size = static_cast<std::uint32_t>(run.bytes.size())},
                             .onRead = [this, &run](Vm&, std::uint32_t cell, std::uint8_t) {
                                 return open_ && !closed_ ? AccessVerdict::instead(run.bytes[cell - run.at])
                                                          : AccessVerdict::proceed();
                             }};
            if (takesWrites) {
                watch.onWrite = [this, &run](Vm&, std::uint32_t cell, std::uint8_t value) {
                    if (open_ && !closed_) {
                        run.bytes[cell - run.at] = value;
                    }
                    return AccessVerdict::proceed();
                };
            }
            return watch;
        };
        for (LaidBytes& run : writes_) {
            watched.declarations.push_back(laid("animations: write " + place(run.at), run, true));
        }
        for (LaidBytes& run : instead_) {
            watched.declarations.push_back(laid("animations: instead " + place(run.at), run, false));
        }
        machine.registerWatches(std::move(watched));
    }

    void declare(Vm& machine) {
        regions_ = machine.registerRegions(regions(
            region(&Kept::scriptPointer, MemoryRegion{.at = kScriptPointer, .size = kScriptPointerSize}, "script pointer"),
            region(&Kept::sprites, MemoryRegion{.at = kSprites, .size = kSpritesSize}, "sprite records"),
            region(&Kept::scriptCells, MemoryRegion{.at = kScriptCells, .size = scriptCellsSize_}, "script cells"),
            region(&Kept::threads, MemoryRegion{.at = kThreads, .size = kThreadsSize}, "threads"),
            region(&Kept::currentThread, MemoryRegion{.at = kCurrentThread, .size = kCurrentThreadSize}, "current thread")));
    }

    // After run() and before the first tick: the kept bytes taken from the machine as it stands.
    void begin(Vm& machine) {
        scriptPointer_ = machine.read(*regions_, &Kept::scriptPointer);
        sprites_ = machine.read(*regions_, &Kept::sprites);
        script_ = machine.read(*regions_, &Kept::scriptCells);
        threads_ = machine.read(*regions_, &Kept::threads);
        currentThread_ = machine.read(*regions_, &Kept::currentThread);
        log_ << "animation " << request_.name;
        for (const AnimationCommand& command : request_.commands) {
            log_ << ' ' << hexBytes(command.command) << ' ' << hexBytes(command.params);
        }
        log_ << '\n';
        for (const LaidBytes& run : writes_) {
            log_ << "write " << place(run.at) << ' ' << hexBytes(run.bytes) << '\n';
        }
        for (const LaidBytes& run : instead_) {
            log_ << "instead " << place(run.at) << ' ' << hexBytes(run.bytes) << '\n';
        }
    }

    // After each tick.
    void endTick(std::uint64_t tick) {
        tick_ = tick;
        if (!open_) {
            return;
        }
        log_ << "tick " << tick << '\n';
        writeThreads();
        writeSprites();
        if (closed_) {
            log_ << "return " << tick << ' ' << (tick - openTick_ + 1) << '\n';
        }
    }

    [[nodiscard]] bool opened() const { return open_; }
    [[nodiscard]] bool closed() const { return closed_; }
    [[nodiscard]] std::uint64_t frames() const { return tick_ - openTick_ + 1; }

    void capped() { log_ << "capped " << tick_ << ' ' << frames() << '\n'; }

    // The kept bytes the machine disagrees with.
    [[nodiscard]] std::size_t unseen(Vm& machine) const {
        std::size_t count = 0;
        const auto compare = [&](MemoryRegion Kept::* key, const std::vector<std::uint8_t>& bytes) {
            const std::vector<std::uint8_t> actual = machine.read(*regions_, key);
            for (std::size_t i = 0; i < actual.size(); ++i) {
                count += actual[i] != bytes[i] ? 1 : 0;
            }
        };
        compare(&Kept::scriptPointer, scriptPointer_);
        compare(&Kept::sprites, sprites_);
        compare(&Kept::threads, threads_);
        compare(&Kept::currentThread, currentThread_);
        return count;
    }

private:
    std::span<const std::uint8_t> image_;
    const AnimationRequest& request_;
    std::ostream& log_;
    std::optional<Kept::Map> regions_;
    std::vector<std::uint8_t> scriptPointer_, sprites_, script_, threads_, currentThread_;
    std::vector<std::uint8_t> threadsAtLastTick_, spritesAtLastTick_;
    std::uint32_t scriptCellsSize_;
    std::vector<LaidBytes> writes_, instead_;
    bool open_ = false;
    bool closed_ = false;
    bool dispatchPending_ = false;
    bool framePending_ = false;
    std::uint64_t tick_ = 0;
    std::uint64_t openTick_ = 0;

    // The battle program's first script call: from here to its return the graphics program reads the request in
    // place of the queue and the params blocks, and its own writes there stand.
    void open() {
        if (open_) {
            return;
        }
        open_ = true;
        openTick_ = tick_ + 1;
        std::size_t queue = kQueue - kScriptCells;
        for (std::size_t k = 0; k < request_.commands.size(); ++k) {
            const AnimationCommand& command = request_.commands[k];
            std::copy(command.params.begin(), command.params.end(),
                      script_.begin() + static_cast<std::ptrdiff_t>(k * kParamsBytes));
            std::copy(command.command.begin(), command.command.end(), script_.begin() + static_cast<std::ptrdiff_t>(queue));
            queue += kQueueCommandBytes;
        }
        script_[queue] = kScriptEnd;
        threadsAtLastTick_ = threads_;
        spritesAtLastTick_ = sprites_;
        log_ << "call " << openTick_ << '\n';
    }

    void close() {
        if (open_ && !closed_) {
            closed_ = true;
        }
    }

    std::uint8_t scriptByte(std::uint32_t at) const {
        for (const LaidBytes& run : instead_) {
            if (at >= run.at && at - run.at < run.bytes.size()) {
                return run.bytes[at - run.at];
            }
        }
        const std::size_t offset = imageOffset(at);
        return (at >> 16) >= 0xC0 && offset < image_.size() ? image_[offset] : 0;
    }

    void written(std::uint32_t cell, std::uint8_t value) {
        cell = 0x7E0000 | (cell & 0xFFFF);
        if (cell >= kScriptPointer && cell < kScriptPointer + kScriptPointerSize) {
            scriptPointer_[cell - kScriptPointer] = value;
            if (cell == kScriptPointer + 1 && dispatchPending_) {
                dispatchPending_ = false;
                const std::uint32_t after = static_cast<std::uint32_t>(scriptPointer_[0] | scriptPointer_[1] << 8);
                const std::uint32_t at = static_cast<std::uint32_t>(scriptPointer_[2]) << 16 | ((after - 1) & 0xFFFF);
                const std::uint32_t thread = static_cast<std::uint32_t>(currentThread_[0] | currentThread_[1] << 8) /
                                             kThreadBytes;
                writeEvent("dispatch", thread, at);
            }
        } else if (cell >= kSprites && cell < kSprites + kSpritesSize) {
            sprites_[cell - kSprites] = value;
        } else if (cell >= kScriptCells && cell < kScriptCells + scriptCellsSize_) {
            script_[cell - kScriptCells] = value;
        } else if (cell >= kThreads && cell < kThreads + kThreadsSize) {
            const std::uint8_t before = threads_[cell - kThreads];
            threads_[cell - kThreads] = value;
            const std::uint32_t inActive = cell - kActive;
            if (cell >= kActive && cell < kActive + kBlockSize && inActive % kThreadBytes == 0 &&
                (before == 0) != (value == 0)) {
                writeLife(value != 0, inActive / kThreadBytes);
            }
            const std::uint32_t inBlock = cell - kScriptPointerHigh;
            if (framePending_ && cell >= kScriptPointerHigh && cell < kScriptPointerHigh + kBlockSize &&
                inBlock % kThreadBytes == 0) {
                framePending_ = false;
                const std::uint32_t thread = inBlock / kThreadBytes;
                const std::size_t low = cell - 1 - kThreads;
                const std::uint32_t after = static_cast<std::uint32_t>(threads_[low] | threads_[low + 1] << 8);
                const std::uint32_t at = static_cast<std::uint32_t>(threads_[low + 2]) << 16 | ((after - 1) & 0xFFFF);
                writeEvent("frame", thread, at);
            }
        } else if (cell >= kCurrentThread && cell < kCurrentThread + kCurrentThreadSize) {
            currentThread_[cell - kCurrentThread] = value;
        }
    }

    void writeEvent(const char* what, std::uint32_t thread, std::uint32_t at) {
        if (!open_ || closed_) {
            return;
        }
        std::string line = std::string{what} + ' ' + std::to_string(tick_ + 1) + ' ' + std::to_string(thread) + ' ' +
                           place(at) + ' ';
        appendHex(line, scriptByte(at));
        log_ << line << '\n';
    }

    // A thread made (its active flag set, its script place written before it) or stopped.
    void writeLife(bool started, std::uint32_t thread) {
        if (!open_ || closed_) {
            return;
        }
        std::string line = std::string{started ? "start " : "stop "} + std::to_string(tick_ + 1) + ' ' +
                           std::to_string(thread);
        if (started) {
            const std::size_t script = kBlockSize + thread * kThreadBytes + 3;
            line += ' ' + place(static_cast<std::uint32_t>(threads_[script + 2]) << 16 |
                                static_cast<std::uint32_t>(threads_[script] | threads_[script + 1] << 8));
        }
        log_ << line << '\n';
    }

    void writeThreads() {
        for (std::uint32_t thread = 0; thread < kThreadCount; ++thread) {
            std::string line;
            for (const Field& field : kFields) {
                const std::size_t at = field.block * kBlockSize + thread * kThreadBytes + field.offset;
                if (!std::equal(threads_.begin() + static_cast<std::ptrdiff_t>(at),
                                threads_.begin() + static_cast<std::ptrdiff_t>(at + field.size),
                                threadsAtLastTick_.begin() + static_cast<std::ptrdiff_t>(at))) {
                    line += ' ';
                    line += field.name;
                    line += '=';
                    line += hexBytes(std::span{threads_}.subspan(at, field.size));
                }
            }
            if (!line.empty()) {
                log_ << "thread " << tick_ << ' ' << thread << line << '\n';
            }
        }
        threadsAtLastTick_ = threads_;
    }

    void writeSprites() {
        std::size_t i = 0;
        while (i < sprites_.size()) {
            if (sprites_[i] == spritesAtLastTick_[i]) {
                ++i;
                continue;
            }
            std::size_t end = i;
            while (end < sprites_.size() && sprites_[end] != spritesAtLastTick_[end]) {
                ++end;
            }
            log_ << "sprites " << tick_ << ' ' << place(kSprites + static_cast<std::uint32_t>(i)).substr(4) << ' '
                 << hexBytes(std::span{sprites_}.subspan(i, end - i)) << '\n';
            i = end;
        }
        spritesAtLastTick_ = sprites_;
    }
};

}  // namespace

namespace {

// A laid run's `$BB:AAAA=<hex>`: its place and its bytes, or nothing when the text is not that shape.
std::optional<LaidBytes> laidRun(std::string_view text) {
    if (text.size() < 11 || text[0] != '$' || text[3] != ':' || text[8] != '=' || (text.size() - 9) % 2 != 0) {
        return std::nullopt;
    }
    std::array<std::uint8_t, 1> bank{};
    std::array<std::uint8_t, 2> address{};
    if (!readHex(text.substr(1, 2), bank) || !readHex(text.substr(4, 4), address)) {
        return std::nullopt;
    }
    LaidBytes run{.at = static_cast<std::uint32_t>(bank[0]) << 16 |
                        static_cast<std::uint32_t>(address[0]) << 8 | address[1],
                  .bytes = std::vector<std::uint8_t>((text.size() - 9) / 2)};
    for (std::size_t i = 0; i < run.bytes.size(); ++i) {
        const std::optional<std::uint8_t> byte = hexByte(text.substr(9 + 2 * i, 2));
        if (!byte) {
            return std::nullopt;
        }
        run.bytes[i] = *byte;
    }
    return run;
}

bool overlaps(std::uint32_t at, std::size_t size, std::uint32_t otherAt, std::size_t otherSize) {
    return at < otherAt + otherSize && otherAt < at + size;
}

// Why a request's laid runs cannot stand, or nothing when they can: a `write` lies in work RAM and clear of the
// cells the recorder keeps, an `instead` in the cartridge's banks, and no two runs share a byte.
std::optional<std::string> laidRunsRefused(const AnimationRequest& request) {
    struct Kept {
        std::uint32_t at, size;
    };
    const std::array<Kept, 5> kept{{{kScriptPointer, kScriptPointerSize},
                                    {kSprites, kSpritesSize},
                                    {kScriptCells, scriptCellsSize(request.commands.size())},
                                    {kThreads, kThreadsSize},
                                    {kCurrentThread, kCurrentThreadSize}}};
    for (const LaidBytes& run : request.writes) {
        if (run.at < 0x7E0000 || run.at + run.bytes.size() > 0x800000) {
            return "a write lies in work RAM ($7E:0000-$7F:FFFF)";
        }
        for (const Kept& cells : kept) {
            if (overlaps(run.at, run.bytes.size(), cells.at, cells.size)) {
                return "a write touches cells the recorder keeps (" + place(cells.at) + ")";
            }
        }
    }
    for (const LaidBytes& run : request.instead) {
        if (run.at < 0xC00000 || run.at + run.bytes.size() > 0x1000000) {
            return "an instead lies in the cartridge's banks ($C0-$FF)";
        }
    }
    std::vector<const LaidBytes*> runs;
    for (const LaidBytes& run : request.writes) {
        runs.push_back(&run);
    }
    for (const LaidBytes& run : request.instead) {
        runs.push_back(&run);
    }
    for (std::size_t i = 0; i < runs.size(); ++i) {
        for (std::size_t j = i + 1; j < runs.size(); ++j) {
            if (overlaps(runs[i]->at, runs[i]->bytes.size(), runs[j]->at, runs[j]->bytes.size())) {
                return "two laid runs share a byte (" + place(runs[j]->at) + ")";
            }
        }
    }
    return std::nullopt;
}

}  // namespace

std::vector<AnimationRequest> readAnimationList(const std::filesystem::path& file) {
    std::ifstream in{file};
    if (!in) {
        throw std::runtime_error(file.string() + " could not be read");
    }
    std::vector<AnimationRequest> requests;
    std::string text;
    for (int number = 1; std::getline(in, text); ++number) {
        if (text.empty() || text[0] == '#') {
            continue;
        }
        const auto refused = [&](const std::string& why) {
            return std::runtime_error(file.string() + ":" + std::to_string(number) + ": " + why);
        };
        std::istringstream line{text};
        AnimationRequest request;
        if (!(line >> request.name)) {
            throw refused("want <name> <command> <params> [<command> <params>]... [write $7E:AAAA=<hex>]... "
                          "[instead $BB:AAAA=<hex>]...");
        }
        std::string word;
        while (line >> word) {
            if (word == "write" || word == "instead") {
                std::string run;
                std::optional<LaidBytes> laid = line >> run ? laidRun(run) : std::nullopt;
                if (!laid) {
                    throw refused("want " + word + " $BB:AAAA=<hex, an even number of digits>");
                }
                (word == "write" ? request.writes : request.instead).push_back(std::move(*laid));
                continue;
            }
            if (!request.writes.empty() || !request.instead.empty()) {
                throw refused("the commands come before the laid runs");
            }
            AnimationCommand command;
            std::string params;
            if (!readHex(word, command.command) || !(line >> params) || !readHex(params, command.params)) {
                throw refused("want <command, 8 hex digits> <params, 32 hex digits>");
            }
            request.commands.push_back(command);
        }
        if (request.commands.empty() || request.commands.size() > kMostAnimationCommands) {
            throw refused("want 1 to " + std::to_string(kMostAnimationCommands) + " commands");
        }
        if (const std::optional<std::string> why = laidRunsRefused(request)) {
            throw refused(*why);
        }
        requests.push_back(std::move(request));
    }
    return requests;
}

int runAnimations(std::span<const std::uint8_t> image, const std::filesystem::path& directory,
                  const StartingState& from, std::span<const AnimationRequest> requests) {
    for (const Opening& opening : kOpenings) {
        const std::size_t offset = imageOffset(opening.at);
        if (offset + opening.length > image.size() ||
            !std::equal(opening.bytes.begin(), opening.bytes.begin() + static_cast<std::ptrdiff_t>(opening.length),
                        image.begin() + static_cast<std::ptrdiff_t>(offset))) {
            std::fprintf(stderr, "the cartridge does not hold %s where the US cartridges do\n", opening.name);
            return 1;
        }
    }
    const std::filesystem::path logs = directory / "animations";
    std::filesystem::create_directories(logs);
    int result = 0;
    trace::runOnLoop([&] {
        for (const AnimationRequest& request : requests) {
            const std::filesystem::path file = logs / (request.name + ".log");
            std::ofstream log{file, std::ios::trunc};
            Vm::SNES machine{VmConfig{.video = false}};
            machine.hostRom(image);
            Recorder recorder{machine, image, request, log};
            if (!machine.restore(from.state.bytes)) {
                std::fprintf(stderr, "%s is not a state this machine takes\n", from.file.string().c_str());
                result = 1;
                return;
            }
            recorder.declare(machine);
            machine.run(Vm::Advance::OnTick);
            recorder.begin(machine);
            const bool pressesA = std::any_of(request.commands.begin(), request.commands.end(),
                                              [](const AnimationCommand& c) { return c.command[0] == kBattleEventCommand; });
            std::uint64_t tick = 0;
            for (; (recorder.opened() || tick < kReachTicks) && !recorder.closed(); ++tick) {
                const bool press = pressesA && recorder.opened() && recorder.frames() % kEventPressEvery == 0;
                machine.buttons(snes::Ports{.one = snes::Buttons{.a = press}, .two = std::nullopt});
                machine.advanceTick();
                recorder.endTick(tick);
                if (recorder.opened() && !recorder.closed() && recorder.frames() >= kCapFrames) {
                    recorder.capped();
                    break;
                }
            }
            const std::size_t unseen = recorder.unseen(machine);
            machine.stop();
            log.close();
            const std::uintmax_t bytes = std::filesystem::file_size(file);
            const char* outcome = !recorder.opened()  ? "NO SCRIPT CALL"
                                  : !recorder.closed() ? "CAPPED"
                                                       : "returned";
            std::printf("%s %s %llu frames, %ju bytes%s%s\n", request.name.c_str(), outcome,
                        static_cast<unsigned long long>(recorder.opened() ? recorder.frames() : 0), bytes,
                        bytes > kCapBytes ? ", OVER THE 1 MB CAP" : "",
                        unseen != 0 ? (", " + std::to_string(unseen) + " bytes unseen").c_str() : "");
            if (!recorder.closed() || unseen != 0) {
                result = 1;
            }
        }
    });
    return result;
}

}  // namespace damage_trace
