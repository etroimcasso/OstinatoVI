// WholeLog: a whole battle logged on a running machine (--headless --whole) to `whole.log` — what a replay of the
// battle needs, the seam's lines among it.
#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

#include "retropp/memory_region.h"
#include "retropp/vm.h"

#include "machine/machine_state.h"
#include "tool/seam_log.h"

namespace damage_trace {

using namespace retropp;
using namespace ostinato;

// A whole battle logged on a running machine, from the state as the battle program is entered to the cells it
// leaves at its return, by frame, so the battle can be replayed through the port with every frame's facts read off
// the log. The seam's `battle entered`, `battle returned`, `graphics`, `clock` and `read` lines (SeamLog) stand among
// these, as they are; its `write` lines do not — the graphics side's writes are logged as the state they leave at
// each step. The lines, by frame:
//
//     start $BB:AAAA <hex run>             the four ranges as the battle program is entered, one line each
//     step <frame>                         the loop's frame wait ($C2:0023)
//     wrote <frame> $AAAA <hex run>        at each step: the cells the battle program wrote last since the step before,
//                                          as runs, each byte as the step finds it
//     handed <frame> $AAAA <hex run>       at each step: the cells the graphics program or the interrupt wrote last
//                                          since the step before and left changed from the step before, as runs, each
//                                          byte as the step finds it
//     carried <frame> $AAAA <hex run>      at each step: the battle program's reads since the step before of cells nothing
//                                          had written since, as runs, each cell's byte as first read
//     wrapup <frame>                       the wrap-up's frame wait ($C2:491E), one line per frame waited
//     look <frame> <slot>                  the look step entered (_c12f79, $C1:2F76) for the party slot it refreshes
//     load <frame>                         a party member's sheet loaded (LoadCharGfx, $C1:3D40)
//     record <frame> <place> <8 bytes>     the interrupt writes a place's slot byte below $FF: the place's eight bytes
//     stop <frame> <byte>                  the menu's time stop ($2F41) written to another value
//     run <frame> <byte>                   the party's running ($2F45) written to another value
//     below <frame> <byte>                 the byte at $15DB as the loop's refresh is entered (UpdateCharProp, $C2:2095)
//     past <frame> <44 bytes>              the bytes past the records, when the frame changed them (below)
//     script <frame> <queue run> <params run>   at each script call ($04): the queue from $2D6E to its $FF, and $2C6E-$2D6D
//     written <frame> $BB:AAAA <bytes>     a --write-at landing after frame 0
//     end $BB:AAAA <hex run>               the four ranges at TerminateBattle's return ($C2:00CB)
//
// The battle's cells at a step are the start's with every `wrote` and `handed` line since applied in order. The four
// ranges are $7E:0000-$3FFF (the battle's cells), $7E:602D-$607C (the items obtained), $7E:64DA-$64DB (their two
// counts) and $7F:15E7-$1633 (the bytes past the records). The bytes past the records are the forty-four the port
// reads as battle::PastTheRecords, in address order: $7F:15E7, $7F:15EB, $7F:15FA, $7F:15FF-$1623 and $7F:1630-$1633.
// Every byte logged is kept from the writes the watches see, never read off the machine while it runs; after every
// frame the kept bytes are checked against the machine's, and a byte a write the watches did not see changed is
// reported when the run ends (endRun()). A hex run is an even number of hex digits, two per byte, from the address on.
class WholeLog final : public SeamLog::Observer {
public:
    // Throws std::runtime_error naming the place when the cartridge does not hold an escape's instruction where the US
    // cartridges do.
    WholeLog(Vm& machine, std::span<const std::uint8_t> image, const std::filesystem::path& directory,
             const std::uint64_t& frame);

