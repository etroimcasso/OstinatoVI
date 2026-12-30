#include "assets/cartridge.h"

#include <array>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "retropp/data_library.h"
#include "retropp/memory_region.h"
#include "retropp/user_files.h"

#include "assets/rom_reader.h"
#include "data/rom_regions.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/rom_asset.h"
#include "ostinato/rom_identity.h"
#include "ostinato/text_class.h"

namespace ostinato::assets {

namespace {

// CRC32 as the upstream tooling computes it (the ISO-HDLC polynomial in its reflected form). The
// table is built once on first use; a cartridge is three megabytes, so a byte-at-a-time pass costs
// nothing worth optimizing.
constexpr std::uint32_t kCrcPolynomial = 0xEDB88320u;

const std::array<std::uint32_t, 256>& crcTable() {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> built{};
        for (std::uint32_t byte = 0; byte < built.size(); ++byte) {
            std::uint32_t remainder = byte;
            for (int bit = 0; bit < 8; ++bit) {
                remainder = (remainder & 1u) ? (remainder >> 1) ^ kCrcPolynomial
                                             : (remainder >> 1);
            }
            built[byte] = remainder;
        }
        return built;
    }();
    return table;
}

std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
    const auto& table = crcTable();
    std::uint32_t remainder = 0xFFFFFFFFu;
    for (const std::uint8_t byte : bytes) {
        remainder = table[(remainder ^ byte) & 0xFFu] ^ (remainder >> 8);
    }
    return remainder ^ 0xFFFFFFFFu;
}

// What a refusal tells the player. Naming the accepted cartridges is the whole content of the
// message: someone whose dump is rejected needs to know which ones work, not that a checksum
// disagreed.
std::string acceptedCartridges() {
    return "Accepted cartridges: Final Fantasy VI 1.0 (J), Final Fantasy III 1.0 (U), and "
           "Final Fantasy III 1.1 (U).";
}

std::string versionName(GameVersion version) {
    switch (version) {
        case GameVersion::JP_1_0: return "Final Fantasy VI 1.0 (J)";
        case GameVersion::US_1_0: return "Final Fantasy III 1.0 (U)";
        case GameVersion::US_1_1: return "Final Fantasy III 1.1 (U)";
    }
    return "an unknown revision";
}

}  // namespace

std::span<const std::uint8_t> stripCopierHeader(std::span<const std::uint8_t> image) {
    if (image.size() == kRomSizeBytes + kCopierHeaderBytes) {
        return image.subspan(kCopierHeaderBytes);
    }
    return image;
}

std::optional<GameVersion> identifyRom(std::span<const std::uint8_t> image) {
    if (image.size() != kRomSizeBytes) {
        return std::nullopt;
    }
    const std::uint32_t checksum = crc32(image);
    for (const auto& candidate : kRomIdentities) {
        if (candidate.crc32 == checksum) {
            return candidate.version;
        }
    }
    return std::nullopt;
}

InstallResult installCartridge(std::span<const std::uint8_t> image,
                               const std::filesystem::path& root) {
    const std::span<const std::uint8_t> payload = stripCopierHeader(image);
    const std::optional<GameVersion> version = identifyRom(payload);
    if (!version) {
        return {false, std::nullopt,
                "That file is not a Final Fantasy VI cartridge this port can read. "
                + acceptedCartridges()};
    }

    const std::span<const std::byte> bytes{
        reinterpret_cast<const std::byte*>(payload.data()), payload.size()};
    if (!retropp::UserFiles::atPath(root).write("rom/cartridge.sfc", bytes)) {
        return {false, version,
                "Recognized " + versionName(*version)
                    + ", but the copy could not be written. Your previous cartridge, if any, is "
                      "untouched."};
    }
    return {true, version, "Installed " + versionName(*version) + "."};
}

InstallResult installCartridge(const std::filesystem::path& romPath,
                               const std::filesystem::path& root) {
    std::ifstream file{romPath, std::ios::binary};
    if (!file) {
        return {false, std::nullopt, "Could not open " + romPath.string() + "."};
    }
    const std::vector<std::uint8_t> image{std::istreambuf_iterator<char>{file},
                                          std::istreambuf_iterator<char>{}};
    if (!file && !file.eof()) {
        return {false, std::nullopt, "Could not read " + romPath.string() + "."};
    }
    return installCartridge(std::span<const std::uint8_t>{image}, root);
}

