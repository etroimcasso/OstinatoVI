// The bytes a battle reads and writes past the party's sixteen character records, and the record it reads
// below the first.
//
// A party slot no record holds keeps a record offset that reaches past the party's records: a character a
// scripted battle seats though no record holds them, and a slot nobody fills, take their HP, MP, statuses,
// commands, esper and hands from the record that lies one byte before the first record, carried into work
// RAM's second bank (PastTheRecords::recordForNoRecord), and hand them back to it. The equipment refresh of
// such a slot goes through the slot's record index instead (battle/record_index.h), which for an index of
// none reaches the record below the first (RecordBelowTheFirst): its weapon and the high bytes of its maxima
// lie past the records in the second bank too.
//
// In the shipped game these bytes are other programs' memory: the field's first map layer's tiles in the
// second bank, and in the first the stack the battle runs on and one byte the field's map load leaves.
//
// A battle starts from what BattleStart::pastTheRecords holds, keeps it in BattleState::pastTheRecords while
// it runs, and hands it back in BattleResult::pastTheRecords for the next battle to start from:
//
//     BattleStart start;
//     start.pastTheRecords = lastResult.pastTheRecords;  // or what the field holds there
//     BattleState state = startBattle(start, party, switches, text, sprites, executor);
//     ...
//     BattleResult result = writeBack(state);
//     // result.pastTheRecords.recordForNoRecord.hp: a seat no record holds, its HP at the battle's end
//
// A BattleStart written by hand keeps the zeros a console just switched on holds there.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "battle/battler_set.h"
#include "game/character_record.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/game_version.h"
#include "ostinato/item_id.h"

namespace ostinato::battle {

// A record whose every byte is zero, as a console just switched on holds past the party's records: actor 0,
// level 0, the commands, esper and equipment each the byte 0 names (Fight, Ramuh, the Dirk).
game::CharacterRecord zeroedRecord();

// How many bytes PastTheRecords::upperPlanesOfTheEquipmentRows holds: two bit planes of two pixel rows.
inline constexpr std::size_t kUpperPlaneBytesOfTheEquipmentRows = 4;

// The bytes of work RAM's second bank a battle reads and writes past the party's records, and four more
// beside them that the first party member's sprite sheet reads.
struct PastTheRecords {
    // The record a party slot no record holds is read and written through: the 37 bytes after the field's
    // last record ($7F:15FF-$7F:1623). A seated character with no record takes its HP, MP, both maxima and
    // their boosts, level, statuses, commands, esper and hands from it and hands its status, HP and MP back
    // to it; an empty slot's two hand records are made from its shield and weapon. Zeros by default
    // (zeroedRecord()).
    game::CharacterRecord recordForNoRecord = zeroedRecord();

    // Three bytes of the record below the first (RecordBelowTheFirst) that its sixteen-bit index carries into
    // this bank: its weapon ($7F:15FA), and the high bytes of its maximum HP and maximum MP ($7F:15E7,
    // $7F:15EB), whose top two bits its equipment refresh replaces with the boost its relics give.
    ItemId weaponBelowTheFirst = ItemId::DIRK;
    std::uint8_t maxHpHighByteBelowTheFirst = 0;
    std::uint8_t maxMpHighByteBelowTheFirst = 0;

    // Four more bytes of the bank, sixteen past the record for no record's helmet ($7F:1630-$7F:1633). In
    // the first party member's sprite sheet they are the two upper bit planes of the two pixel rows whose
    // lower planes are that record's helmet and armor, and its two relics
    // (battle/first_slot_sheet_tiles.h). The battle neither reads nor writes them; it carries them. A
    // redraw of the first member's sheet for the Clear look takes out of the helmet every bit set in the
    // first two, and out of the first relic every bit set in the last two, and zeroes all four; a load of
    // that sheet zeroes them. In the shipped game they hold the field's map tiles until that first load or
    // redraw. Zeros by default.
    std::array<std::uint8_t, kUpperPlaneBytesOfTheEquipmentRows> upperPlanesOfTheEquipmentRows{};

