// Tests for the cartridge route: recognizing an image, keeping it, and reading it.
//
// Recognition and refusal are exercised with synthetic images. The install round-trip and the read
// need a real cartridge, and a machine that cannot supply one fails rather than skipping.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <set>
#include <algorithm>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "assets/cartridge.h"
#include "assets/rom_reader.h"
#include "data/ai_scripts.h"
#include "data/battle_commands.h"
#include "data/battle_gfx_tables.h"
#include "data/battle_tables.h"
#include "data/character.h"
#include "data/esper_properties.h"
#include "data/level_up.h"
#include "data/monster_items.h"
#include "data/rng_table.h"
#include "data/rom_regions.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/rom_asset.h"
#include "ostinato/rom_identity.h"

#include "fixtures/ai_scripts_expected.h"
#include "fixtures/battle_formula_tables_expected.h"
#include "vanilla_rom.h"

namespace {

using namespace ostinato;
namespace fs = std::filesystem;

// A directory of this test's own, removed when the test ends. Nothing here touches the real
// per-user data directory: an install writes a three-megabyte file, and a test has no business
// putting one where the player's belongs.
class TempRoot {
public:
    TempRoot() {
        static std::mt19937 sequence{std::random_device{}()};
        path_ = fs::temp_directory_path() /
                ("ostinato-cartridge-test-" + std::to_string(sequence()));
        fs::create_directories(path_);
    }
    ~TempRoot() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    TempRoot(const TempRoot&) = delete;
    TempRoot& operator=(const TempRoot&) = delete;

    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

// An image of the right length that is not any cartridge: the size gate passes, the checksum does
// not.
std::vector<std::uint8_t> imageOfRightSizeWrongContent() {
    return std::vector<std::uint8_t>(kRomSizeBytes, 0x5A);
}

// --- recognizing an image ----------------------------------------------------

TEST(Cartridge, CopierHeaderIsDroppedByLength) {
    const std::vector<std::uint8_t> headered(kRomSizeBytes + kCopierHeaderBytes, 0x00);
    const auto stripped = assets::stripCopierHeader(headered);
    EXPECT_EQ(stripped.size(), kRomSizeBytes);
    EXPECT_EQ(stripped.data(), headered.data() + kCopierHeaderBytes);
}

TEST(Cartridge, AHeaderlessImageIsLeftAlone) {
    const std::vector<std::uint8_t> plain(kRomSizeBytes, 0x00);
    const auto stripped = assets::stripCopierHeader(plain);
    EXPECT_EQ(stripped.size(), kRomSizeBytes);
    EXPECT_EQ(stripped.data(), plain.data());
}

TEST(Cartridge, AnImageOfSomeOtherLengthIsLeftAlone) {
    // Only the one length means "headered". Anything else is passed through to be refused on its
    // checksum, which is a clearer answer than a silent 512-byte shift.
    const std::vector<std::uint8_t> odd(1024, 0x00);
    EXPECT_EQ(assets::stripCopierHeader(odd).size(), 1024u);
}

TEST(Cartridge, AnImageOfTheWrongLengthIsNotACartridge) {
    const std::vector<std::uint8_t> tooShort(1024, 0x00);
    EXPECT_FALSE(assets::identifyRom(tooShort).has_value());
}

TEST(Cartridge, AnImageWithTheWrongContentIsNotACartridge) {
    EXPECT_FALSE(assets::identifyRom(imageOfRightSizeWrongContent()).has_value());
}

TEST(Cartridge, TheVanillaCartridgeIsRecognized) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const auto version = assets::identifyRom(assets::stripCopierHeader(rom));
    ASSERT_TRUE(version.has_value());
    // Every runner is provisioned with the 1.1 US cartridge.
    EXPECT_EQ(*version, GameVersion::US_1_1);
    EXPECT_EQ(language(*version), Language::EN);
}

// --- keeping one -------------------------------------------------------------

TEST(Cartridge, AnUnrecognizedImageIsRefusedAndNothingIsWritten) {
    const TempRoot root;
    const auto result = assets::installCartridge(imageOfRightSizeWrongContent(), root.path());
    EXPECT_FALSE(result.succeeded);
    EXPECT_FALSE(result.version.has_value());
    // The refusal names what would work, which is the only thing that helps.
    EXPECT_NE(result.message.find("Final Fantasy III 1.1 (U)"), std::string::npos);
    EXPECT_FALSE(assets::cartridgeInstalled(root.path()));
}

TEST(Cartridge, AMissingFileIsRefusedWithItsName) {
    const TempRoot root;
    const fs::path absent = root.path() / "not-here.sfc";
    const auto result = assets::installCartridge(absent, root.path());
    EXPECT_FALSE(result.succeeded);
    EXPECT_NE(result.message.find(absent.string()), std::string::npos);
}

TEST(Cartridge, NothingIsInstalledInAFreshRoot) {
    const TempRoot root;
    EXPECT_FALSE(assets::cartridgeInstalled(root.path()));
}

TEST(Cartridge, InstallingKeepsTheImageByteForByte) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const TempRoot root;
    const auto result = assets::installCartridge(rom, root.path());
    ASSERT_TRUE(result.succeeded) << result.message;
    EXPECT_EQ(result.version, GameVersion::US_1_1);
    EXPECT_TRUE(assets::cartridgeInstalled(root.path()));

