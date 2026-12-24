// The cartridge's battle script read into the port's commands, as the graphics program reads it when the
// battle asks for the script to play (battle graphics command $04, BtlGfx_04 btlgfx_main.asm:22386-22419).
//
//     const cartridge::ScriptBytes bytes{.queue = queue, .paramsBlocks = blocks, .numeralBuffers = numerals,
//                                        .messageVariables = variables};
//     const std::vector<cartridge::ScriptCommandRead> script = cartridge::readScript(bytes);
//     // script[i].command is the port's command the queue's i-th command shows, or none.
//
// The queue is four bytes a command from $7E:2D6E, up to the command $FF. An animation ($06), a bounce
// off Reflect ($09), a Launcher's hits ($15) and the pointer step ($07) each take the next sixteen-byte
// params block from $7E:2C6E (NextGfxCmdData :22434-22440, from :27078, :25243 and :22595); the ready
// stance ($0C) reads the next block and leaves it (GfxCmd_0c :21841-21873). Every numerals-at-once
// command ($03) takes the next twenty-byte buffer from $7E:2BCE, one word a battler
// (ShowDmgNumeralsMulti battle_main.asm:16301-16319). A message's two numbers are the first two of
// the four message variables, three bytes each from $7E:2F35.
//
// Each command carries what its handler reads, and every other field of the port's command is left at
// its default: an animation's item, its Chain Saw kill and whether it shows its attack are fields the
// port works out beside the bytes.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "battle/battle_script.h"

namespace ostinato::cartridge {

// One command of the cartridge's queue: its four bytes, and the port's command they read as. The command a byte
// runs is its slot, the byte's low seven bits (scriptSlotOf() in script_families.h): $81 reads as $01 does, and
// $16-$1A and $96-$9A read as the pose reset ($0E), whose handler they run. A command the port's script has no kind
// for reads as none: the four whose handlers return at once ($00, $04, $05, $08), the params step ($07), which only
// moves on to the next params block, an attack's message text ($0A), a name of a kind the port has none for (3, and
// 6 on), and a slot past the table's 27 rows ($1B-$7F). The battle program writes none of them; a landing past one
// of its tables can.
struct ScriptCommandRead {
    std::array<std::uint8_t, 4> bytes{};
    std::optional<battle::BattleScriptCommand> command;
};

// What a script is read from: the queue, the params blocks and the numeral buffers as the cells hold them, and
// the four message variables' first six bytes.
struct ScriptBytes {
    std::span<const std::uint8_t> queue;
    std::span<const std::uint8_t> paramsBlocks;
    std::span<const std::uint8_t> numeralBuffers;
    std::array<std::uint8_t, 6> messageVariables{};
};

[[nodiscard]] std::vector<ScriptCommandRead> readScript(const ScriptBytes& bytes);

// A Bushido animation's attack byte with this bit set plays the stance alone, with no technique: Bushido
// readying Retort (Cmd_07 battle_main.asm:3911-3916, CmdAnim_07 btlgfx_main.asm:27456-27459), which the
// port's animation holds as AttackAnimation::showsAttack false. Every other Bushido animation holds the
// technique's index among the techniques', the attack less Dispatch's (Cmd_07 :3899-3904).
inline constexpr std::uint8_t kBushidoStanceOnlyBit = 0x80;

// The script command that changes the monsters shown to the formation's (GfxCmd_12
// btlgfx_main.asm:22118-22167), queued by a formation change (Cmd_20 :13241-13244) and by the final
// battle's next stage (InitBattle :6185-6193). Every one lays the new monsters out (:22146-22149); one
// whose first byte has bit 7 is the final battle's next stage: it scrolls the background on, loads the
// party's sheets again and starts battle time again first (:22121-22124, _c19275 :22038-22104). Its fourth
// byte is the monsters it shows (:22128-22130).
inline constexpr std::uint8_t kFinalBattleScrollCommand = 0x12;
inline constexpr std::uint8_t kNextStageBit = 0x80;
inline constexpr std::size_t kMonstersShownByte = 3;

// Whether battle event `event` stops battle time while its script plays: every event but Gau's arrival ($1B) and
// Wrexsoul's ($1F) (GfxCmd_0f btlgfx_main.asm:38204-38208).
[[nodiscard]] bool battleEventStopsTime(std::uint8_t event);

// Whether a script stops battle time for all its frames, read from the cartridge's script queue ($7E:2D6E,
// four bytes a command, $FF at the end): it plays a battle event that stops time (battleEventStopsTime()). A
// script that follows the final battle's scroll command ($0C, BtlGfx_0c btlgfx_main.asm:135) stops time as
// well, which the queue does not show: the scroll asked for tells it, until the loop's next frame wait.
[[nodiscard]] bool scriptStopsTime(std::span<const std::uint8_t> queue);

}  // namespace ostinato::cartridge
