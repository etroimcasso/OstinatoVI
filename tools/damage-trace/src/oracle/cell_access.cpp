// The oracle's reads and writes of the machine's cells, and its records of the guest's accesses:
// the cells read before anything wrote them, and the accesses past the battle's own cells.

#include "oracle/damage_oracle.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "retropp/memory_region.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/routines.h"

namespace ostinato::trace {

using namespace cartridge::routines;

namespace {

// The stack's two pages: a battle called from the reset code's, and one the field calls.
constexpr std::uint32_t kResetStackPage = DamageOracle::kWorkRam + 0x0100;
constexpr std::uint32_t kFieldStackPage = DamageOracle::kWorkRam + 0x1500;
constexpr std::uint32_t kStackPageSize = 0x100;
// A cell's bits, all of them: a cell wholly on kCellsNotCompared.
constexpr std::uint8_t kEveryBit = 0xFF;

}  // namespace

void DamageOracle::keepTheStackPages() {
    static_assert(kStackPagesSize == 2 * kStackPageSize);
    const std::vector<std::uint8_t> reset = machine_.read(retropp::MemoryRegion{.at = kResetStackPage, .size = kStackPageSize});
    const std::vector<std::uint8_t> field = machine_.read(retropp::MemoryRegion{.at = kFieldStackPage, .size = kStackPageSize});
    std::copy(reset.begin(), reset.end(), stackPages_.begin());
    std::copy(field.begin(), field.end(), stackPages_.begin() + kStackPageSize);
}

void DamageOracle::writeBytes(const retropp::MemoryRegion& place, std::span<const std::uint8_t> bytes) {
    writeCells(place, bytes, CellWrite::State);
}

void DamageOracle::writeInFlightBytes(const retropp::MemoryRegion& place, std::span<const std::uint8_t> bytes) {
    writeCells(place, bytes, CellWrite::InFlight);
}

void DamageOracle::writeInFlightByte(std::uint32_t at, std::uint8_t value) {
    const std::array<std::uint8_t, 1> bytes{value};
    writeCells(retropp::MemoryRegion{.at = at, .size = 1}, bytes, CellWrite::InFlight);
}

void DamageOracle::writeInFlightWord(std::uint32_t at, std::uint16_t value) {
    const std::array<std::uint8_t, 2> bytes{static_cast<std::uint8_t>(value & 0xFF),
                                            static_cast<std::uint8_t>(value >> 8)};
    writeCells(retropp::MemoryRegion{.at = at, .size = 2}, bytes, CellWrite::InFlight);
}

void DamageOracle::writeCells(const retropp::MemoryRegion& place, std::span<const std::uint8_t> bytes,
                              CellWrite kind) {
    if (capture_ != nullptr) {
        if (kind == CellWrite::InFlight) {
            return;
        }
        for (std::uint32_t i = 0; i < place.size; ++i) {
            const auto [cell, laid] = capture_->cells.emplace(place.at + i, bytes[i]);
            if (kind == CellWrite::AsTheCartridgeHoldsIt) {
                capture_->disagreements.erase(place.at + i);
            } else if (!laid && cell->second != bytes[i]) {
                capture_->disagreements[place.at + i] |= static_cast<std::uint8_t>(cell->second ^ bytes[i]);
            }
            cell->second = bytes[i];
        }
        return;
    }
    machine_.write(place, bytes);
    if ((start_ && start_->reachedTheLoop) || whole_) {
        for (std::uint32_t cell = place.at; cell < place.at + place.size; ++cell) {
            writtenSincePoint_.insert(cell);
        }
    }
    // The first write after a call starts the next scenario's cells afresh.
    if (gateFresh_) {
        gateWritten_.clear();
        gateFresh_ = false;
    }
    for (std::uint32_t cell = place.at; cell < place.at + place.size; ++cell) {
        gateWritten_.insert(cell);
    }
}

void DamageOracle::write(std::uint32_t at, std::span<const std::uint8_t> bytes, CellWrite kind) {
    writeCells(retropp::MemoryRegion{.at = at, .size = static_cast<std::uint32_t>(bytes.size())}, bytes, kind);
}

std::uint8_t DamageOracle::read(std::uint32_t at) {
    return readByte(at);
}

void DamageOracle::layPastTheBattlesCells(std::uint32_t at, std::span<const std::uint8_t> bytes) {
    machine_.write(retropp::MemoryRegion{.at = at, .size = static_cast<std::uint32_t>(bytes.size())}, bytes);
    holdPastTheBattlesCells(at, static_cast<std::uint32_t>(bytes.size()));
}

void DamageOracle::holdPastTheBattlesCells(std::uint32_t at, std::uint32_t count) {
    for (std::uint32_t cell = at; cell < at + count; ++cell) {
        laidBeyond_.insert(cell);
    }
}

void DamageOracle::forgetWhatWasLaidPastTheBattlesCells() {
    laidBeyond_.clear();
}

bool DamageOracle::laysNothing() const {
    return capture_ != nullptr;
}

const cartridge::BattleCells* DamageOracle::positionsFrom() const {
    return capture_ != nullptr ? positionsFrom_ : nullptr;
}

void DamageOracle::noteAccessBeyond(std::uint32_t cell, std::uint8_t value, bool write) {
    if ((!start_ && !whole_) || !gateCalling_) {
        return;
    }
    // The graphics program's writes inside an answer are written cells to the battle program's reads after them, as
    // they are below $7E:4000; its reads are its own.
    if (write) {
        writtenBeyond_.insert(cell);
    } else if (answering_) {
        return;
    } else if (!writtenBeyond_.contains(cell) && !laidBeyond_.contains(cell) && notComparedBits(cell) == 0) {
        // A whole battle's reads after a jump past a table are the landing's.
        std::vector<UnwrittenRead>& reads =
            start_                                    ? start_->readsBeyondTheBattlesCells
            : whole_->result.jumpsPastATable.empty() ? whole_->result.readsBeyondTheBattlesCells
                                                      : whole_->result.readsBeyondTheBattlesCellsAfterTheJump;
        reads.push_back(UnwrittenRead{.at = cell, .value = value});
    }
}

void DamageOracle::noteGuestAccess(std::uint32_t cell, std::uint8_t value, bool write) {
    if (fieldStack_) {
        FieldStackRun& run = *fieldStack_;
        // The return standing in at Battle_ext pops the way into the field's code or the loop's head, and the one
        // at a step's end pops the call's own return: bytes the oracle laid, read by no instruction of the battle's.
        if (run.oracleReadsLeft > 0 && !write && onTheStack(cell)) {
            --run.oracleReadsLeft;
            return;
        }
        // ExecBattle's instructions before BattleMain: the field's reads are its own, and its writes lay the
        // frame the battle runs below.
        if (run.inTheField) {
            if (write) {
                gateWritten_.insert(cell);
                if (cell >= kFieldStackPage && cell < kFieldStackPage + kStackPageSize) {
                    stackPages_[kStackPageSize + cell - kFieldStackPage] = value;
                }
            }
            return;
        }
    }
    if (cell >= kGateEnd) {
        noteAccessBeyond(cell, value, write);
    }
    if (!gateCalling_) {
        return;
    }
    // A routine run alone on a laid loop step: the cells it writes, for the write-set gate.
    if (onALaidStep_ && write && !answering_ && cell < kGateEnd) {
        writtenSincePoint_.insert(cell);
    }
    // A whole battle's gates: the battle program's writes up to the comparison point, and its reads
    // after it of a cell nothing has written since. The graphics
    // program's writes inside an answer count as writes since the point; its reads are its own.
    if (start_ && cell < kGateEnd) {
        StartResult& start = *start_;
        if (!start.reachedTheLoop) {
            if (write && !answering_) {
                start.battleWrites.insert(cell);
            }
        } else if (write) {
            writtenSincePoint_.insert(cell);
        } else if (!answering_ && !writtenSincePoint_.contains(cell)) {
            start.readsAfterThePoint.push_back(UnwrittenRead{.at = cell, .value = value});
        }
    }
    // A whole battle's gates, step by step: the battle program's writes since the last frame wait, and
    // its reads since then of a cell nothing has written since. Before the first frame wait there is no
    // point to carry from, and the reads are the start's read-set gate's.
    if (whole_ && cell < kGateEnd) {
        if (!answering_) {
            recentAccesses_[recentNext_] = RecentAccess{.cell = cell, .value = value, .write = write};
            recentNext_ = (recentNext_ + 1) % kRecentAccesses;
        }
        // The first jump's `jsr` pushing its return, the high byte first.
        if (write && dispatchPushNext_ && !answering_ && onTheStack(cell)) {
            dispatchPushedAt_ = cell;
            dispatchPushNext_ = false;
        }
        CartridgeStep& pending = whole_->pending;
        const bool copiedCarried = !answering_ && noteTargetsCopy(cell, value, write);
        // Magic's tsb into $11A4 after its battle event: its read, carried or not, reaches nothing.
        const bool magicEventUndodgeable =
            !answering_ && !write && magicEventUndodgeablePending_ && cell == cartridge::cells::kAttackRecordFlags3;
        if (magicEventUndodgeable) {
            magicEventUndodgeablePending_ = false;
        }
        if (copiedCarried || magicEventUndodgeable) {
            // The copy's read of a carried byte, held by the copy rule; or Magic's tsb's, passed by its rule.
        } else if (write) {
            writtenSincePoint_.insert(cell);
            if (!answering_) {
                pending.writes.insert(cell);
            }
            // The stack's pages as the guest writes them: a read of the machine here answers a tick old.
            if (cell >= kResetStackPage && cell < kResetStackPage + kStackPageSize) {
                stackPages_[cell - kResetStackPage] = value;
            } else if (cell >= kFieldStackPage && cell < kFieldStackPage + kStackPageSize) {
                stackPages_[kStackPageSize + cell - kFieldStackPage] = value;
            }
        } else if (!answering_ && !whole_->result.steps.empty() && !writtenSincePoint_.contains(cell)) {
            pending.carriedReads.push_back(UnwrittenRead{.at = cell, .value = value});
            // The first read the gate reports: a cell wholly on kCellsNotCompared. A cell compared in part is
            // held by its compared bits (carriedReads()).
            if (pending.stackAtFirstCarriedRead.empty() && !onTheStack(cell) && !leftAsTheMachineHasItInAStep(cell) &&
                notComparedBits(cell) == kEveryBit) {
                pending.stackAtFirstCarriedRead.assign(stackPages_.begin(), stackPages_.end());
                if (!traced_.empty()) {
                    pending.tracedBeforeFirstCarriedRead = traced_.back();
                }
                for (std::size_t i = 0; i < kRecentAccesses; ++i) {
                    const RecentAccess& access = recentAccesses_[(recentNext_ + i) % kRecentAccesses];
                    char text[24];
                    std::snprintf(text, sizeof text, "%c %04X %02X", access.write ? 'w' : 'r', access.cell & 0xFFFF,
                                  access.value);
                    pending.accessesBeforeFirstCarriedRead.emplace_back(text);
                }
            }
        }
    }
    // The command after a refresh (equipmentChange()): Magic's read of $11A4 after its battle event reaches
    // nothing, as the whole battle's branch above holds it.
    if (commandAfterARefresh_ && !write && magicEventUndodgeablePending_ && cell == cartridge::cells::kAttackRecordFlags3) {
        magicEventUndodgeablePending_ = false;
        return;
    }
    // The graphics program's reads inside an answer are its own; its writes there are written cells to the
    // battle program's reads after them.
    if (write) {
        gateWritten_.insert(cell);
    } else if (!answering_ && !gateWritten_.contains(cell)) {
        const bool first = unwrittenReads_.emplace(cell, value).second;
        // After a whole battle's jump past a table and before any BRK or COP: the landing's read-set.
        if (first && whole_ && cell < kGateEnd && !whole_->result.jumpsPastATable.empty() && !whole_->result.breakTaken) {
            whole_->result.readsAfterTheJump.push_back(UnwrittenRead{.at = cell, .value = value});
        }
    }
}

bool DamageOracle::noteTargetsCopy(std::uint32_t cell, std::uint8_t value, bool write) {
    CartridgeStep& pending = whole_->pending;
    const bool inTargets = cell >= cartridge::cells::kActionTargets && cell < cartridge::cells::kActionTargets + cartridge::cells::kActionSlots * 2;
    // Each byte of the copy goes on its own: $B8 into a slot's low byte, $B9 into its high.
    const auto byteOfTargets = static_cast<std::size_t>((cell - cartridge::cells::kActionTargets) % 2);
    switch (targetsCopy_.stage) {
    case TargetsCopy::Stage::Reading:
        if (!write && (cell == cartridge::cells::kTargets || cell == cartridge::cells::kTargets + 1)) {
            const bool carried = !whole_->result.steps.empty() && !writtenSincePoint_.contains(cell);
            if (++targetsCopy_.accesses == 2) {
                targetsCopy_.stage = TargetsCopy::Stage::Storing;
                targetsCopy_.accesses = 0;
            }
            if (carried) {
                targetsCopy_.carried[cell - cartridge::cells::kTargets] = true;
                pending.carriedTargetCopies.push_back(UnwrittenRead{.at = cell, .value = value});
                return true;
            }
        }
        return false;
    case TargetsCopy::Stage::Storing:
        if (write && inTargets) {
            if (targetsCopy_.carried[byteOfTargets]) {
                pending.cellsHoldingCarriedTargets.insert(cell);
            } else {
                pending.cellsHoldingCarriedTargets.erase(cell);
            }
            if (++targetsCopy_.accesses == 2) {
                targetsCopy_ = TargetsCopy{};
            }
        }
        return false;
    case TargetsCopy::Stage::None:
        // Anything else that writes a slot's targets replaces what a copy left there.
        if (write && inTargets) {
            pending.cellsHoldingCarriedTargets.erase(cell);
        }
        return false;
    }
    return false;
}

std::vector<UnwrittenRead> DamageOracle::unwrittenReads() const {
    std::vector<UnwrittenRead> reads;
    for (const auto& [cell, value] : unwrittenReads_) {
        reads.push_back(UnwrittenRead{.at = cell, .value = value});
    }
    return reads;
}

void DamageOracle::writeByte(std::uint32_t at, std::uint8_t value) {
    const std::array<std::uint8_t, 1> bytes{value};
    writeBytes(retropp::MemoryRegion{.at = at, .size = 1}, bytes);
}

void DamageOracle::writeWord(std::uint32_t at, std::uint16_t value) {
    const std::array<std::uint8_t, 2> bytes{static_cast<std::uint8_t>(value & 0xFF),
                                            static_cast<std::uint8_t>(value >> 8)};
    writeBytes(retropp::MemoryRegion{.at = at, .size = 2}, bytes);
}

std::uint8_t DamageOracle::readByte(std::uint32_t at) {
    return machine_.read(retropp::MemoryRegion{.at = at, .size = 1})[0];
}

std::uint16_t DamageOracle::readWord(std::uint32_t at) {
    const std::vector<std::uint8_t> bytes = machine_.read(retropp::MemoryRegion{.at = at, .size = 2});
    return static_cast<std::uint16_t>(bytes[0] | bytes[1] << 8);
}

}  // namespace ostinato::trace