    std::ifstream kept{root.path() / "rom" / "cartridge.sfc", std::ios::binary};
    ASSERT_TRUE(kept);
    const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>{kept},
                                          std::istreambuf_iterator<char>{}};
    const auto expected = assets::stripCopierHeader(rom);
    ASSERT_EQ(bytes.size(), expected.size());
    EXPECT_TRUE(std::equal(bytes.begin(), bytes.end(), expected.begin()));
}

TEST(Cartridge, InstallingFromAFileTakesTheSameRoute) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const TempRoot root;
    const fs::path source = root.path() / "source.sfc";
    {
        std::ofstream out{source, std::ios::binary};
        out.write(reinterpret_cast<const char*>(rom.data()),
                  static_cast<std::streamsize>(rom.size()));
    }
    const auto result = assets::installCartridge(source, root.path());
    ASSERT_TRUE(result.succeeded) << result.message;
    EXPECT_TRUE(assets::cartridgeInstalled(root.path()));
}

// --- reading one -------------------------------------------------------------

TEST(Cartridge, ReadingACartridgeYieldsItsContent) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    EXPECT_EQ(content.version, GameVersion::US_1_1);
    // Every text class the US cartridge ships is there; the one it does not is absent.
    EXPECT_TRUE(content.text.has(TextClass::CHAR_NAME));
    EXPECT_TRUE(content.text.has(TextClass::ITEM_TYPE_NAME));
    EXPECT_TRUE(content.text.has(TextClass::DTE_TABLE));
    // The world-map tile pool, and the offset the chunks count from.
    EXPECT_EQ(content.worldTiles.bytes.size(), 1182u);
    EXPECT_EQ(content.worldTiles.offsetInBlock, 0x48u);
    // Every monster graphic's stencil.
    EXPECT_TRUE(content.monsterSprites.valid());
    EXPECT_EQ(content.monsterSprites.graphicsCount(), 416u);
    // The battlefield a dance of none changes to: on this cartridge the byte 255 past the dance
    // table's start, at $D1:FAAA, is $00.
    ASSERT_TRUE(content.noDanceBackground.has_value());
    EXPECT_EQ(*content.noDanceBackground, BattleBackgroundId::FIELD_WOB);
}

// The character properties a battle reads for every actor byte: the table's sixty-four records are the
// compiled table's, and an actor byte past them reads the twenty-two bytes that many records past the table's
// start (UpdateEquip :2311-2332). Read on this cartridge at actor $AC, the byte the field leaves below the first
// record after the first fight's map loads: battle power $87, defense $40, magic defense $2F, evade $62, magic
// block $1F and the trait byte $20.
TEST(Cartridge, TheCharacterPropertiesOfEveryActorByte) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_NE(content.characterProperties, nullptr);
    const CharacterPropertiesByActor& properties = *content.characterProperties;
    for (const CharacterBaseStatsEntry& entry : characterBaseStats()) {
        const auto actor = static_cast<std::size_t>(entry.id);
        EXPECT_EQ(std::memcmp(&properties[actor], &entry.record, sizeof(CharacterBaseStats)), 0) << "actor " << actor;
    }
    const CharacterBaseStats& past = properties[0xAC];
    EXPECT_EQ(past.battlePower, 0x87);
    EXPECT_EQ(past.defense, 0x40);
    EXPECT_EQ(past.magicDefense, 0x2F);
    EXPECT_EQ(past.evade, 0x62);
    EXPECT_EQ(past.magicBlock, 0x1F);
    EXPECT_EQ(past.traits.packed, 0x20);
}

