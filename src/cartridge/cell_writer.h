// Where the laying of a battle into the cartridge's cells goes: a machine's work RAM, or a reader that keeps what
// would be laid without writing anything. cartridge::StateLayer lays through one.
//
//     class MachineCells final : public cartridge::CellWriter {
//     public:
//         void write(std::uint32_t at, std::span<const std::uint8_t> bytes, cartridge::CellWrite) override {
//             machine_.write(retropp::MemoryRegion{.at = at, .size = static_cast<std::uint32_t>(bytes.size())}, bytes);
//         }
//         ...
//     };
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <stdexcept>

#include "data/ai_scripts.h"

namespace ostinato::cartridge {

// The battle's cells, $7E:0000-3FFF, one byte per cell.
using BattleCells = std::array<std::uint8_t, 0x4000>;

// What a write lays: the battle's state; something a routine has in flight — an attack, a command, a script or a
// message — which is laid on the machine and is no part of the state; or the state as the cartridge holds it where
// another writer's encoding of the same cell differs, which overrules every other writer of the cell.
enum class CellWrite : std::uint8_t { State, InFlight, AsTheCartridgeHoldsIt };

class CellWriter {
public:
    virtual ~CellWriter() = default;

    // `bytes` laid from `at`, one cell each.
    virtual void write(std::uint32_t at, std::span<const std::uint8_t> bytes, CellWrite kind) = 0;
    // The cell at `at` as it stands.
    [[nodiscard]] virtual std::uint8_t read(std::uint32_t at) = 0;

    // `bytes` laid from `at` past the battle's cells, in work RAM's second bank: the field's, which the battle
    // reads and the battle's state does not hold.
    virtual void layPastTheBattlesCells(std::uint32_t at, std::span<const std::uint8_t> bytes) = 0;
    // `count` cells from `at` past the battle's cells held as laid, though nothing is written there.
    virtual void holdPastTheBattlesCells(std::uint32_t at, std::uint32_t count) { static_cast<void>(at), static_cast<void>(count); }
    // A new start: nothing past the battle's cells is held as laid.
    virtual void forgetWhatWasLaidPastTheBattlesCells() {}

    // `count` cells from `at` that no field of the state determines.
    virtual void leaveOut(std::uint32_t at, std::uint32_t count) { static_cast<void>(at), static_cast<void>(count); }
    // `bits` of the cell at `at` that have no meaning in the state being laid.
    virtual void leaveOutBits(std::uint32_t at, std::uint8_t bits) { static_cast<void>(at), static_cast<void>(bits); }
    // `count` cells from `at` whose bytes a later read carries to nothing the battle holds.
    virtual void leaveOutAsCarriedToNothing(std::uint32_t at, std::uint32_t count) {
        static_cast<void>(at), static_cast<void>(count);
    }
    // `count` cells from `at` that hold a ring's position: where a line starts or the next record is read.
    virtual void holdPosition(std::uint32_t at, std::uint32_t count) { static_cast<void>(at), static_cast<void>(count); }
    // A cell of the graphics program's, laid from the state.
    virtual void keptByTheGraphicsProgram(std::uint32_t at) { static_cast<void>(at); }

    // Where `step` lies in the cartridge's bank of monster scripts, as the script places hold it. A writer that knows
    // no places throws std::logic_error.
    [[nodiscard]] virtual std::uint16_t placeOfScriptStep(const AiStep& step) {
        static_cast<void>(step);
        throw std::logic_error("the places of the cartridge's monster scripts are not known to this writer");
    }

    // True for a writer that writes nothing to a machine: the cells a routine has in flight are not laid, and what
    // lies past the party's records is left alone.
    [[nodiscard]] virtual bool laysNothing() const { return false; }
    // The cells a ring's positions are taken from instead of the machine, for a writer that lays nothing against a
    // battle's cells; none otherwise.
    [[nodiscard]] virtual const BattleCells* positionsFrom() const { return nullptr; }
};

}  // namespace ostinato::cartridge