    bool operator==(const PastTheRecords&) const = default;
};

// The record below the first record ($7E:15DB-$7E:15FF), as the equipment refresh of a party slot whose
// record index is none reads it. Each field is the byte the refresh reads as it; the weapon and the maxima's
// high bytes lie past the bank (PastTheRecords).
//
// In the shipped game the bytes are the stack the battle runs on and one byte below it, so each holds what
// the running program left there when the refresh reads it (recordBelowTheFirstAtTheStart()).
struct RecordBelowTheFirst {
    // The record's actor ($15DB): any byte, read as a place in the character properties, past the
    // sixty-four records the table holds for a byte of 64 and up (data/character.h). After the start it is
    // whatever was last left there: the byte the frame interrupt saves at the frame wait before the refresh
    // — 0 at a loop step's and at a win's or a loss's wrap-up, 2 at a special ending's — or, when that
    // wait's own work pushed that deep after it, what the work left (BattleInput::actorLeftBelowTheRecords).
    std::uint8_t actor = 0;
    std::uint8_t vigor = 0;       // $15F5
    std::uint8_t speed = 0;       // $15F6
    std::uint8_t stamina = 0;     // $15F7
    std::uint8_t magicPower = 0;  // $15F8
    std::uint8_t status1 = 0;     // $15EF, the first status byte, whose Imp the refresh reads
    ItemId shield = ItemId::DIRK;  // $15FB
    ItemId helmet = ItemId::DIRK;  // $15FC
    ItemId armor = ItemId::DIRK;   // $15FD
    ItemId relic1 = ItemId::DIRK;  // $15FE
    ItemId relic2 = ItemId::DIRK;  // $15FF