// The esper properties a battle reads for every esper number (GetGenjuPropPtr :16116, the learning
// :15661-15678 and the level-up :15779-15786): the table's twenty-seven records are the compiled table's, read
// out of the cartridge with the 101 after them.
TEST(Cartridge, TheEsperPropertiesOfEveryEsperNumber) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_NE(content.esperProperties, nullptr);
    const EsperPropertiesByNumber& properties = *content.esperProperties;
    const std::span<const EsperProperties, kEsperNumbers> compiled = compiledEsperProperties();
    for (std::size_t number = 0; number < kEsperProperties.size(); ++number) {
        EXPECT_EQ(std::memcmp(&properties[number], &compiled[number], sizeof(EsperProperties)), 0) << number;
    }
}

// The battle command properties a battle reads for every command byte (InitCmdList :13701-13707,
// UpdateCmdList :13580-13611): the table's thirty-two rows are the compiled table's.
TEST(Cartridge, TheCommandPropertiesOfEveryCommandByte) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_NE(content.commandProperties, nullptr);
    const BattleCommandPropertiesByCommand& properties = *content.commandProperties;
    const std::span<const BattleCommandProperties, kCommandBytes> compiled = compiledBattleCommandProperties();
    for (const BattleCommandPropertiesEntry& entry : battleCommandProperties()) {
        const auto command = static_cast<std::size_t>(entry.command);
        EXPECT_EQ(std::memcmp(&properties[command], &compiled[command], sizeof(BattleCommandProperties)), 0)
            << command;
    }
}

// The spell-order run (InitSpellList :14101-14116): the three tables' eighteen bytes are the compiled ones,
// and the two after them are the first address of AddToSpellListTbl (:14353-14354), AddToSpellList_00's
// place in the battle program's bank (@5716, :14289-14290).
TEST(Cartridge, TheSpellOrderRunIsTheThreeTablesAndTheAddressAfterThem) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_EQ(content.magicOrderRun.size(), kMagicOrderRunBytes);
    const MagicOrderRun compiled = compiledMagicOrderRun();
    for (std::size_t at = 0; at + 2 < kMagicOrderRunBytes; ++at) {
        EXPECT_EQ(content.magicOrderRun[at], compiled[at]) << at;
    }
    EXPECT_EQ(content.magicOrderRun[kMagicOrderRunBytes - 2], 0x16);
    EXPECT_EQ(content.magicOrderRun[kMagicOrderRunBytes - 1], 0x57);
}

// The random pick's run (RandCharAction :692-703): the two tables' eight bytes are the compiled ones, the ten after
// them are RandCmdIDTbl (:763-764), and the last two are RandCmdTbl's first address (:767-768), RandMagic's place in
// the battle program's bank (@051a, :807-808).
TEST(Cartridge, TheRandomPickRunIsTheTwoTablesAndTheBytesAfterThem) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_EQ(content.randomPickRun.size(), kRandomPickRunBytes);
    const RandomPickRun compiled = compiledRandomPickRun();
    constexpr std::size_t kTwoTables = 2 * sizeof(BattleCommandSet);
    for (std::size_t at = 0; at < kTwoTables; ++at) {
        EXPECT_EQ(content.randomPickRun[at], compiled[at]) << at;
    }
    for (std::size_t at = 0; at < kRandomHandlerCommands.size(); ++at) {
        EXPECT_EQ(content.randomPickRun[kTwoTables + at], static_cast<std::uint8_t>(kRandomHandlerCommands[at])) << at;
    }
    EXPECT_EQ(content.randomPickRun[kRandomPickRunBytes - 2], 0x1A);
    EXPECT_EQ(content.randomPickRun[kRandomPickRunBytes - 1], 0x05);
}

