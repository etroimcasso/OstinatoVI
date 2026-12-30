// The run with no window (--headless) and the state check (--check-state), and SeamLog, which logs what the
// graphics program hands the battle program.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <vector>

#include "retropp/vm.h"

#include "machine/machine_state.h"
#include "oracle/damage_oracle.h"
#include "ostinato/game_version.h"
#include "tool/cell_log.h"
#include "tool/pictures.h"
#include "tool/starting_state.h"

namespace damage_trace {

using namespace retropp;
using namespace ostinato;

// What the graphics program hands the battle program: which of the battle's cells it writes, and which
// of those the battle program then reads. Logged to `seam.log`, one line each:
//
//     battle entered <frame>
//     graphics <frame> <command>
//     clock <frame>
//     write <frame> <writer> $7E:AAAA <byte>
//     read <frame> <reader> $7E:AAAA <byte> <writer>
//     battle returned <frame>
//
// The code running is told apart by where it is entered. The battle program runs from its entry
// ($C2:0000) to TerminateBattle's RTL ($C2:00CB); nothing outside it is logged. The graphics program runs from its entry
// ($C1:0000, ExecBtlGfx_ext) to the battle program's instruction after the call ($C2:6429); inside it,
// the battle program runs again from its clock's entry ($C2:0003, UpdateBattleTime_ext) to the graphics
// program's instruction after either call of it ($C1:0223 in BtlGfx_01, $C1:0249 in WaitFrame); the
// interrupt runs from BattleNMI ($C1:0BA7) to its RTI ($C1:0D4A). The command a call asks for is the
// first of the graphics program's handlers entered after its entry.
//
// A `write` is any write by the graphics program (`graphics`) or by the interrupt, named with the code
// it interrupted (`interrupt-in-graphics`, `interrupt-in-battle`, `interrupt-in-clock`), to
// $7E:0000-3FFF. A `read` is a read by the battle program (`battle`, or `clock` inside a graphics call)
// of a cell whose last write was one of those, named with that writer. Writes the battle program makes
// itself are not logged; they only mark a cell as the battle program's again. A write made by a memory
// transfer rather than by an instruction is not seen.
//
// An Observer hears every access the seam's watch sees and every mark its escapes fire, logged or not, so
// another log can be kept off the same watch — the machine takes one watch per cell. A SeamLog made for an
// observer writes its lines into the stream the observer gives it, the `write` lines left out (WholeLog).
class SeamLog {
public:
    // The code running: whatever runs outside a battle, the battle program, the graphics program, the
    // battle program's clock inside a graphics call, and the interrupt — each interrupt write written
    // as what it interrupted.
    enum class Who : std::uint8_t {
        Outside, Battle, Graphics, Clock, Interrupt, InterruptInGraphics, InterruptInBattle, InterruptInClock,
    };
    // A writer's word on the log's lines: `battle`, `graphics`, `clock`, `interrupt-in-graphics` and so on.
    static const char* name(Who who);

    class Observer {
    public:
        virtual ~Observer() = default;
        virtual void battleEntered() {}
        virtual void battleReturned() {}
        // The command a graphics call asks for, as its handler is entered.
        virtual void graphicsCommand(std::size_t) {}
        // The graphics program returning to the battle program's instruction after its call.
        virtual void graphicsReturned() {}
        // The graphics program's interrupt entered (BattleNMI).
        virtual void interruptEntered() {}
        // Every write to $7E:0000-3FFF, by whoever makes it.
        virtual void cellWritten(std::uint32_t, std::uint8_t, Who) {}
        // Every read of $7E:0000-3FFF, by whoever makes it.
        virtual void cellRead(std::uint32_t, std::uint8_t, Who) {}
    };

    // The seam logged on its own, to `seam.log` under the directory.
    SeamLog(Vm& machine, const std::filesystem::path& directory, const std::uint64_t& frame);
    // The seam logged for an observer, into its stream, without the `write` lines.
    SeamLog(Vm& machine, std::ostream& log, const std::uint64_t& frame, Observer& observer);

    // The battle's cells the seam watches: $7E:0000-3FFF.
    static constexpr std::uint32_t kCells = 0x4000;

    // The code running now, as the seam's escapes tell it apart.
    [[nodiscard]] Who running() const { return top(); }

    static bool battleProgram(Who who) { return who == Who::Battle || who == Who::Clock; }
    static bool graphicsSide(Who who) { return who != Who::Outside && !battleProgram(who); }
    static bool interrupt(Who who) {
        return who == Who::InterruptInGraphics || who == Who::InterruptInBattle || who == Who::InterruptInClock;
    }

private:
    // TerminateBattle's RTL (battle/battle_main.asm:154), the battle program's one way out.
    static constexpr std::uint32_t kBattleReturn = 0xC200CB;
    static constexpr std::uint32_t kGraphicsEntry = 0xC10000;
    static constexpr std::uint32_t kGraphicsReturn = 0xC26429;
    static constexpr std::uint32_t kClockEntry = 0xC20003;
    static constexpr std::array<std::uint32_t, 2> kClockReturns{0xC10223, 0xC10249};
    static constexpr std::uint32_t kInterruptEntry = 0xC10BA7;
    static constexpr std::uint32_t kInterruptReturn = 0xC10D4A;
    // BtlGfx_00 to BtlGfx_0d, as the graphics program's table at $C1:0008 points.
    static constexpr std::array<std::uint16_t, 14> kGraphicsHandlers{{
        0x01EC, 0x01FB, 0x0257, 0x024C, 0x950F, 0x01CC, 0x0197, 0x0170, 0x0117, 0x00AF, 0x00AB, 0x0171, 0x002D, 0x0024,
    }};

    std::ofstream own_;
    std::ostream& log_;
    const std::uint64_t& frame_;
    Observer* observer_;
    bool logWrites_;
    std::vector<Who> running_{Who::Outside};
    std::vector<Who> interrupted_;
    bool commandPending_ = false;
    std::vector<std::string> handlerKeys_;
    std::array<Who, kCells> lastWriter_{};

    SeamLog(Vm& machine, std::ostream& log, const std::uint64_t& frame, Observer* observer, bool logWrites);

    [[nodiscard]] Who top() const { return running_.back(); }
    [[nodiscard]] Who writer() const;
    void noteWrite(std::uint32_t cell, std::uint8_t value);
    void noteRead(std::uint32_t cell, std::uint8_t value);
};

int runHeadless(std::span<const std::uint8_t> image, const std::filesystem::path& directory, std::uint64_t frames,
                const std::optional<StartingState>& from, std::span<const trace::InputStep> script,
                std::span<const std::uint64_t> pictureFrames, std::span<const trace::CellWrite> writes,
                std::span<const WatchedCells> watched, bool seam, bool whole);

// A machine run for `ticks` from power-on and one restored from its state through a file, both run on
// past the state's moment by kCarryOnTicks: the two must stand on the same memory and picture, and one
// tick short of that they must not, so the comparison is seen to see a tick.
int runStateCheck(std::span<const std::uint8_t> image, GameVersion cartridge, const std::filesystem::path& directory,
                  std::uint64_t ticks);

}  // namespace damage_trace