    // After run() and before the first frame: the kept bytes taken from the machine as it stands.
    void beginRun(Vm& machine);
    // A --write-at landing before its frame runs: the kept bytes take it, and after frame 0 it is logged.
    void toolWrite(const trace::CellWrite& write);
    // After a frame: the kept bytes checked against the machine's, and `past` written when the frame changed them.
    void endFrame(Vm& machine);
    // After the last frame: false, with the cells printed, when a write the watches did not see changed a kept byte.
    [[nodiscard]] bool endRun();

private:
    // A range of work RAM kept from the writes seen.
    struct Range {
        const char* name;
        std::uint32_t at;
        std::vector<std::uint8_t> bytes;
    };
    struct Ranges {
        MemoryRegion battleCells, itemsObtained, itemsObtainedCounts, pastTheRecords, lookSlot;
    };

    static constexpr std::uint32_t kBattleCells = 0x7E0000;
    static constexpr std::uint32_t kItemsObtained = 0x7E602D;
    static constexpr std::uint32_t kItemsObtainedSize = 0x50;
    static constexpr std::uint32_t kItemsObtainedCounts = 0x7E64DA;
    static constexpr std::uint32_t kItemsObtainedCountsSize = 2;
    static constexpr std::uint32_t kPastTheRecords = 0x7F15E7;
    static constexpr std::uint32_t kPastTheRecordsSize = 0x1634 - 0x15E7;
    // The party slot the look step refreshes (w7e7b78 & 3, _c12f79 btlgfx_main.asm:6701-6702).
    static constexpr std::uint32_t kLookSlot = 0x7E7B78;
    static constexpr std::uint32_t kPlayerRecords = 0x2BAE;
    static constexpr std::uint32_t kPlayerRecordSize = 8;
    static constexpr std::uint32_t kPlayerRecordPlaces = 4;
    static constexpr std::uint8_t kNoRecord = 0xFF;
    static constexpr std::uint32_t kTimeStoppedByMenu = 0x2F41;
    static constexpr std::uint32_t kPartyRunning = 0x2F45;
    static constexpr std::uint32_t kActorBelowTheRecords = 0x15DB;
    static constexpr std::uint32_t kScriptQueue = 0x2D6E;
    static constexpr std::uint8_t kScriptEnd = 0xFF;
    static constexpr std::uint32_t kScriptParams = 0x2C6E;
    static constexpr std::uint32_t kScriptParamsSize = 0x100;
    static constexpr std::size_t kScriptCall = 4;
    static constexpr std::size_t kPastTheRecordsBytes = 44;

    std::ofstream log_;
    const std::uint64_t& frame_;
    SeamLog seam_;
    RegionMapId<Ranges> regions_;
    std::array<Range, 5> ranges_;
    bool inBattle_ = false;
    bool refreshIsTheLoops_ = false;
    std::bitset<SeamLog::kCells> writtenSinceStep_;
    std::bitset<SeamLog::kCells> battleWroteLast_;
    std::bitset<SeamLog::kCells> graphicsWroteLast_;
    std::bitset<SeamLog::kCells> carriedRead_;
    std::array<std::uint8_t, SeamLog::kCells> carriedValue_{};
    std::array<std::uint8_t, SeamLog::kCells> atTheLastStep_{};
    std::array<std::uint8_t, kPastTheRecordsBytes> lastPast_{};
    std::vector<std::uint32_t> unseenWrites_;

    void battleEntered() override;
    void battleReturned() override;
    void graphicsCommand(std::size_t command) override;
    void cellWritten(std::uint32_t cell, std::uint8_t value, SeamLog::Who who) override;
    void cellRead(std::uint32_t cell, std::uint8_t value, SeamLog::Who who) override;

    void step();
    void wrapUp();
    void look();
    void load();
    void refresh();
    void writeRuns(const char* line, const std::bitset<SeamLog::kCells>& cells, const std::uint8_t* bytes = nullptr);
    void keep(std::uint32_t at, std::uint8_t value);
    [[nodiscard]] Range* rangeHolding(std::uint32_t at);
    [[nodiscard]] std::uint8_t kept(std::uint32_t at) const;
    [[nodiscard]] std::array<std::uint8_t, kPastTheRecordsBytes> pastTheRecords() const;
    void writeRanges(const char* line);
};

}  // namespace damage_trace
