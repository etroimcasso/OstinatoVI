// The player's cartridge: recognizing one, keeping it, and reading the game's content out of it.
//
// Nothing the game says or draws is compiled into this program. The script, the graphics, and the
// tables all live in a Final Fantasy VI cartridge, and the player supplies one. It is copied into
// their own files once, so they need not keep the original where the game can find it, and every
// launch reads what it needs straight out of that copy.
//
// The route, start to finish:
//
//   1. installCartridge — identify the image and write it into the player's files. Once, ever.
//   2. ingestCartridge  — read each family out of the copy.
//
// There is no third way in. Nothing is decoded to intermediate files. A developer, a CI runner and a
// player all take the two steps above.
#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>

#include "assets/cartridge_routines.h"
#include "data/battle_background_art.h"
#include "data/battle_commands.h"
#include "data/character.h"
#include "data/character_battle_sheet.h"
#include "data/esper_properties.h"
#include "data/monster_image.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "data/world_map.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/game_version.h"
#include "text/font.h"
#include "text/window_art.h"

namespace ostinato::assets {

// --- recognizing an image ----------------------------------------------------------------------

// The image proper, with a copier header dropped if the dump carries one. A header is recognized
// by length alone — a headered dump is exactly kCopierHeaderBytes longer than a cartridge — which
// is what the upstream tooling asks a player to do by hand before extracting.
[[nodiscard]] std::span<const std::uint8_t> stripCopierHeader(std::span<const std::uint8_t> image);

// Which revision `image` is, or nothing when it is not one this port accepts. The image must
// already be headerless — pass it through stripCopierHeader first.
//
// Identification is the CRC32 of the whole image, the same check the upstream extraction tooling
// makes, so a modified or mis-dumped cartridge is refused rather than half-read.
[[nodiscard]] std::optional<GameVersion> identifyRom(std::span<const std::uint8_t> image);

// --- keeping one -------------------------------------------------------------------------------

// What one install attempt did. `message` is player-facing either way: on a refusal it says which
// cartridges are accepted, and on success which one was recognized.
struct InstallResult {
    bool succeeded = false;
    std::optional<GameVersion> version{};
    std::string message;
};

// Copy `image` into the player's files under `root`, if it is a cartridge this port accepts.
//
// The copy is written atomically, so an interrupted install leaves the previous cartridge intact
// rather than a truncated one. A refused image writes nothing.
[[nodiscard]] InstallResult installCartridge(std::span<const std::uint8_t> image,
                                             const std::filesystem::path& root);

// The same, reading the image from a file. A file that cannot be read is a refusal with the reason
// in `message`.
[[nodiscard]] InstallResult installCartridge(const std::filesystem::path& romPath,
                                             const std::filesystem::path& root);

// Whether a cartridge has already been installed under `root`.
[[nodiscard]] bool cartridgeInstalled(const std::filesystem::path& root);

// --- reading one -------------------------------------------------------------------------------

// Everything one launch reads out of the cartridge.
//
// The spans inside stay valid for the life of the program: the bytes are held by the engine's data
// library, which resolves an entry once and never evicts it. The content moves but never copies:
// `routines` is a machine, and a machine stays where it is.
struct IngestedContent {
    GameVersion version{};
    TextCorpus text;
    WorldTilePool worldTiles;
    text::DialogFont dialogFont;
    text::WindowArt windowArt;
    MonsterSprites monsterSprites;

    // The battle's artwork, decoded from these when a battle asks: the backgrounds, the monsters'
    // pictures, the party's sprite sheets, the small font's glyphs and the colors it draws through.
    BattleBackgroundArt battleBackgrounds;
    MonsterImages monsterImages;
    CharacterBattleSheets characterSheets;
    std::span<const std::uint8_t> smallFont;        // RomAsset::SMALL_FONT
    std::span<const std::uint8_t> smallFontColors;  // RomAsset::BATTLE_FONT_PAL

    // The status art, compressed: the damage numerals' digits and "Miss" among it, decoded through
    // the decompressor (data/damage_numerals.h). RomAsset::STATUS.
    std::span<const std::uint8_t> statusArt;

    // The title and cutscene program, compressed: decoded through the decompressor, it holds what a
    // console just switched on leaves in the battle's last three items-obtained places
    // (itemsObtainedTailAtPowerOn() in battle/items_obtained.h). RomAsset::CUTSCENE.
    std::span<const std::uint8_t> titleProgram;

    // The sixteen colors a dying monster fades out in. RomAsset::MONSTER_DEATH_PAL; empty on a
    // cartridge where it has no known place (the Japanese one).
    std::span<const std::uint8_t> monsterDeathColors;

