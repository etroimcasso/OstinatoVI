// The player's configuration as the saved game keeps it: the battle and message settings, the menu's
// settings and the wallpaper, which character the second controller drives, the button mapping, the two
// controllers and the spell order, the font color and the eight window palettes. Part of game::Party
// (game/character_record.h), saved and loaded with it.
//
// The game keeps the settings in ten bytes, each holding several settings in its bits, then the font
// color and the palettes as color words. Every field here is one setting; byteOf() and setByte() give and
// take a settings byte whole, every bit of it kept, so a byte written by anything (the config menu, or a
// battle whose spell learning lands on it) reads back unchanged.
//
//     game::Configuration config;               // a new game's settings
//     config.battleMode = game::BattleMode::Active;
//     config.messageSpeed = 4;
//     std::uint8_t settings = game::byteOf(config, game::ConfigurationByte::BattleAndMessage);  // 0x42
//     game::setByte(config, game::ConfigurationByte::MenuAndWallpaper, 0x83);
//     config.gaugeShown;                         // false: bit 7 hides the gauge
//     config.battleWallpaper();                  // WallpaperId::WALLPAPER_3
//
// A default Configuration holds the settings a new game writes, but for the window palettes: a new game
// copies those from the cartridge, so a default Configuration's are zero until they are written.
// text::defaultWindowPalettes() (text/window_art.h) gives the eight a new game writes:
//
//     config.windowPalettes = text::defaultWindowPalettes(content.windowArt);
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "data/cartridge_color.h"
#include "ostinato/wallpaper_id.h"

namespace ostinato::game {

// The battle menu's command set: every command opens its window, or the short set.
enum class CommandSet : std::uint8_t {
    Window = 0,
    Short = 1,
};

// Whether battle time runs on while a command's window is open.
enum class BattleMode : std::uint8_t {
    Active = 0,
    Wait = 1,
};

// Whether a menu's cursor starts where it was left.
enum class CursorMemory : std::uint8_t {
    Reset = 0,
    Memory = 1,
};

enum class SoundOutput : std::uint8_t {
    Stereo = 0,
    Mono = 1,
};

// What the equipment menu's Remove All leaves: the best equipment, or nothing.
enum class Reequip : std::uint8_t {
    Optimum = 0,
    Empty = 1,
};

// A controller button, as the button mapping names one. A mapping holds four bits per button, so a value
// past Select, which the config menu never writes, is kept as it is.
enum class PadButton : std::uint8_t {
    Start = 0,
    A = 1,
    B = 2,
    X = 3,
    Y = 4,
    L = 5,
    R = 6,
    Select = 7,
};

// The characters the second controller drives when two controllers are on: one bit per party slot, slot 0
// in bit 0. The game keeps them in one byte whose top four bits nothing reads; they are kept.
struct SecondControllerSlots {
    std::uint8_t bits = 0;

    // Does the second controller drive the character in party slot `slot` (0-3)?
    constexpr bool controls(std::uint8_t slot) const {
        return slot < 4 && (bits & static_cast<std::uint8_t>(1u << slot)) != 0;
    }

    constexpr bool operator==(const SecondControllerSlots&) const = default;
};

// The button each of the controller's eight buttons acts as, when the custom mapping is on. The defaults
// are a new game's.
struct ButtonMapping {
    PadButton a = PadButton::A;
    PadButton b = PadButton::B;
    PadButton x = PadButton::X;
    PadButton y = PadButton::Y;
    PadButton l = PadButton::L;
    PadButton r = PadButton::R;
    PadButton start = PadButton::Start;
    PadButton select = PadButton::R;

    constexpr bool operator==(const ButtonMapping&) const = default;
};

// A window palette: the seven colors a window's pixel values 1 to 7 draw in (text/window_art.h).
inline constexpr std::size_t kWindowPaletteColors = 7;
using WindowPalette = std::array<CartridgeColor, kWindowPaletteColors>;

// The font color a new game sets: white.
inline constexpr CartridgeColor kNewGameFontColor{0x7FFF};

struct Configuration {
    CommandSet commandSet = CommandSet::Window;
    std::uint8_t messageSpeed = 2;  // 0 (fastest) to 7; the config menu offers 0 to 5 and shows them 1-6
    BattleMode battleMode = BattleMode::Wait;
    std::uint8_t battleSpeed = 2;   // 0 (fastest) to 7; the config menu offers 0 to 5 and shows them 1-6

    bool gaugeShown = true;
    CursorMemory cursor = CursorMemory::Reset;
    SoundOutput sound = SoundOutput::Stereo;
    Reequip reequip = Reequip::Optimum;
    // The windows' wallpaper, 0 to 15 as the menu reads it; the config menu offers 0 to 7. A battle and the
    // field read its low three bits (battleWallpaper()).
    std::uint8_t wallpaper = 0;

    SecondControllerSlots secondControllerSlots;
    ButtonMapping buttonMapping;

    bool twoControllers = false;
    bool customButtons = false;     // the controller goes through buttonMapping
    std::uint8_t colorSelected = 0; // the color the config menu edits: 0 the font, c the window's color c
    std::uint8_t spellOrder = 0;    // 0 to 7; the config menu offers 0 to 5 and shows them 1-6

    // The color a battle's and the field's text draw in.
    CartridgeColor fontColor = kNewGameFontColor;
    // The palette each wallpaper's windows draw through, wallpaper w's at index w.
    std::array<WindowPalette, kWallpaperCount> windowPalettes{};

    // The wallpaper a battle's windows and the field's dialog window draw: the low three bits of
    // `wallpaper`.
    constexpr WallpaperId battleWallpaper() const {
        return static_cast<WallpaperId>(wallpaper & (kWallpaperCount - 1));
    }

    constexpr bool operator==(const Configuration&) const = default;
};

// The ten bytes the game keeps the settings and the font color in, in the order it keeps them.
enum class ConfigurationByte : std::uint8_t {
    BattleAndMessage = 0,      // command set, message speed, battle mode, battle speed
    MenuAndWallpaper = 1,      // gauge, cursor, sound, reequip, wallpaper
    SecondControllerSlots = 2,
    ButtonsAB = 3,             // A in the high four bits, B in the low four
    ButtonsXY = 4,
    ButtonsLR = 5,
    ButtonsStartSelect = 6,
    ControllersColorAndOrder = 7,  // two controllers, custom buttons, the color selected, the spell order
    FontColorLow = 8,
    FontColorHigh = 9,
};
inline constexpr std::size_t kConfigurationBytes = 10;

// The settings byte `which` as the game keeps it.
std::uint8_t byteOf(const Configuration& config, ConfigurationByte which);

// Every setting the byte `which` holds, set from `byte`. Any byte reads back unchanged through byteOf().
void setByte(Configuration& config, ConfigurationByte which, std::uint8_t byte);

}  // namespace ostinato::game
