// The player's configuration as the saved game keeps it: each settings byte's bits, the round trip of every
// byte, and a new game's settings. Every expectation names the line it is read from: the RAM map
// (notes/field-ram.txt:953-990), the config menu (menu/config.asm), a new game (menu/menu_sram.asm) and the
// controller code (menu/ctrl.asm).

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>

#include "game/configuration.h"
#include "ostinato/wallpaper_id.h"

namespace ostinato::test {
namespace {

using game::BattleMode;
using game::byteOf;
using game::CommandSet;
using game::Configuration;
using game::ConfigurationByte;
using game::CursorMemory;
using game::PadButton;
using game::Reequip;
using game::setByte;
using game::SoundOutput;

constexpr std::array<ConfigurationByte, game::kConfigurationBytes> kEveryByte = {
    ConfigurationByte::BattleAndMessage, ConfigurationByte::MenuAndWallpaper,
    ConfigurationByte::SecondControllerSlots, ConfigurationByte::ButtonsAB,
    ConfigurationByte::ButtonsXY, ConfigurationByte::ButtonsLR,
    ConfigurationByte::ButtonsStartSelect, ConfigurationByte::ControllersColorAndOrder,
    ConfigurationByte::FontColorLow, ConfigurationByte::FontColorHigh,
};

// --- the round trip -----------------------------------------------------------------------------------

TEST(Configuration, EveryValueOfEveryByteReadsBackUnchanged) {
    for (const ConfigurationByte which : kEveryByte) {
        for (int value = 0; value < 256; ++value) {
            Configuration config;
            setByte(config, which, static_cast<std::uint8_t>(value));
            EXPECT_EQ(byteOf(config, which), value) << "byte " << static_cast<int>(which);
        }
    }
}

TEST(Configuration, SettingOneByteLeavesTheOthersAsTheyWere) {
    const Configuration before;
    for (const ConfigurationByte which : kEveryByte) {
        Configuration config;
        setByte(config, which, static_cast<std::uint8_t>(~byteOf(before, which)));
        for (const ConfigurationByte other : kEveryByte) {
            if (other != which) {
                EXPECT_EQ(byteOf(config, other), byteOf(before, other))
                    << "byte " << static_cast<int>(which) << " moved byte " << static_cast<int>(other);
            }
        }
    }
}

// --- each byte's bits ---------------------------------------------------------------------------------

TEST(Configuration, TheBattleAndMessageByteIsCommandSetMessageSpeedModeAndBattleSpeed) {
    // $1D4D cmmmwbbb (field-ram.txt:955-959); bit 7 the short command set (battle_main.asm:6108-6110), bit 3
    // Wait (config.asm:567-586).
    Configuration config;
    setByte(config, ConfigurationByte::BattleAndMessage, 0x80);
    EXPECT_EQ(config.commandSet, CommandSet::Short);
    EXPECT_EQ(config.messageSpeed, 0);
    EXPECT_EQ(config.battleMode, BattleMode::Active);
    EXPECT_EQ(config.battleSpeed, 0);

    setByte(config, ConfigurationByte::BattleAndMessage, 0x70);
    EXPECT_EQ(config.commandSet, CommandSet::Window);
    EXPECT_EQ(config.messageSpeed, 7);

    setByte(config, ConfigurationByte::BattleAndMessage, 0x08);
    EXPECT_EQ(config.battleMode, BattleMode::Wait);
    EXPECT_EQ(config.messageSpeed, 0);

    setByte(config, ConfigurationByte::BattleAndMessage, 0x07);
    EXPECT_EQ(config.battleSpeed, 7);
    EXPECT_EQ(config.battleMode, BattleMode::Active);
}

TEST(Configuration, TheMenuAndWallpaperByteIsGaugeCursorSoundReequipAndWallpaper) {
    // $1D4E gcsrwwww (field-ram.txt:960-965): bit 7 the gauge off (config.asm:693-711), bit 6 cursor Memory
    // (:742-761), bit 5 Mono (:717-736), bit 4 reequip Empty (:767-786), bits 0-3 the wallpaper as the menu
    // reads it (field_menu.asm:1688-1689).
    Configuration config;
    setByte(config, ConfigurationByte::MenuAndWallpaper, 0x80);
    EXPECT_FALSE(config.gaugeShown);
    EXPECT_EQ(config.cursor, CursorMemory::Reset);

    setByte(config, ConfigurationByte::MenuAndWallpaper, 0x40);
    EXPECT_TRUE(config.gaugeShown);
    EXPECT_EQ(config.cursor, CursorMemory::Memory);

    setByte(config, ConfigurationByte::MenuAndWallpaper, 0x20);
    EXPECT_EQ(config.sound, SoundOutput::Mono);
    EXPECT_EQ(config.cursor, CursorMemory::Reset);

    setByte(config, ConfigurationByte::MenuAndWallpaper, 0x10);
    EXPECT_EQ(config.reequip, Reequip::Empty);
    EXPECT_EQ(config.sound, SoundOutput::Stereo);

    setByte(config, ConfigurationByte::MenuAndWallpaper, 0x0F);
    EXPECT_EQ(config.wallpaper, 15);
    EXPECT_EQ(config.reequip, Reequip::Optimum);
}

TEST(Configuration, ABattleAndTheFieldReadTheWallpapersLowThreeBits) {
    // btlgfx_main.asm:2193-2195 and field/reset.asm:584-586 take $1D4E & 7.
    Configuration config;
    config.wallpaper = 0x0B;
    EXPECT_EQ(config.battleWallpaper(), WallpaperId::WALLPAPER_3);
    config.wallpaper = 0x07;
    EXPECT_EQ(config.battleWallpaper(), WallpaperId::WALLPAPER_7);
}

TEST(Configuration, TheSecondControllersByteHoldsOneBitPerPartySlot) {
    // $1D4F ----4321 (field-ram.txt:966-970), read through _c3a53d by UpdateCtrlBattle (ctrl.asm:44-48).
    Configuration config;
    setByte(config, ConfigurationByte::SecondControllerSlots, 0xF5);
    EXPECT_TRUE(config.secondControllerSlots.controls(0));
    EXPECT_FALSE(config.secondControllerSlots.controls(1));
    EXPECT_TRUE(config.secondControllerSlots.controls(2));
    EXPECT_FALSE(config.secondControllerSlots.controls(3));
    EXPECT_FALSE(config.secondControllerSlots.controls(4));
}

TEST(Configuration, EachButtonByteHoldsTheFirstButtonHighAndTheSecondLow) {
    // $1D50 aaaabbbb, $1D51 xxxxyyyy, $1D52 llllrrrr, $1D53 tttteeee (field-ram.txt:971-982).
    Configuration config;
    setByte(config, ConfigurationByte::ButtonsAB, 0x70);
    EXPECT_EQ(config.buttonMapping.a, PadButton::Select);
    EXPECT_EQ(config.buttonMapping.b, PadButton::Start);
    setByte(config, ConfigurationByte::ButtonsXY, 0x21);
    EXPECT_EQ(config.buttonMapping.x, PadButton::B);
    EXPECT_EQ(config.buttonMapping.y, PadButton::A);
    setByte(config, ConfigurationByte::ButtonsLR, 0x65);
    EXPECT_EQ(config.buttonMapping.l, PadButton::R);
    EXPECT_EQ(config.buttonMapping.r, PadButton::L);
    setByte(config, ConfigurationByte::ButtonsStartSelect, 0x43);
    EXPECT_EQ(config.buttonMapping.start, PadButton::Y);
    EXPECT_EQ(config.buttonMapping.select, PadButton::X);
}

TEST(Configuration, AButtonValueIsTheJoypadBitTheControllerCodeSetsForIt) {
    // _c3a5b4 (ctrl.asm:258): $1000 Start, $0080 A, $8000 B, $0040 X, $4000 Y, $0020 L, $0010 R, $2000 Select;
    // field-ram.txt:972 agrees.
    EXPECT_EQ(static_cast<int>(PadButton::Start), 0);
    EXPECT_EQ(static_cast<int>(PadButton::A), 1);
    EXPECT_EQ(static_cast<int>(PadButton::B), 2);
    EXPECT_EQ(static_cast<int>(PadButton::X), 3);
    EXPECT_EQ(static_cast<int>(PadButton::Y), 4);
    EXPECT_EQ(static_cast<int>(PadButton::L), 5);
    EXPECT_EQ(static_cast<int>(PadButton::R), 6);
    EXPECT_EQ(static_cast<int>(PadButton::Select), 7);
}

TEST(Configuration, TheControllersColorAndOrderByteIsTwoControllersCustomButtonsColorAndOrder) {
    // $1D54 mbcccsss (field-ram.txt:983-987): bit 7 two controllers (config.asm:821), bit 6 custom buttons
    // (ctrl.asm:28-31), bits 3-5 the color selected (config.asm:1287-1296), bits 0-2 the spell order
    // (battle_main.asm:14101-14103).
    Configuration config;
    setByte(config, ConfigurationByte::ControllersColorAndOrder, 0x80);
    EXPECT_TRUE(config.twoControllers);
    EXPECT_FALSE(config.customButtons);

    setByte(config, ConfigurationByte::ControllersColorAndOrder, 0x40);
    EXPECT_FALSE(config.twoControllers);
    EXPECT_TRUE(config.customButtons);

    setByte(config, ConfigurationByte::ControllersColorAndOrder, 0x38);
    EXPECT_EQ(config.colorSelected, 7);
    EXPECT_EQ(config.spellOrder, 0);

    setByte(config, ConfigurationByte::ControllersColorAndOrder, 0x07);
    EXPECT_EQ(config.colorSelected, 0);
    EXPECT_EQ(config.spellOrder, 7);
}

TEST(Configuration, TheFontColorIsAWordLowByteFirst) {
    // $1D55-$1D56 (field-ram.txt:988), written as a word (menu_sram.asm:88-89).
    Configuration config;
    setByte(config, ConfigurationByte::FontColorLow, 0x34);
    setByte(config, ConfigurationByte::FontColorHigh, 0x92);
    EXPECT_EQ(config.fontColor.word, 0x9234);
}

// --- a new game ---------------------------------------------------------------------------------------

TEST(Configuration, ADefaultConfigurationIsANewGamesSettings) {
    // InitSaveSlot (menu_sram.asm:82-113): the font color $7FFF, the mapping $12 $34 $56 $06, $1D4D
    // %00101010, and $1D54, $1D4E and $1D4F zero.
    const Configuration config;
    EXPECT_EQ(byteOf(config, ConfigurationByte::BattleAndMessage), 0x2A);
    EXPECT_EQ(byteOf(config, ConfigurationByte::MenuAndWallpaper), 0x00);
    EXPECT_EQ(byteOf(config, ConfigurationByte::SecondControllerSlots), 0x00);
    EXPECT_EQ(byteOf(config, ConfigurationByte::ButtonsAB), 0x12);
    EXPECT_EQ(byteOf(config, ConfigurationByte::ButtonsXY), 0x34);
    EXPECT_EQ(byteOf(config, ConfigurationByte::ButtonsLR), 0x56);
    EXPECT_EQ(byteOf(config, ConfigurationByte::ButtonsStartSelect), 0x06);
    EXPECT_EQ(byteOf(config, ConfigurationByte::ControllersColorAndOrder), 0x00);
    EXPECT_EQ(byteOf(config, ConfigurationByte::FontColorLow), 0xFF);
    EXPECT_EQ(byteOf(config, ConfigurationByte::FontColorHigh), 0x7F);
}

TEST(Configuration, ANewGamesSettingsAreWaitModeAndSpeedsOfTwo) {
    // %00101010: Wait, message speed 2 and battle speed 2, which the config menu shows as 3.
    const Configuration config;
    EXPECT_EQ(config.battleMode, BattleMode::Wait);
    EXPECT_EQ(config.messageSpeed, 2);
    EXPECT_EQ(config.battleSpeed, 2);
    EXPECT_EQ(config.commandSet, CommandSet::Window);
    EXPECT_TRUE(config.gaugeShown);
    EXPECT_EQ(config.battleWallpaper(), WallpaperId::WALLPAPER_0);
}

}  // namespace
}  // namespace ostinato::test
