// A recorded fight replayed through the port: what the port's side takes from each line of the recording — a tool's
// write mapped to the battle's field, the bytes past the records as the log orders them, the graphics side's cells the
// port takes from a step's `handed` runs, the cells of the battle's rebuilt from the start on — and what the replay
// reports (DamageOracle::replayRecording()).
//
//     RecordedCells cells{recording.start};
//     cells.apply(step.wrote);                   // the battle's cells as the step found them
//     applyToolWrite(state, write);              // a --write-at landing, to the field it means
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "battle/battle_requests.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/past_the_records.h"

#include "machine/machine_state.h"
#include "scenarios/battle/battle_cells.h"
#include "scenarios/battle/start.h"
#include "trace/whole_parse.h"

namespace ostinato::trace {

// The battle's cells ($7E:0000-3FFF) as a recording holds them at a point: the start's run with every `wrote`,
// `handed` and `written` line since applied in order.
class RecordedCells {
public:
    // The start's runs; the battle's range among them. Throws std::invalid_argument when none covers it.
    explicit RecordedCells(std::span<const CellRun> start);

    // A step's runs (`wrote`, `handed`), each from a cell of the battle's.
    void apply(std::span<const CellRun> runs);
    // A tool's write, where it lands in the battle's range; a write outside it changes nothing here.
    void apply(const CellWrite& write);

    [[nodiscard]] const BattleCells& cells() const { return cells_; }

private:
    BattleCells cells_{};
};

// A `written` line applied to the port's state, to the field the cell means: $7E:3BF4 + 2n, a battler's HP, and
// $7E:361E-$361F, the top action slot's targets. Throws std::runtime_error naming the cell for a write the replay
// maps to no field.
void applyToolWrite(battle::BattleState& state, const CellWrite& write);

// The forty-four bytes past the records as the log orders them ($7F:15E7, $7F:15EB, $7F:15FA, $7F:15FF-$1623,
// $7F:1630-$1633) read as battle::PastTheRecords.
[[nodiscard]] battle::PastTheRecords pastTheRecordsOf(std::span<const std::uint8_t, 44> bytes);

// Whether the replay models a cell of the battle's ($7E:xxxx) the graphics side writes and the battle program reads:
// the frame counter and the play clock's frames the port steps itself; the multiply's scratch, the stack and the
// opening's cells the comparison holds; the player's records, the menu's time stop and the party's running the log
// hands the port by frame; the equipment-change flags, the inventory, the hands and the countdown's bit the port
// takes from a step's `handed` runs; the facings compared at every step. A read of any other such cell is a stop.
[[nodiscard]] bool graphicsSideCellModeled(std::uint32_t cell);

// The graphics side's cells of a step's `handed` runs the port takes into its state before the step's body: the four
// equipment-change flags ($2F30-$2F33), the inventory's and the hands' records as the Item menu left them, and the
// story countdown's bit ($1DD1 bit 5). A record any byte of which the runs hold is read whole off `cells`, the
// battle's cells with the runs applied, since the runs carry the bytes that changed alone.
void takeHandedCells(battle::BattleState& state, std::span<const CellRun> handed, const BattleCells& cells);

// A step's carried reads the records the step's window landed hold (the `record` lines since the step before). The
// battle menu writes a record's command as it is chosen and its slot byte last, frames later, so the intake's read of
// the command byte on the landing frame is of a cell nothing wrote since the step before — a cell the handed record
// holds. Takes out of `reads` every read of a landed place's eight bytes that found the byte a record landed there
// holds; every other read stays for the gate, the intake's polls of a slot byte before its record lands among them.
void takeReadsHeldByTheLandedRecords(std::vector<UnwrittenRead>& reads, std::span<const RecordedRecord> landed);

// What a replay reports: the first difference as a whole battle's check names one, empty when the port and the
// recording agree to the recording's end; the loop steps compared and the ticks run; the graphics-side cells the
// battle program read that the replay does not model (a stop); the look refreshes the recording shows beyond the
// frames the harness's model refreshes a look on (the opening's five, one per frame wait, four per script's tail);
// the interrupt runs that called the clock twice; every request the port's battle made, in order; and the port's
// battle as it closed.
struct RecordingCheck {
    std::string differences;
    std::size_t steps = 0;
    std::uint64_t ticks = 0;
    std::vector<std::uint32_t> readsNotModeled;
    int looks = 0;
    int looksTheModelRefreshes = 0;
    int runsWithTwoClocks = 0;
    // The loop steps on whose frame the clock ran inside the graphics program's own frame work, which the port's
    // presentation does not model, so the byte below the records is not compared on them: a menu window closing drew
    // the names again through a nested frame wait, or a fallen monster's fade spent its frames inside the loop's wait.
    int belowAtAWindowsClose = 0;
    int belowAfterAFade = 0;
    std::vector<battle::BattleRequest> requests;
    std::optional<battle::BattleResult> result;
};

}  // namespace ostinato::trace
