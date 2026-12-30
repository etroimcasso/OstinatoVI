#include "game/configuration.h"

namespace ostinato::game {

namespace {

// The battle and message byte: the command set in bit 7, the message speed in bits 4-6, the battle mode in
// bit 3 and the battle speed in bits 0-2.
constexpr std::uint8_t kShortCommandSetBit = 0x80;
constexpr int kMessageSpeedPlace = 4;
constexpr std::uint8_t kSpeedBits = 0x07;
constexpr std::uint8_t kWaitBit = 0x08;

// The menu and wallpaper byte: the gauge hidden in bit 7, the cursor memory in bit 6, mono in bit 5, reequip
// empty in bit 4 and the wallpaper in bits 0-3.
constexpr std::uint8_t kGaugeHiddenBit = 0x80;
constexpr std::uint8_t kCursorMemoryBit = 0x40;
constexpr std::uint8_t kMonoBit = 0x20;
constexpr std::uint8_t kReequipEmptyBit = 0x10;
constexpr std::uint8_t kWallpaperBits = 0x0F;

// A button byte: the first button's mapping in the high four bits, the second's in the low four.
constexpr int kFirstButtonPlace = 4;
constexpr std::uint8_t kButtonBits = 0x0F;

// The controllers, color and order byte: two controllers in bit 7, custom buttons in bit 6, the color
// selected in bits 3-5 and the spell order in bits 0-2.
constexpr std::uint8_t kTwoControllersBit = 0x80;
constexpr std::uint8_t kCustomButtonsBit = 0x40;
constexpr int kColorSelectedPlace = 3;
constexpr std::uint8_t kColorSelectedBits = 0x07;
constexpr std::uint8_t kSpellOrderBits = 0x07;

constexpr int kHighBytePlace = 8;
constexpr std::uint16_t kLowByte = 0x00FF;
constexpr std::uint16_t kHighByte = 0xFF00;

constexpr std::uint8_t bit(bool on, std::uint8_t mask) {
    return on ? mask : 0;
}

constexpr std::uint8_t buttons(PadButton first, PadButton second) {
    return static_cast<std::uint8_t>((static_cast<std::uint8_t>(first) & kButtonBits) << kFirstButtonPlace |
                                     (static_cast<std::uint8_t>(second) & kButtonBits));
}

constexpr PadButton firstButton(std::uint8_t byte) {
    return static_cast<PadButton>(byte >> kFirstButtonPlace & kButtonBits);
}

constexpr PadButton secondButton(std::uint8_t byte) {
    return static_cast<PadButton>(byte & kButtonBits);
}

}  // namespace

std::uint8_t byteOf(const Configuration& config, ConfigurationByte which) {
    switch (which) {
        case ConfigurationByte::BattleAndMessage:
            return static_cast<std::uint8_t>(bit(config.commandSet == CommandSet::Short, kShortCommandSetBit) |
                                             (config.messageSpeed & kSpeedBits) << kMessageSpeedPlace |
                                             bit(config.battleMode == BattleMode::Wait, kWaitBit) |
                                             (config.battleSpeed & kSpeedBits));
        case ConfigurationByte::MenuAndWallpaper:
            return static_cast<std::uint8_t>(bit(!config.gaugeShown, kGaugeHiddenBit) |
                                             bit(config.cursor == CursorMemory::Memory, kCursorMemoryBit) |
                                             bit(config.sound == SoundOutput::Mono, kMonoBit) |
                                             bit(config.reequip == Reequip::Empty, kReequipEmptyBit) |
                                             (config.wallpaper & kWallpaperBits));
        case ConfigurationByte::SecondControllerSlots:
            return config.secondControllerSlots.bits;
        case ConfigurationByte::ButtonsAB:
            return buttons(config.buttonMapping.a, config.buttonMapping.b);
        case ConfigurationByte::ButtonsXY:
            return buttons(config.buttonMapping.x, config.buttonMapping.y);
        case ConfigurationByte::ButtonsLR:
            return buttons(config.buttonMapping.l, config.buttonMapping.r);
        case ConfigurationByte::ButtonsStartSelect:
            return buttons(config.buttonMapping.start, config.buttonMapping.select);
        case ConfigurationByte::ControllersColorAndOrder:
            return static_cast<std::uint8_t>(bit(config.twoControllers, kTwoControllersBit) |
                                             bit(config.customButtons, kCustomButtonsBit) |
                                             (config.colorSelected & kColorSelectedBits) << kColorSelectedPlace |
                                             (config.spellOrder & kSpellOrderBits));
        case ConfigurationByte::FontColorLow:
            return static_cast<std::uint8_t>(config.fontColor.word & kLowByte);
        case ConfigurationByte::FontColorHigh:
            return static_cast<std::uint8_t>(config.fontColor.word >> kHighBytePlace);
    }
    return 0;
}

void setByte(Configuration& config, ConfigurationByte which, std::uint8_t byte) {
    switch (which) {
        case ConfigurationByte::BattleAndMessage:
            config.commandSet = (byte & kShortCommandSetBit) != 0 ? CommandSet::Short : CommandSet::Window;
            config.messageSpeed = static_cast<std::uint8_t>(byte >> kMessageSpeedPlace & kSpeedBits);
            config.battleMode = (byte & kWaitBit) != 0 ? BattleMode::Wait : BattleMode::Active;
            config.battleSpeed = static_cast<std::uint8_t>(byte & kSpeedBits);
            return;
        case ConfigurationByte::MenuAndWallpaper:
            config.gaugeShown = (byte & kGaugeHiddenBit) == 0;
            config.cursor = (byte & kCursorMemoryBit) != 0 ? CursorMemory::Memory : CursorMemory::Reset;
            config.sound = (byte & kMonoBit) != 0 ? SoundOutput::Mono : SoundOutput::Stereo;
            config.reequip = (byte & kReequipEmptyBit) != 0 ? Reequip::Empty : Reequip::Optimum;
            config.wallpaper = static_cast<std::uint8_t>(byte & kWallpaperBits);
            return;
        case ConfigurationByte::SecondControllerSlots:
            config.secondControllerSlots.bits = byte;
            return;
        case ConfigurationByte::ButtonsAB:
            config.buttonMapping.a = firstButton(byte);
            config.buttonMapping.b = secondButton(byte);
            return;
        case ConfigurationByte::ButtonsXY:
            config.buttonMapping.x = firstButton(byte);
            config.buttonMapping.y = secondButton(byte);
            return;
        case ConfigurationByte::ButtonsLR:
            config.buttonMapping.l = firstButton(byte);
            config.buttonMapping.r = secondButton(byte);
            return;
        case ConfigurationByte::ButtonsStartSelect:
            config.buttonMapping.start = firstButton(byte);
            config.buttonMapping.select = secondButton(byte);
            return;
        case ConfigurationByte::ControllersColorAndOrder:
            config.twoControllers = (byte & kTwoControllersBit) != 0;
            config.customButtons = (byte & kCustomButtonsBit) != 0;
            config.colorSelected = static_cast<std::uint8_t>(byte >> kColorSelectedPlace & kColorSelectedBits);
            config.spellOrder = static_cast<std::uint8_t>(byte & kSpellOrderBits);
            return;
        case ConfigurationByte::FontColorLow:
            config.fontColor.word = static_cast<std::uint16_t>((config.fontColor.word & kHighByte) | byte);
            return;
        case ConfigurationByte::FontColorHigh:
            config.fontColor.word =
                static_cast<std::uint16_t>((config.fontColor.word & kLowByte) | byte << kHighBytePlace);
            return;
    }
}

}  // namespace ostinato::game
