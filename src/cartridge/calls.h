// The calls the cartridge's battle program makes to the graphics program, and the graphics program to the sound
// program, as a machine running the cartridge records them at their entries (cartridge/machine.h).
#pragma once

#include <array>
#include <cstdint>

namespace ostinato::cartridge {

// One call the battle program made to the graphics program (ExecBtlGfx, $C2:6411), as the call
// found the cells the graphics program reads: the command, the party slot it is for ($7E:0010), the
// first five bytes of the battle script ($7E:2D6E — a message is script command 2, the message, and
// the script's end in the fifth), the item record an obtained item is handed over in ($7E:2E72) and
// the four message variables, three bytes each ($7E:2F35), and the two flag bytes the celebration reads (BtlGfx_08,
// btlgfx_main.asm:248-250, :259-261): the formation's flags ($7E:2F49), whose fanfare bit keeps the fanfare and battle
// event 1 from playing, and the field's battle flags ($7E:11E4), whose music bit keeps the fanfare from playing.
struct GraphicsCall {
    // The command byte as the entry found it; the row it runs is its slot, the low seven bits (slotOf() in
    // graphics_commands.h).
    std::uint8_t command = 0;
    std::uint8_t slot = 0;
    std::array<std::uint8_t, 5> script{};
    std::array<std::uint8_t, 5> item{};
    std::array<std::uint8_t, 12> messageVariables{};
    std::uint8_t formationFlags = 0;
    std::uint8_t fieldFlags = 0;
    // The stack pointer the graphics program is entered with (ExecBtlGfx_ext), below what ExecBtlGfx pushes and
    // its long call (battle_main.asm:16369-16383): a frame wait's lies kGraphicsProgramBytesToTheWait below it.
    std::uint16_t stackPointer = 0;
    // The index registers at the entry, wide, as the battle program reaches it: ExecBtlGfx writes neither, so they are
    // what the battle program held at its call (battle_main.asm:16370-16383).
    std::uint16_t x = 0;
    std::uint16_t y = 0;
    // The status ExecBtlGfx saved as it was called (`php`, :16372), four bytes above `stackPointer`: the battle
    // program's own at its call.
    std::uint8_t status = 0;
    // The accumulator at the entry, both bytes, `command` its low one. ExecBtlGfx gives the battle program back every
    // register but this one as it returns (`plp; ply; plx`, :16384-16386), so a call resumed goes on with it.
    std::uint16_t accumulator = 0;
};

// A call of the sound program's entry (ExecSound_ext, sound/sound_main.asm:81-82) as the graphics program makes
// it: the command, the song and the volume from $1300-$1302.
struct SoundCall {
    std::uint8_t command = 0;
    std::uint8_t song = 0;
    std::uint8_t volume = 0;
    friend bool operator==(const SoundCall&, const SoundCall&) = default;
};

}  // namespace ostinato::cartridge
