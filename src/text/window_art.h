// The dialog box's artwork and colors, as the player's cartridge holds them: eight wallpapers of 28
// tiles each, and each wallpaper's palette. Nothing here is compiled in — the cartridge is read once
// at launch (assets::ingestCartridge) and this is the view over what it held.
//
// A wallpaper's art draws through seven colors: every pixel is 1 to 7, and pixel value v takes the
// window's v-th color. The colors are the player's to choose and the saved game keeps them, one window
// palette per wallpaper (game::Configuration::windowPalettes); a new game writes the cartridge's.
//
//     const WindowArt& art = content.windowArt;
//     const game::Configuration& config = party.config;
//     const IndexedImage sheet = buildWindowSheet(art, config.battleWallpaper());
//     const WindowColors colors =
//         windowColors(config.windowPalettes[static_cast<std::size_t>(config.battleWallpaper())]);
//     // tile WindowTile::X is cell static_cast<int>(X) of the sheet
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "retropp/palette.h"

#include "game/configuration.h"
#include "ostinato/wallpaper_id.h"
#include "ostinato/window_tile.h"
#include "text/font.h"

namespace ostinato::text {

// --- the cartridge's artwork --------------------------------------------------------------------

// A wallpaper is kWindowTileCount tiles of kWindowTileBytes each: eight rows of 8 pixels in four
// bit planes, the first two planes interleaved row by row in the first 16 bytes and the other two
// in the next 16. The art uses the first three planes; the fourth is never read.
inline constexpr std::size_t kWindowTileBytes = 32;
inline constexpr std::size_t kWallpaperBytes = kWindowTileCount * kWindowTileBytes;
inline constexpr int kWindowTilePx = 8;

// Each wallpaper's palette is 16 colors of two bytes, five bits each of red, green and blue, red in
// the low bits. The window draws through colors 1 to kWindowColorCount of it.
inline constexpr std::size_t kWallpaperPaletteColors = 16;
inline constexpr std::size_t kColorBytes = 2;
inline constexpr std::size_t kWallpaperPaletteBytes = kWallpaperPaletteColors * kColorBytes;
inline constexpr std::size_t kWindowColorCount = 7;

// The window's colors, first to seventh: the colors pixel values 1 to 7 draw in.
using WindowColors = std::array<retropp::Rgba8, kWindowColorCount>;

// The artwork and palettes, as views over the cartridge's bytes. The bytes must outlive this
// object.
struct WindowArt {
    std::span<const std::uint8_t> tiles;     // kWallpaperCount wallpapers, kWallpaperBytes each
    std::span<const std::uint8_t> palettes;  // kWallpaperCount palettes, kWallpaperPaletteBytes each
};

// --- the sheet ----------------------------------------------------------------------------------

// The wallpaper sheet puts all kWindowTileCount tiles on one row, tile t in cell t. A pixel is a
// color number 1 to 7; no pixel is blank.
IndexedImage buildWindowSheet(const WindowArt& art, WallpaperId wallpaper);

// --- the colors ---------------------------------------------------------------------------------

// The colors a window palette draws in: each color word's three five-bit channels spread over 0 to
// 255, fully opaque. A word's top bit draws nothing, so any word the saved game holds is a color.
WindowColors windowColors(const game::WindowPalette& palette);

// The cartridge's window palette for `wallpaper`, as a new game writes it into the saved game: colors
// 1 to 7 of the wallpaper's palette, each word whole.
game::WindowPalette defaultWindowPalette(const WindowArt& art, WallpaperId wallpaper);

// The cartridge's eight window palettes, wallpaper w's at index w: what a new game writes into
// game::Configuration::windowPalettes.
//
//     game::Configuration config;  // a new game's settings, its palettes not yet written
//     config.windowPalettes = defaultWindowPalettes(content.windowArt);
std::array<game::WindowPalette, kWallpaperCount> defaultWindowPalettes(const WindowArt& art);

// The cartridge's colors for `wallpaper`: windowColors(defaultWindowPalette(art, wallpaper)).
WindowColors defaultWindowColors(const WindowArt& art, WallpaperId wallpaper);

// How much brighter a battle draws its windows than the field: each channel of each color is
// raised by this many 31sts of full strength, and stops at full strength.
inline constexpr int kBattleWindowBrightening = 8;

// The colors a battle's windows draw in, given the window colors the field draws in. `colors`
// holds channels as the cartridge's five-bit colors expand to eight bits, as windowColors returns
// them. A battle draws the palette of the wallpaper the configuration names:
//
//     const game::Configuration& config = party.config;
//     const WindowColors battle = battleWindowColors(
//         windowColors(config.windowPalettes[static_cast<std::size_t>(config.battleWallpaper())]));
WindowColors battleWindowColors(const WindowColors& colors);

}  // namespace ostinato::text
