// A battle laid into the cartridge's cells: every cell a field of battle::BattleState determines, written as the
// cartridge's battle program holds it, through a CellWriter.
//
//     const cartridge::ScriptPlaces places{start.aiScriptPointers};
//     cartridge::StateLayer layer{cells, places};
//     layer.writeBattleState(state);
//
// The cells are written by the same writers each routine's own reading of the battle takes — the attack frame's,
// the AI's, the scripts' and the ending's — and then, for the cells where the cartridge's encoding of the state is
// not theirs, as the cartridge holds them. Where a field says a place holds nothing, the cell holds what the
// cartridge's start leaves there.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "retropp/memory_region.h"

#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/items_obtained.h"
#include "battle/past_the_records.h"
#include "battle/player_intake.h"
#include "game/character_record.h"

#include "cartridge/cell_writer.h"
#include "cartridge/cells/ai/ai.h"
#include "cartridge/lay/laid.h"
#include "cartridge/lay/script_places.h"

namespace ostinato::cartridge {

// The formation's four bytes as the battle keeps them at $2F48 (LoadBattleProp :7973-7977): the formation's own,
// the second with the fanfare bit Shadow's leaving sets (:12000-12001), and the setup in force over the second's bit
// 7 and the third, as Gau's coming back writes them (InitParty :7786-7792).
[[nodiscard]] std::array<std::uint8_t, 4> formationBytesAsTheBattleKeepsThem(const battle::BattleState& state);

// `slot`'s script as the cartridge keeps its places: each part's first step and each resume's step, at the place
// `places` gives a step; an empty part at kNoPlace and no resume at 0. Throws std::logic_error when `places` knows
// nothing and the slot holds a script.
[[nodiscard]] AiScriptPlaces scriptPlacesOf(const battle::BattleState& state, battle::BattlerSlot slot,
                                            const ScriptPlaces& places);

class StateLayer {
public:
    // A layer writing through `cells`, laying each script's places from `places`. Both are kept by reference and
    // must outlive the layer.
    StateLayer(CellWriter& cells, const ScriptPlaces& places) noexcept : cells_(cells), places_(places) {}

    // The byte above the random numbers' position ($00BF), which no step of a battle writes: laid at every step
    // when given.
    std::optional<std::uint8_t> byteAboveRngPosition;
    // The facings the graphics program's frames write ($2F50-$2F51) were handed the state's: laid from it.
    bool facingsHandedOver = false;

    // `state` laid into the battle's cells.
    void writeBattleState(const battle::BattleState& state);

    // `actions` laid into the player's records, in order, from the record the battle program reads next ($3A6A), the
    // records after them marked as waiting for none: the actions the battle's menus hand the battle program, which its
    // clock takes in (GetPlayerAction battle_main.asm:12620-12634). writeBattleState() lays the state's actions so.
    void layChosenActions(std::span<const battle::PlayerAction> actions);
    // `actions` laid into the player's records after those still waiting, in order: the records the battle menus write
    // on a frame (_c16d56 btlgfx_main.asm:16724-16730, the menu's own count of records written, four places round),
    // which the battle program has not reached yet. A record waits from the one the battle program reads next ($3A6A)
    // while its slot byte has bit 7 clear (GetPlayerAction battle_main.asm:12621-12623); the ring wraps, so a record
    // laid with four waiting goes into the place read next, over the oldest.
    void layFinishedActions(std::span<const battle::PlayerAction> actions);

    // The field's cells a battle's start reads, from `scenario`.
    void writeStartScenario(const StartScenario& scenario);

    // `past` laid into work RAM's second bank past the party's records: the record for a slot no record holds, and
    // the bytes of the record below the first there.
    void writePastTheRecords(const battle::PastTheRecords& past);

