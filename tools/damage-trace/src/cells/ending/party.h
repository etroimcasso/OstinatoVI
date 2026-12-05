// The cells a won battle's rewards read and write besides the records: the win's flags, the message
// variables, the party bytes and slots, the Morph supply, the SwdTechs, Blitzes, rages and dances
// known, the gil and the monster slots.
//
// The addresses are $7E:xxxx cells in namespace cells: a file that names them says
// `using namespace cells;` inside ostinato::trace.
#pragma once

#include <cstddef>
#include <cstdint>

#include "cells/damage/per_target.h"

namespace ostinato::trace::cells {

// The win's flags, a bit each.
inline constexpr std::uint8_t kCurseDispelledBit = 0x01;
inline constexpr std::uint8_t kMagicPointsEarnedBit = 0x08;
inline constexpr std::uint8_t kCatHoodCountedBit = 0x10;
inline constexpr std::uint8_t kTechniqueToldBit = 0x40;
inline constexpr std::uint8_t kBlitzToldBit = 0x80;
inline constexpr std::uint32_t kMessageVariableSize = 3;
// The party's cells beyond the records and the spells known: each record's party byte, the Morph
// supply, the SwdTechs and Blitzes known, the rages known (32 bytes from here) and the dances known.
inline constexpr std::uint32_t kRecordPartyBytes = kWorkRam + 0x1850;
inline constexpr std::uint32_t kMorphSupply = kWorkRam + 0x1CF6;
inline constexpr std::uint32_t kSwdtechsKnown = kWorkRam + 0x1CF7;
inline constexpr std::uint32_t kBlitzesKnown = kWorkRam + 0x1D28;
inline constexpr std::uint32_t kRagesKnown = kWorkRam + 0x1D2C;
inline constexpr std::uint32_t kDancesKnown = kWorkRam + 0x1D4C;
inline constexpr std::uint32_t kGilSize = 3;
// The SwdTechs' names, eight of six bytes (game::Party::swdTechNames), between the SwdTechs and the Blitzes
// known.
inline constexpr std::uint32_t kSwdTechNames = kWorkRam + 0x1CF8;
inline constexpr std::uint32_t kSwdTechNameBytes = 48;
// The configuration (game::Party::config): its ten settings bytes in game::ConfigurationByte's order, then
// the eight window palettes, seven two-byte colors each. A battle's start reads the battle and message
// byte, the menu and wallpaper byte and the controllers, color and order byte, every start a final-battle
// stage's included (InitBattle :6108-6123, :14101; the graphics program's _c10fe0 btlgfx_main.asm:2193-2195),
// the graphics program reads the message speed at every message (mess_wait :22948-22962), the font color
// and the wallpaper's palette (LoadMenuGfx :8901-8933), and a win's learning through an esper row past the
// twenty-seven writes any of them (LearnGenjuMagic :15661-15678).
inline constexpr std::uint32_t kConfiguration = kWorkRam + 0x1D4D;
inline constexpr std::uint32_t kConfigurationSettingsBytes = 10;
inline constexpr std::uint32_t kMenuAndWallpaper = kConfiguration + 1;
inline constexpr std::uint8_t kBattleWallpaperBits = 0x07;
inline constexpr std::uint32_t kWindowPalettes = kWorkRam + 0x1D57;
inline constexpr std::uint32_t kWindowPaletteBytes = 112;
// The battle switches' twenty variables.
inline constexpr std::uint32_t kSwitchVariables = kWorkRam + 0x3EB4;
inline constexpr std::uint16_t kEmptyMonsterSlot = 0xFFFF;

inline constexpr std::size_t kItemsBelowEmpty = 255;
inline constexpr std::size_t kActors = 16;
inline constexpr std::size_t kMonsterIds = 384;

}  // namespace ostinato::trace::cells