    // The battlefield a dance of none changes to: the byte of the dance table a record's dance byte
    // of none indexes, past the table's own rows. A battle takes it as BattleStart::noDanceBackground.
    // RomAsset::DANCE_BG; empty on a cartridge where the table has no known place (the Japanese one).
    std::optional<BattleBackgroundId> noDanceBackground;

    // The character properties a battle reads for every actor byte (data/character.h): the table's records
    // and, for an actor byte past them, the bytes that far on. RomAsset::CHAR_PROP; empty on a cartridge where
    // the table has no known place (the Japanese one). A battle takes it as BattleStart::characterProperties.
    std::unique_ptr<const CharacterPropertiesByActor> characterProperties;

    // The esper properties a battle reads for every esper number (data/esper_properties.h): the table's 27
    // records and, for a number past them, the bytes that far on. RomAsset::GENJU_PROP; empty on a cartridge
    // where the table has no known place (the Japanese one). A battle takes it as BattleStart::esperProperties.
    std::unique_ptr<const EsperPropertiesByNumber> esperProperties;

    // The battle command properties a battle reads for every command byte (data/battle_commands.h): the
    // table's 32 rows and, for a byte past them, the bytes that far on. RomAsset::BATTLE_CMD_PROP; empty on
    // a cartridge where the table has no known place (the Japanese one). A battle takes it as
    // BattleStart::commandProperties.
    std::unique_ptr<const BattleCommandPropertiesByCommand> commandProperties;

    // The three spell-order tables and the two bytes after them, which the battle reads for each spell-order
    // setting (battle/spell_lists.h). RomAsset::MAGIC_ORDER; empty on a cartridge where the tables have no
    // known place (the Japanese one). A battle takes it as BattleStart::magicOrderRun.
    std::span<const std::uint8_t> magicOrderRun;

    // The random pick's two command tables and the twelve bytes after them, which its tests read for a
    // command byte of 32 and up (data/battle_tables.h). RomAsset::CONFUSED_CMD_TBL; empty on a cartridge where
    // the tables have no known place (the Japanese one). A battle takes it as BattleStart::randomPickRun.
    std::span<const std::uint8_t> randomPickRun;

    // The experience steps and the bytes around them that the level check reads, 65,536 from two bytes before
    // the first step (data/level_up.h). RomAsset::LEVEL_UP_EXP_RUN; empty on a cartridge where the steps have no
    // known place (the Japanese one). A battle takes it as BattleStart::levelUpExpRun.
    std::span<const std::uint8_t> levelUpExpRun;

    // The monster item table and the bytes after it that the win's drop reads, 65,536 from the table's start
    // (data/monster_items.h). RomAsset::MONSTER_ITEMS_RUN; empty on a cartridge where the table has no known
    // place (the Japanese one). A battle takes it as BattleStart::monsterItemsRun.
    std::span<const std::uint8_t> monsterItemsRun;

    // The table of the backgrounds a dance keeps and the bytes after it that the dance reads, 256 from the
    // table's start (data/battle_gfx_tables.h). RomAsset::DANCE_NO_CHANGE_BG_RUN; empty on a cartridge where the
    // table has no known place (the Japanese one). A battle takes it as BattleStart::danceKeptRun.
    std::span<const std::uint8_t> danceKeptRun;

    // The monster scripts' pointer table, kAiScriptPointerBytes (data/ai_scripts.h): each script's place in the
    // cartridge's script block, from which every step's place is worked out (cartridge/lay/script_places.h).
    // RomAsset::AI_SCRIPT_PTRS; empty on a cartridge where the table has no known place (the Japanese one). A
    // battle takes it as BattleStart::aiScriptPointers.
    std::span<const std::uint8_t> aiScriptPointers;

    // The whole image, as the data library holds it. A battle that can jump past a table hosts it on a machine of
    // its own and runs the cartridge's battle program beside its own; a battle takes it as
    // BattleStart::cartridgeImage.
    std::span<const std::uint8_t> image;

    // The cartridge's decompressor on a machine of its own, which the backgrounds decode through.
    // Empty on a cartridge whose decompressor has no known place (the Japanese one).
    std::unique_ptr<CartridgeRoutines> routines;
};

// Read a cartridge image already in memory: host it on a VM, take the families the game needs, and
// let the VM go. The machine exists only for the duration of the call.
//
// Throws rather than returning something empty — a cartridge that cannot be read is a real failure
// and an empty corpus would look like a game with nothing to say. std::runtime_error reports an
// image that is not an accepted revision, and the machine reports its own failures.
[[nodiscard]] IngestedContent ingestCartridge(std::span<const std::uint8_t> image);

// The same, reading the cartridge the player installed. This is the shipped path; the overload
// above is how a test hands over an image without one being installed.
//
// std::runtime_error names the cartridge when the file cannot be read.
[[nodiscard]] IngestedContent ingestCartridge();

}  // namespace ostinato::assets