// The experience run (CheckLevelUp :15717-15727): the two bytes before the steps are CharProp's last two, zeros
// (cfg/ff6-en.cfg:185-186), the next 196 are the compiled steps, and at a level of 0 the check sums every word of
// the 64 KB from there — on FF3 1.1 (U) $3AB2 with 255 carries, $F9D590 once shifted: 16,373,136.
TEST(Cartridge, TheLevelUpExpRunIsTwoBytesTheStepsAndTheBytesAfterThem) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_EQ(content.levelUpExpRun.size(), kLevelUpExpRunBytes);
    EXPECT_EQ(content.levelUpExpRun[0], 0);
    EXPECT_EQ(content.levelUpExpRun[1], 0);
    const LevelUpExpRun compiled = compiledLevelUpExpRun();
    constexpr std::size_t kTwoBytesAndTheSteps = 2 + 2 * kLevelUpExp.size();
    for (std::size_t at = 2; at < kTwoBytesAndTheSteps; ++at) {
        EXPECT_EQ(content.levelUpExpRun[at], compiled[at]) << at;
    }
    const LevelUpExpRun cartridge{content.levelUpExpRun.data(), kLevelUpExpRunBytes};
    EXPECT_EQ(experienceNeededToLevelUp(cartridge, 0), 0xF9D590u);
    EXPECT_EQ(experienceNeededToLevelUp(cartridge, 0), 16'373'136u);
    for (int level = 1; level < kMaxLevel; ++level) {
        EXPECT_EQ(experienceNeededToLevelUp(cartridge, static_cast<std::uint8_t>(level)),
                  experienceNeededToLevelUp(compiled, static_cast<std::uint8_t>(level)))
            << level;
    }
}

// The item table's run (WinBattle :15487-15494): its first 1,536 bytes are the compiled table, and a slot holding
// no monster reads the run's last two — on FF3 1.1 (U) a Thunderblade for a common drop and a Jewel Ring for a
// rare one, two bytes of the attack animation scripts.
TEST(Cartridge, TheMonsterItemsRunIsTheTableAndTheBytesAfterThem) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_EQ(content.monsterItemsRun.size(), kMonsterItemsRunBytes);
    const MonsterItemsRun compiled = compiledMonsterItemsRun();
    constexpr std::size_t kTableBytes = 384 * sizeof(MonsterItems);
    for (std::size_t at = 0; at < kTableBytes; ++at) {
        EXPECT_EQ(content.monsterItemsRun[at], compiled[at]) << at;
    }
    const MonsterItemsRun cartridge{content.monsterItemsRun.data(), kMonsterItemsRunBytes};
    constexpr std::uint16_t kNoMonster = 0xFFFF;
    EXPECT_EQ(droppedItem(cartridge, kNoMonster, false), ItemId::THUNDERBLADE);
    EXPECT_EQ(droppedItem(cartridge, kNoMonster, true), ItemId::JEWEL_RING);
}

// CmdAnim_13 :27728-27738 reads DanceNoChangeBGTbl by the background shown, one byte: the run is the table's 56 bytes
// and the 200 after them. Past the table the final battle's stage reaches 56 to 58, the waiting poses' first bytes
// (_c2e49a :45302-45305), all keeping the background shown; the zero bytes past it are Magitek's waiting pose (85),
// the high bytes of the words after the poses' tables and the first bytes of monster entry and exit scripts.
TEST(Cartridge, TheDanceKeptRunIsTheTableAndTheBytesAfterThem) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_EQ(content.danceKeptRun.size(), kDanceKeptRunBytes);
    const DanceKeptRun compiled = compiledDanceKeptRun();
    for (std::size_t at = 0; at < kDanceKeptBackgroundCount; ++at) {
        EXPECT_EQ(content.danceKeptRun[at], compiled[at]) << at;
    }
    EXPECT_EQ(content.danceKeptRun[56], 0x0B);
    EXPECT_EQ(content.danceKeptRun[57], 0x0B);
    EXPECT_EQ(content.danceKeptRun[58], 0x09);
    std::vector<std::size_t> zeros;
    for (std::size_t at = kDanceKeptBackgroundCount; at < kDanceKeptRunBytes; ++at) {
        if (content.danceKeptRun[at] == 0) {
            zeros.push_back(at);
        }
    }
    EXPECT_EQ(zeros, (std::vector<std::size_t>{85, 97, 99, 101, 103, 105, 107, 109, 111, 112, 121, 123, 125, 127, 209,
                                               215, 222, 228, 234, 240, 246, 252}));
}