    bool operator==(const RecordBelowTheFirst&) const = default;
};

// The record below the first as a battle's start reads it, the field having called the battle with the
// party at `partyZLevel`: its actor is the byte the field leaves below the first record
// (`actorBelowTheRecords`), and the rest is what the field's call of the battle and the battle's start lay
// on the stack by the time the refresh reads it — the field's frame (the return of its call of the battle,
// its status, data bank and direct page), the return of the field's call into the battle program, the
// battle's own status, and the returns of its calls of the start and of the refresh. The calls' places
// are the cartridge's (RomAsset's call-site regions). Throws std::runtime_error for a version whose call
// sites have no known place (the Japanese cartridge).
RecordBelowTheFirst recordBelowTheFirstAtTheStart(std::uint8_t actorBelowTheRecords, std::uint8_t partyZLevel,
                                                  GameVersion version);

// The record below the first as an equipment refresh at a step of the battle's loop reads it, the field having
// called the battle with the party at `partyZLevel`: the field's frame and the battle's own status as at the
// start, and the returns of the loop's call of the refresh and of the refresh's call of the equipment sums in
// place of the start's. Its actor is `actorLeftByTheFrame` when the frame's work left a byte there after the
// frame interrupt, and otherwise the interrupt's: 0, the high byte of the direct page it saves while the loop
// waits for the frame before the step. A later stage of the final battle reads the same. Throws
// std::runtime_error for a version whose call sites have no known place (the Japanese cartridge).
RecordBelowTheFirst recordBelowTheFirstAtALoopStep(std::optional<std::uint8_t> actorLeftByTheFrame,
                                                   std::uint8_t partyZLevel, GameVersion version);

// Which call reached the battle's wrap-up (the close every ending but a Leap's and the rages' runs): the win
// (WinBattle's, battle_main.asm:15296), the loss (LoseBattle's, :15592), or a special ending — an end-of-battle
// event or the final battle's next stage (BattleEnd_04's, :11984, and BattleEnd_06's, :12206), whose two calls
// lay the same frame. The wrap-up's equipment refresh runs on the frame of the call that reached it.
enum class WrapUpCaller : std::uint8_t { TheWin, TheLoss, ASpecialEnding };

// The record below the first as the wrap-up's equipment refresh reads it after `caller` reached the wrap-up,
// the field having called the battle with the party at `partyZLevel`: the field's frame and the battle's own
// status as at a loop step; the high byte of the loop's call of the end check's return as the vigor; and as
// the first status byte the low byte of the win's or the loss's call of the wrap-up's return, or at a special
// ending the bank of the refresh's call of the equipment sums' return. Its actor is `actorLeftByTheFrame` when
// the frame's work left a byte there after the frame interrupt, and otherwise the interrupt's at the wrap-up's
// frame waits: 0 after a win or a loss, 2 at a special ending. Throws std::runtime_error for a version whose
// call sites have no known place (the Japanese cartridge).
//
//     const RecordBelowTheFirst below = recordBelowTheFirstAtTheWrapUp(WrapUpCaller::TheWin, std::nullopt, 2,
//                                                                      GameVersion::US_1_1);
//     // below.status1: 0x73, whose Imp bit is set, so an empty slot refreshed after a win sums as an Imp
RecordBelowTheFirst recordBelowTheFirstAtTheWrapUp(WrapUpCaller caller, std::optional<std::uint8_t> actorLeftByTheFrame,
                                                   std::uint8_t partyZLevel, GameVersion version);

// What a frame's work leaves below the records
//
// The cell the record below the first takes its actor from ($15DB) lies under the stack at the loop's frame wait,
// so work on that frame that pushes deep enough writes it after the frame interrupt. Each
// function below is the byte one such writer leaves there; the battle keeps the last one written in a tick as
// BattleState::actorLeftBelowTheRecords, and the presentation hands its own through
// BattleInput::actorLeftBelowTheRecords. On a cartridge whose calls have no known place (the Japanese cartridge)
// the battle writes no byte for a menu opening or a run roll, and a refresh that would read the cell throws.
//
//     state.actorLeftBelowTheRecords = actorTheIntakeLeaves(BattleCommandId::ROW, false);    // 0x14
//     state.actorLeftBelowTheRecords = actorTheIntakeLeaves(BattleCommandId::MAGIC, false);  // 0, a spell cost's
//     state.actorLeftBelowTheRecords = actorTheIntakeLeaves(BattleCommandId::MAGIC, true);   // 0x02, Mimic's
//
// The commands whose intake works out a spell cost (GetMPCost battle_main.asm:12978-12986): Magic, Lore, Summon and
// X-Magic.
inline constexpr std::array<BattleCommandId, 4> kCommandsWithASpellCost{BattleCommandId::MAGIC, BattleCommandId::LORE,
                                                                       BattleCommandId::SUMMON, BattleCommandId::X_MAGIC};

// What the intake of a command with a spell cost leaves: the high byte of the attacker's slot offset, which the
// spell cost pushes as a word (GetMPCost :12991), 0 for every party member.
inline constexpr std::uint8_t kActorASpellCostCommandLeaves = 0;

// The byte taking in `chosen` leaves: the command's own byte, which the command's bit lookup pushes (GetBitPtr
// :13476), or kActorASpellCostCommandLeaves for a command in kCommandsWithASpellCost, whose spell cost pushes after
// it. `mimicking` is Mimic's mark as the command is taken in: the spell cost clears the mark and returns before its
// push (GetMPCost :12975-12977), so a command priced under it leaves its own byte. X-Magic's second spell, taken in
// as X-Magic, is priced after the first has cleared the mark, and leaves kActorASpellCostCommandLeaves either way.
std::uint8_t actorTheIntakeLeaves(BattleCommandId chosen, bool mimicking);

// The byte a run roll leaves: the low byte of the return of the random number's call of the multiplication (RandA
// :12399), 0x75 on the US cartridges. Throws std::runtime_error for a version whose call sites have no known place
// (the Japanese cartridge).
std::uint8_t actorTheRunRollLeaves(GameVersion version);

// How many bytes each battler takes in the battle program's per-battler tables: a battler's slot offset is this many
// times its index.
inline constexpr std::uint8_t kBytesPerBattlerInTheTables = 2;

// The byte a damage-over-time action queued for `slot` leaves (poison, Sap, Regen, the seize drain): the slot's offset
// in the battle program's per-battler tables, which the spell cost's work for the queued action pushes (GetMPCost
// :12972).
std::uint8_t actorADamageOverTimeActionLeaves(BattlerSlot slot);

// The byte a gauge filling that opens a member's menu leaves: the high byte of the return of the menu queue update's
// last call of the slot update (btlgfx_main.asm:513), 0x02 on the US cartridges. Throws std::runtime_error for a
// version whose call sites have no known place (the Japanese cartridge).
std::uint8_t actorAMenuOpeningLeaves(GameVersion version);

// The byte a look refresh's sheet load leaves at the loop's frame wait: the data bank the load saves (LoadCharGfx
// btlgfx_main.asm:8531), $7E, which the battle program sets at its start (BattleMain battle_main.asm:58-60) and the
// graphics program keeps. It lands below the records because the load's two pushes and its wide index register come
// first (:8519-8521) and the look step's own call and saved registers above them (_c13157 :6953-6967). The hand on
// one of a script's four closing frames is read by nothing: the battle takes no step on those frames, and the next
// frame's look step starts with no hand.
inline constexpr std::uint8_t kActorASheetLoadLeaves = 0x7E;

}  // namespace ostinato::battle