    // The cells each routine's reading of a battle takes, from its scenario.
    void writeAttackCells(const DamageScenario& scenario);
    void writeScenario(const DamageScenario& scenario);
    void writeTargetCells(const DamageScenario& scenario);
    void writeApplyCells(const DamageScenario& scenario);
    void writeAimCells(const DamageScenario& scenario);
    void writeStatusCells(const DamageScenario& scenario);
    void writeEffectCells(const DamageScenario& scenario);
    void writeTargetEffectCells(const DamageScenario& scenario);
    void writeAiCells(const AiScenario& scenario);
    void writeAiScriptCells(const battle::BattleState& state);
    // The field's party played ($1A6D) and each record's party byte ($1850-$185F).
    void writePartyMembership(const game::Party& party);
    void writeEndingScenario(const EndingScenario& scenario);
    void writeParty(const PartyCells& cells);
    void writeItemsObtained(const battle::ItemsObtained& list);
    // The items-obtained list's last three places, which a battle's start leaves as they are.
    void writeItemsObtainedTail(const battle::ItemsObtainedTail& tail);
    void writeInventory(const std::array<battle::BattleItem, game::kInventorySlots>& inventory);
    // The inventory as its item records, byte for byte.
    void writeInventory(const std::array<battle::ItemRecord, game::kInventorySlots>& records);
    // The two hands' records of the party member in party slot `position` ($2B86 and $2B9A on, five bytes a hand).
    void writeHands(int position, const battle::ItemRecord& weaponHand, const battle::ItemRecord& shieldHand);
    // Party slot `position`'s weapon hand record alone.
    void writeWeaponHand(int position, const battle::ItemRecord& weaponHand);

    // One cell, a word or a run written as the state.
    void writeByte(std::uint32_t at, std::uint8_t value);
    void writeWord(std::uint32_t at, std::uint16_t value);
    void writeBytes(const retropp::MemoryRegion& place, std::span<const std::uint8_t> bytes);
    // The writes of an attack, command, script or message in flight.
    void writeInFlightBytes(const retropp::MemoryRegion& place, std::span<const std::uint8_t> bytes);
    void writeInFlightByte(std::uint32_t at, std::uint8_t value);
    void writeInFlightWord(std::uint32_t at, std::uint16_t value);
    [[nodiscard]] std::uint8_t readByte(std::uint32_t at);

private:
    // The cells where the cartridge's encoding of the state is not the writers' above, laid as the cartridge holds
    // them, and the cells no field determines left out.
    void writeStateAsTheCartridgeHoldsIt(const battle::BattleState& state);
    // The cells of that pass no routine's scenario writes: the party's command menus, spell lists and skills; each
    // battler's clocks and counters; the battle's flags, lines, records and memory.
    void layMenusAsTheCartridgeHoldsIt(const battle::BattleState& state);
    void layBattlersAsTheCartridgeHoldsIt(const battle::BattleState& state);
    void layBattleAsTheCartridgeHoldsIt(const battle::BattleState& state);
    // The battle's one list of actions: the interrupting actions, and each battler's turn actions and
    // counterattacks.
    void layActionsAsTheCartridgeHoldsIt(const battle::BattleState& state);
    // One line, laid from the start the cells hold at `startCell`: its slots in `ring` from there, and its end in
    // the byte after the start.
    void layLine(std::uint32_t startCell, std::uint32_t ring, const battle::BattlerQueue& line);
    // A ring's position as the cells hold it.
    [[nodiscard]] std::uint8_t positionByte(std::uint32_t at);
    void layAsTheCartridgeHoldsIt(std::uint32_t at, std::span<const std::uint8_t> bytes);
    void layByteAsTheCartridgeHoldsIt(std::uint32_t at, std::uint8_t value);
    void layWordAsTheCartridgeHoldsIt(std::uint32_t at, std::uint16_t value);
    // A byte of the graphics program's laid from the state (the slot shown as an enemy, the slots with graphics,
    // each party block's row and place flag).
    void layByteTheGraphicsProgramKeeps(std::uint32_t at, std::uint8_t value);
    void leaveOut(std::uint32_t at, std::uint32_t count) { cells_.leaveOut(at, count); }
    void leaveOutBits(std::uint32_t at, std::uint8_t bits) { cells_.leaveOutBits(at, bits); }
    void leaveOutAsCarriedToNothing(std::uint32_t at, std::uint32_t count) {
        cells_.leaveOutAsCarriedToNothing(at, count);
    }
    void holdPosition(std::uint32_t at, std::uint32_t count) { cells_.holdPosition(at, count); }

    CellWriter& cells_;
    const ScriptPlaces& places_;
};

}  // namespace ostinato::cartridge