// InitAI :7447-7450 reads a script's turn part's place from AIScriptPtrs: the table read in place is 384 words, each
// the place the parser's assembly of the script block gives that script's turn part.
TEST(Cartridge, TheAiScriptPointersAreTheTurnPartsPlaces) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    ASSERT_EQ(content.aiScriptPointers.size(), kAiScriptPointerBytes);
    for (const test::ExpectedAiScript& expected : test::kExpectedAiScripts) {
        const std::size_t at = 2 * static_cast<std::size_t>(expected.id);
        EXPECT_EQ(content.aiScriptPointers[at] | content.aiScriptPointers[at + 1] << 8, expected.turnOffset)
            << "script " << expected.id;
    }
}

// The whole image is kept, as the data library holds it, for a battle to host on a machine of its own: the same
// bytes as the image read, with no copier header.
TEST(Cartridge, TheImageIsKeptForTheBattle) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    const std::span<const std::uint8_t> image = assets::stripCopierHeader(rom);
    ASSERT_EQ(content.image.size(), image.size());
    EXPECT_TRUE(std::equal(content.image.begin(), content.image.end(), image.begin()));
    // The library's own copy, which outlives the bytes handed in.
    EXPECT_NE(content.image.data(), image.data());
}

// InitSpellList :14101-14121 over the cartridge's run: the places the eight settings give the fifty-four spells
// past the list's fifty-four are 67-75, 132-140 and 235-255 and no others — the byte after the background, the
// field's battle flags and the seven bytes after them; the field's scratchpad cells $24-$2C; and its map cells
// $8B-$9F (the list at $11A0, the field's direct page saved at $1200).
TEST(Cartridge, TheSpellOrderRunPlacesSpellsPastTheListOnTheFieldsCellsAlone) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::IngestedContent content = assets::ingestCartridge(rom);
    constexpr int kFirstEffectSpell = 24;
    constexpr int kFirstWhiteSpell = 45;
    constexpr int kSpells = 54;
    std::set<int> pastTheList;
    for (std::size_t setting = 0; setting < kMagicOrderSettings; ++setting) {
        for (int spell = 0; spell < kSpells; ++spell) {
            const std::size_t band = spell < kFirstEffectSpell ? 0 : spell < kFirstWhiteSpell ? 1 : 2;
            const int place = (spell + content.magicOrderRun[band * kBlackMagicOrder.size() + setting]) & 0xFF;
            if (place >= kSpells) {
                pastTheList.insert(place);
            }
        }
    }
    std::set<int> fieldsCells;
    for (const auto [first, last] : {std::pair{67, 75}, std::pair{132, 140}, std::pair{235, 255}}) {
        for (int place = first; place <= last; ++place) {
            fieldsCells.insert(place);
        }
    }
    EXPECT_EQ(pastTheList, fieldsCells);
}

// The dance table's region begins with the dance table: its first ten bytes, read out of the
// cartridge, are the battlefield each dance changes to.
TEST(Cartridge, TheDanceTablesRegionBeginsWithTheDanceTable) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::HiRomImage cartridge{assets::stripCopierHeader(rom)};
    const auto place = romRegion(RomAsset::DANCE_BG, Language::EN);
    ASSERT_TRUE(place.has_value());
    const std::span<const std::uint8_t> bytes = cartridge.read(*place);
    ASSERT_EQ(bytes.size(), 256u);
    for (std::size_t i = 0; i < test::kExpectedDanceBG.size(); ++i) {
        EXPECT_EQ(bytes[i], test::kExpectedDanceBG[i]) << "row " << i;
    }
}

TEST(Cartridge, ReadingAnUnrecognizedImageThrows) {
    EXPECT_THROW((void)assets::ingestCartridge(imageOfRightSizeWrongContent()), std::runtime_error);
}

// --- addressing an image -----------------------------------------------------

// A stand-in image the size of a cartridge, each byte carrying its own offset so a read can be
// checked against where it came from.
std::vector<std::uint8_t> countingImage() {
    std::vector<std::uint8_t> image(kRomSizeBytes);
    for (std::size_t i = 0; i < image.size(); ++i) {
        image[i] = static_cast<std::uint8_t>(i & 0xFF);
    }
    return image;
}

TEST(HiRomImage, TheFirstBankStartsAtTheStartOfTheImage) {
    const auto image = countingImage();
    const assets::HiRomImage cartridge{image};
    const auto bytes = cartridge.read({.at = 0xC00000, .size = 4});
    EXPECT_EQ(bytes.data(), image.data());
    EXPECT_EQ(bytes.size(), 4u);
}

