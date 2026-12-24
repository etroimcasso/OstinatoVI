// The script reader's families, one function each, that readScript() walks the queue with, in namespace
// detail. Each takes one queue command and what it plays with, and gives the port's command it shows,
// or none for a command of the family the port has no kind for.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "battle/battle_script.h"

namespace ostinato::cartridge::detail {

using QueueCommand = std::array<std::uint8_t, 4>;

// The script commands readScript() reads, as the graphics program's table numbers them (GfxCmdTbl
// btlgfx_main.asm:21884-21911); a family compares a command's slot (scriptSlotOf()) with them.
inline constexpr std::uint8_t kNameScriptCommand = 0x01;
inline constexpr std::uint8_t kMessageScriptCommand = 0x02;
inline constexpr std::uint8_t kNumeralsTogetherScriptCommand = 0x03;
inline constexpr std::uint8_t kAnimationScriptCommand = 0x06;
inline constexpr std::uint8_t kParamsStepScriptCommand = 0x07;
inline constexpr std::uint8_t kReflectedScriptCommand = 0x09;
inline constexpr std::uint8_t kOneNumeralScriptCommand = 0x0B;
inline constexpr std::uint8_t kReadyStanceScriptCommand = 0x0C;
inline constexpr std::uint8_t kStepBackScriptCommand = 0x0D;
inline constexpr std::uint8_t kPoseResetScriptCommand = 0x0E;
inline constexpr std::uint8_t kBattleEventScriptCommand = 0x0F;
inline constexpr std::uint8_t kMonsterDialogScriptCommand = 0x10;
inline constexpr std::uint8_t kMonsterNameScriptCommand = 0x11;
inline constexpr std::uint8_t kFormationScriptCommand = 0x12;
inline constexpr std::uint8_t kEntranceScriptCommand = 0x13;
inline constexpr std::uint8_t kMonsterAnimationScriptCommand = 0x14;
inline constexpr std::uint8_t kScatteredScriptCommand = 0x15;
// The table's last five rows run the pose reset's handler too (GfxCmd_0e :25520-25525).
inline constexpr std::uint8_t kFirstPoseResetRow = 0x16;
inline constexpr std::uint8_t kLastPoseResetRow = 0x1A;
// The table's rows: a slot of kScriptTableRows or more lies past it, and the dispatcher jumps through the
// words after the table (GfxCmd_14 :21917 on).
inline constexpr std::uint8_t kScriptTableRows = 0x1B;
inline constexpr std::uint8_t kScriptEnd = 0xFF;

// The slot a script byte runs is its low seven bits: ExecGfxCmd (btlgfx_main.asm:22425-22428) is `asl; tax;
// jmp (GfxCmdTbl,x)` with the accumulator eight bits wide over a high byte `clr_ax` zeroed (:22411,
// macros.inc:27-34), so the shift drops bit 7 and the wide X is twice the slot. Only $FF, read before the
// shift (:22403), ends the script.
inline constexpr std::uint8_t kScriptCommandSlotMask = 0x7F;
[[nodiscard]] inline constexpr std::uint8_t scriptSlotOf(std::uint8_t byte) { return byte & kScriptCommandSlotMask; }

// The commands whose handlers return at once (GfxCmd_00 and _04 :22602-22604, _05 and _08 :22212-22214).
inline constexpr std::array<std::uint8_t, 4> kScriptCommandsThatDoNothing{0x00, 0x04, 0x05, 0x08};

// A name in the window at the top: $01 and $11 (script_text.cpp).
std::optional<battle::BattleScriptCommand> nameRead(const QueueCommand& command);

// A battle message, $02, with the first two message variables (script_text.cpp).
battle::BattleScriptCommand messageRead(const QueueCommand& command, std::span<const std::uint8_t, 6> variables);

// An animation with its block, $06; a bounce off Reflect or a Launcher's hits with theirs, $09 and $15
// (script_attack.cpp).
battle::BattleScriptCommand animationRead(const QueueCommand& command, std::span<const std::uint8_t> block);
battle::BattleScriptCommand bounceRead(const QueueCommand& command, std::span<const std::uint8_t> block);

// A numeral shown one at a time, $0B; every battler's at once from its buffer, $03 (script_attack.cpp).
battle::BattleScriptCommand numeralRead(const QueueCommand& command);
battle::BattleScriptCommand numeralsTogetherRead(std::span<const std::uint8_t> buffer);

// The ready stance with the block it reads, $0C; the step back, $0D; a pose reset, $0E and $16-$1A
// (script_party.cpp).
battle::BattleScriptCommand partyRead(const QueueCommand& command, std::span<const std::uint8_t> block);

// A battle event, a monster's dialog, a formation change, monsters entering or leaving and a monster
// animation: $0F, $10, $12, $13 and $14 (script_monsters.cpp).
battle::BattleScriptCommand monstersRead(const QueueCommand& command);

}  // namespace ostinato::cartridge::detail