bool cartridgeInstalled(const std::filesystem::path& root) {
    return retropp::UserFiles::atPath(root).exists("rom/cartridge.sfc");
}

IngestedContent ingestCartridge(std::span<const std::uint8_t> rawImage) {
    retropp::DataLibrary& library = retropp::DataLibrary::instance();
    const std::span<const std::uint8_t> image = stripCopierHeader(rawImage);

    const std::optional<GameVersion> version = identifyRom(image);
    if (!version) {
        throw std::runtime_error("The installed cartridge is not a revision this port can read. "
                                 + acceptedCartridges());
    }
    const Language spoken = language(*version);
    const HiRomImage cartridge{image};

    // A class the cartridge's language does not ship keeps its empty buffer, which is exactly how
    // the corpus reports a family it does not have.
    std::array<std::vector<std::uint8_t>, kTextClassCount> corpus{};
    for (std::size_t i = 0; i < kTextClassCount; ++i) {
        const auto klass = static_cast<TextClass>(i);
        const std::optional<retropp::MemoryRegion> where =
            romRegion(textClassAsset(klass), spoken);
        if (!where) {
            continue;
        }
        const std::span<const std::uint8_t> bytes = cartridge.read(*where);
        corpus[i].assign(bytes.begin(), bytes.end());
    }

    // The tile pool is cataloged so the patches can be views over it: the library holds the bytes
    // for the life of the program, where a view into a caller's image would not outlive the call.
    const std::optional<retropp::MemoryRegion> poolPlace =
        romRegion(RomAsset::WORLD_MOD_TILES, spoken);
    const std::optional<retropp::MemoryRegion> firstList =
        romRegion(RomAsset::WORLD_1_MOD, spoken);
    if (!poolPlace || !firstList) {
        throw std::runtime_error("The cartridge has no world-map modification block.");
    }
    const retropp::DataId pool = library.uploadData(cartridge.read(*poolPlace));

    // A chunk's patch offset counts from the start of the modification block, which begins with the
    // per-world chunk lists; the pool follows them. The distance between the two is the difference
    // between where each begins in the cartridge.
    const auto poolOffsetInBlock = static_cast<std::uint16_t>(poolPlace->at - firstList->at);

    // The dialog font: its artwork and widths, which every cartridge places, and the choice
    // arrow, whose place is known on the US cartridges only.
    const std::optional<retropp::MemoryRegion> glyphPlace = romRegion(RomAsset::LARGE_FONT, spoken);
    const std::optional<retropp::MemoryRegion> widthPlace = romRegion(RomAsset::FONT_WIDTH, spoken);
    if (!glyphPlace || !widthPlace) {
        throw std::runtime_error("The cartridge has no dialog font.");
    }
    const retropp::DataId glyphArt = library.uploadData(cartridge.read(*glyphPlace));
    const retropp::DataId widths = library.uploadData(cartridge.read(*widthPlace));
    text::CursorArt cursor;
    if (const auto cursorPlace = romRegion(RomAsset::DLG_CURSOR_GFX, spoken)) {
        cursor = text::CursorArt{library.data(library.uploadData(cartridge.read(*cursorPlace)))};
    }

    // The dialog box's wallpapers and their palettes, which every cartridge places.
    const std::optional<retropp::MemoryRegion> wallpaperPlace =
        romRegion(RomAsset::WINDOW_GFX, spoken);
    const std::optional<retropp::MemoryRegion> palettePlace =
        romRegion(RomAsset::WINDOW_PAL, spoken);
    if (!wallpaperPlace || !palettePlace) {
        throw std::runtime_error("The cartridge has no dialog window artwork.");
    }
    const retropp::DataId wallpapers = library.uploadData(cartridge.read(*wallpaperPlace));
    const retropp::DataId palettes = library.uploadData(cartridge.read(*palettePlace));

    // Which tiles each monster's sprite fills, which every cartridge places.
    const std::optional<retropp::MemoryRegion> monsterPropertiesPlace =
        romRegion(RomAsset::MONSTER_GFX_PROP, spoken);
    const std::optional<retropp::MemoryRegion> smallStencilPlace =
        romRegion(RomAsset::MONSTER_STENCIL_SMALL, spoken);
    const std::optional<retropp::MemoryRegion> largeStencilPlace =
        romRegion(RomAsset::MONSTER_STENCIL_LARGE, spoken);
    if (!monsterPropertiesPlace || !smallStencilPlace || !largeStencilPlace) {
        throw std::runtime_error("The cartridge has no monster stencils.");
    }
    const retropp::DataId monsterProperties = library.uploadData(cartridge.read(*monsterPropertiesPlace));
    const retropp::DataId smallStencils = library.uploadData(cartridge.read(*smallStencilPlace));
    const retropp::DataId largeStencils = library.uploadData(cartridge.read(*largeStencilPlace));
    const MonsterSprites monsterSprites{library.data(monsterProperties), library.data(smallStencils),
                                        library.data(largeStencils)};

    // The battle's artwork is the largest part of what a launch reads, so the whole image is
    // cataloged once and every art family is a view into that copy.
    const std::span<const std::uint8_t> heldImage = library.data(library.uploadData(image));
    const HiRomImage art{heldImage};
    const auto artRegion = [&](RomAsset asset, const char* what) {
        const std::optional<retropp::MemoryRegion> place = romRegion(asset, spoken);
        if (!place) {
            throw std::runtime_error(std::string{"The cartridge has no "} + what + ".");
        }
        return *place;
    };
    const auto artStretch = [&](RomAsset asset, const char* what) {
        const retropp::MemoryRegion place = artRegion(asset, what);
        return CartridgeStretch{.at = place.at, .bytes = art.read(place)};
    };
    const auto artBytes = [&](RomAsset asset, const char* what) {
        return art.read(artRegion(asset, what));
    };
    // One battle background's map graphics block begins inside the map graphics and is copied on
    // past the family's end, so the decoder is given the family and everything after it.
    const retropp::MemoryRegion mapGraphicsPlace = artRegion(RomAsset::MAP_GFX, "map graphics");
    const CartridgeStretch mapGraphics{.at = mapGraphicsPlace.at,
                                       .bytes = art.readToEnd(mapGraphicsPlace.at)};

    std::unique_ptr<CartridgeRoutines> routines;
    if (const auto decompressor = romRegion(RomAsset::DECOMPRESS_ROUTINE, spoken)) {
        routines = std::make_unique<CartridgeRoutines>(art.read(*decompressor));
    }
    std::span<const std::uint8_t> monsterDeathColors;
    if (const auto deathPalette = romRegion(RomAsset::MONSTER_DEATH_PAL, spoken)) {
        monsterDeathColors = art.read(*deathPalette);
    }
    // A dance indexes the dance table by the record's dance byte, so a dance of none, the attack byte
    // of none, reads the byte that far past the table's start, beyond its own rows.
    std::optional<BattleBackgroundId> noDanceBackground;
    if (const auto dancePlace = romRegion(RomAsset::DANCE_BG, spoken)) {
        noDanceBackground = static_cast<BattleBackgroundId>(
            cartridge.read(*dancePlace)[static_cast<std::size_t>(AttackId::NONE)]);
    }

    // A battle reads an actor's character properties that many records past the table's start, so an actor
    // byte past the table's sixty-four reads the bytes after it: the table is read on past its end.
    std::unique_ptr<const CharacterPropertiesByActor> characterProperties;
    if (const auto table = romRegion(RomAsset::CHAR_PROP, spoken)) {
        characterProperties =
            std::make_unique<const CharacterPropertiesByActor>(characterPropertiesFrom(cartridge.readToEnd(table->at)));
    }

    // A battle reads an esper number's properties and a command byte's that many records past each table's
    // start, so each region runs on past the table's own rows.
    std::unique_ptr<const EsperPropertiesByNumber> esperProperties;
    if (const auto table = romRegion(RomAsset::GENJU_PROP, spoken)) {
        esperProperties = std::make_unique<const EsperPropertiesByNumber>(esperPropertiesFrom(cartridge.read(*table)));
    }
    std::unique_ptr<const BattleCommandPropertiesByCommand> commandProperties;
    if (const auto table = romRegion(RomAsset::BATTLE_CMD_PROP, spoken)) {
        commandProperties =
            std::make_unique<const BattleCommandPropertiesByCommand>(battleCommandPropertiesFrom(cartridge.read(*table)));
    }
    std::span<const std::uint8_t> magicOrderRun;
    if (const auto run = romRegion(RomAsset::MAGIC_ORDER, spoken)) {
        magicOrderRun = art.read(*run);
    }
    std::span<const std::uint8_t> randomPickRun;
    if (const auto run = romRegion(RomAsset::CONFUSED_CMD_TBL, spoken)) {
        randomPickRun = art.read(*run);
    }
    std::span<const std::uint8_t> levelUpExpRun;
    if (const auto run = romRegion(RomAsset::LEVEL_UP_EXP_RUN, spoken)) {
        levelUpExpRun = art.read(*run);
    }
    std::span<const std::uint8_t> monsterItemsRun;
    if (const auto run = romRegion(RomAsset::MONSTER_ITEMS_RUN, spoken)) {
        monsterItemsRun = art.read(*run);
    }
    std::span<const std::uint8_t> danceKeptRun;
    if (const auto run = romRegion(RomAsset::DANCE_NO_CHANGE_BG_RUN, spoken)) {
        danceKeptRun = art.read(*run);
    }
    std::span<const std::uint8_t> aiScriptPointers;
    if (const auto table = romRegion(RomAsset::AI_SCRIPT_PTRS, spoken)) {
        aiScriptPointers = art.read(*table);
    }

    IngestedContent content{
        .version = *version,
        .text = TextCorpus{std::move(corpus)},
        .worldTiles = WorldTilePool{library.data(pool), poolOffsetInBlock},
        .dialogFont = text::DialogFont{
            .glyphArt = library.data(glyphArt),
            .metrics = text::FontMetrics{library.data(widths)},
            .cursor = cursor,
        },
        .windowArt = text::WindowArt{
            .tiles = library.data(wallpapers),
            .palettes = library.data(palettes),
        },
        .monsterSprites = monsterSprites,
        .battleBackgrounds = BattleBackgroundArt{
            artBytes(RomAsset::BATTLE_BG_GFX_PTRS, "battle background graphics pointers"),
            artBytes(RomAsset::BATTLE_BG_TILES_PTRS, "battle background tilemap pointers"),
            artStretch(RomAsset::BATTLE_BG_GFX, "battle background graphics"),
            artStretch(RomAsset::BATTLE_BG_TILES, "battle background tilemaps"),
            mapGraphics,
            artBytes(RomAsset::BATTLE_BG_PAL, "battle background palettes")},
        .monsterImages = MonsterImages{monsterSprites, artBytes(RomAsset::MONSTER_GFX_TRIMMED, "monster graphics"),
                                       artBytes(RomAsset::MONSTER_GFX_PAL, "monster palettes")},
        .characterSheets = CharacterBattleSheets{artBytes(RomAsset::MAP_SPRITE_GFX, "map sprite sheets"),
                                                 artBytes(RomAsset::BATTLE_CHAR_PAL, "battle character palettes")},
        .smallFont = artBytes(RomAsset::SMALL_FONT, "small font"),
        .smallFontColors = artBytes(RomAsset::BATTLE_FONT_PAL, "battle font palettes"),
        .statusArt = artBytes(RomAsset::STATUS, "status art"),
        .titleProgram = artBytes(RomAsset::CUTSCENE, "title program"),
        .monsterDeathColors = monsterDeathColors,
        .noDanceBackground = noDanceBackground,
        .characterProperties = std::move(characterProperties),
        .esperProperties = std::move(esperProperties),
        .commandProperties = std::move(commandProperties),
        .magicOrderRun = magicOrderRun,
        .randomPickRun = randomPickRun,
        .levelUpExpRun = levelUpExpRun,
        .monsterItemsRun = monsterItemsRun,
        .danceKeptRun = danceKeptRun,
        .aiScriptPointers = aiScriptPointers,
        .image = heldImage,
        .routines = std::move(routines),
    };
    return content;
}

IngestedContent ingestCartridge() {
    // The cartridge is registered at a literal path and read on the first data() call, which is
    // now — after the asset root is settled. Nothing was read at registration.
    retropp::DataLibrary& library = retropp::DataLibrary::instance();
    const retropp::DataId cartridge = library.registerData("rom/cartridge.sfc");
    return ingestCartridge(library.data(cartridge));
}

}  // namespace ostinato::assets