TEST(HiRomImage, ABankNumberPicksItsSliceOfTheImage) {
    const auto image = countingImage();
    const assets::HiRomImage cartridge{image};
    // Bank $CE is the fourteenth bank, so it begins fourteen 64 KB slices in.
    const auto bytes = cartridge.read({.at = 0xCE0000, .size = 1});
    EXPECT_EQ(bytes.data(), image.data() + (0x0E << 16));
}

TEST(HiRomImage, AReadRunsStraightThroughABankBoundary) {
    // The dialog bank genuinely does this, which is why a read is one extent.
    const auto image = countingImage();
    const assets::HiRomImage cartridge{image};
    const auto bytes = cartridge.read({.at = 0xCDFFFE, .size = 4});
    ASSERT_EQ(bytes.size(), 4u);
    EXPECT_EQ(bytes[0], 0xFE);
    EXPECT_EQ(bytes[1], 0xFF);
    EXPECT_EQ(bytes[2], 0x00);  // first byte of the next bank
    EXPECT_EQ(bytes[3], 0x01);
}

TEST(HiRomImage, TheLastByteOfTheImageIsReachable) {
    const auto image = countingImage();
    const assets::HiRomImage cartridge{image};
    const auto bytes = cartridge.read({.at = 0xEFFFFF, .size = 1});
    EXPECT_EQ(bytes.data(), image.data() + kRomSizeBytes - 1);
}

TEST(HiRomImage, AReadPastTheEndThrows) {
    const auto image = countingImage();
    const assets::HiRomImage cartridge{image};
    EXPECT_THROW((void)cartridge.read({.at = 0xEFFFFF, .size = 2}), std::out_of_range);
    EXPECT_FALSE(cartridge.contains({.at = 0xEFFFFF, .size = 2}));
    EXPECT_TRUE(cartridge.contains({.at = 0xEFFFFF, .size = 1}));
}

TEST(HiRomImage, AnAddressBelowTheCartridgeIsRejected) {
    // Banks under $C0 are the console's own memory, not this cartridge.
    const auto image = countingImage();
    const assets::HiRomImage cartridge{image};
    EXPECT_THROW((void)cartridge.read({.at = 0x7E0000, .size = 1}), std::invalid_argument);
    EXPECT_FALSE(cartridge.contains({.at = 0x7E0000, .size = 1}));
}

TEST(HiRomImage, AnIndexHighByteMovesATablesRead256BytesAStep) {
    // A table read by a byte position with the index sixteen bits wide reaches 256 × the high byte past its
    // start (Rand battle_main.asm:12378-12384, `lda f:RNGTbl,x`), on into the next bank.
    const auto image = countingImage();
    const assets::HiRomImage cartridge{image};
    const retropp::MemoryRegion table{.at = 0xC0FD00, .size = 256};
    EXPECT_EQ(cartridge.readWithIndexHighByte(table, 0).data(), cartridge.read(table).data());
    const auto four = cartridge.readWithIndexHighByte(table, 4);
    EXPECT_EQ(four.data(), image.data() + 0xFD00 + 4 * 256);
    EXPECT_EQ(four.size(), 256u);
    const auto last = cartridge.readWithIndexHighByte(table, 255);
    EXPECT_EQ(last.data(), image.data() + 0xFD00 + 255 * 256);
    EXPECT_EQ(last.size(), 256u);
}

TEST(HiRomImage, TheRngTableReadWithAHighByteOfZeroIsTheTable) {
    const std::vector<std::uint8_t> rom = test::vanillaRom();
    const assets::HiRomImage cartridge{assets::stripCopierHeader(rom)};
    const auto table = romRegion(RomAsset::RNG_TBL, Language::EN);
    ASSERT_TRUE(table.has_value());
    const auto entries = cartridge.readWithIndexHighByte(*table, 0);
    ASSERT_EQ(entries.size(), kRngTable.size());
    for (std::size_t i = 0; i < kRngTable.size(); ++i) {
        EXPECT_EQ(entries[i], kRngTable[i].value) << "entry " << i;
    }
}

TEST(HiRomImage, EveryShippedRegionIsInsideACartridge) {
    const auto image = countingImage();
    const assets::HiRomImage cartridge{image};
    for (const auto& row : romRegions()) {
        EXPECT_TRUE(cartridge.contains(row.region))
            << "region " << static_cast<std::size_t>(row.asset) << " does not fit a cartridge";
    }
}

}  // namespace
