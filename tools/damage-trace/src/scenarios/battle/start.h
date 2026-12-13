// A battle's start: what the field sets before it calls the battle program, the battle's cells and
// what the cartridge's start leaves, the comparison of two scenarios and the port's start.
#pragma once

#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "assets/rom_reader.h"
#include "battle/battle_inventory.h"
#include "battle/battle_rng.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/items_obtained.h"
#include "data/battle_gfx_tables.h"
#include "data/character.h"
#include "data/level_up.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "game/battle_switches.h"
#include "game/configuration.h"
#include "ostinato/wallpaper_id.h"

#include "scenarios/battle/battle_cells.h"
#include "scenarios/ending/rewards.h"

namespace ostinato::trace {

// Everything a battle's start reads that the field sets before it calls the battle program: what
// battle::startBattle() takes, with the party as the cartridge keeps it in its cells.
struct StartScenario {
    battle::BattleStart start;
    PartyCells cells;
    game::BattleSwitches switches;
    // The byte above the random numbers' position, $00BF: the field's dialog leaves its text's x
    // position there, and no battle writes it. start.chainSawRollEntries are the cartridge's bytes it
    // picks (chainSawRollEntries()); setByteAboveRngPosition() sets the two together.
    std::uint8_t byteAboveRngPosition = 0;
};

// The 256 entries the Chain Saw's roll reads with `byteAboveRngPosition` above the random numbers'
// position: the RNG table's place on `cartridge` plus 256 × the byte.
[[nodiscard]] battle::RngEntries chainSawRollEntries(const assets::HiRomImage& cartridge,
                                                     std::uint8_t byteAboveRngPosition);

// `byte` above the random numbers' position in `scenario`, and the Chain Saw's entries it picks on
// `cartridge`.
void setByteAboveRngPosition(StartScenario& scenario, const assets::HiRomImage& cartridge, std::uint8_t byte);

// The character properties of every actor byte on `cartridge` (data/character.h), read from the cartridge once and
// kept for the program's life: what a start the oracle reads or draws takes as battle::BattleStart::
// characterProperties, as a start from the cartridge takes the ingested ones.
[[nodiscard]] std::span<const CharacterBaseStats, kActorBytes> cartridgeCharacterProperties(
    const assets::HiRomImage& cartridge);

// The tables `cartridge` holds that a battle reads past their own rows — the character, esper and command
// properties, the spell-order run, the random pick's run, the experience run, the item table's run and the run a
// dance reads — read from the cartridge once and kept for the program's life, set on `start` as a start from the
// cartridge takes the ingested ones.
void takeTheCartridgesTables(battle::BattleStart& start, const assets::HiRomImage& cartridge);
// The same tables set on `state`, as a battle started from the cartridge holds them.
void takeTheCartridgesTables(battle::BattleState& state, const assets::HiRomImage& cartridge);

// The experience run the level check reads on `cartridge` (data/level_up.h): the 65,536 bytes from two before
// the experience steps, as a battle started from the cartridge takes it.
[[nodiscard]] LevelUpExpRun levelUpExpRunOf(const assets::HiRomImage& cartridge);

// The item table's run the win's drop reads on `cartridge` (data/monster_items.h): the 65,536 bytes from the
// table's start, as a battle started from the cartridge takes it.
[[nodiscard]] MonsterItemsRun monsterItemsRunOf(const assets::HiRomImage& cartridge);

// The run a dance reads for the background shown on `cartridge` (data/battle_gfx_tables.h): the 256 bytes from the
// start of the table of the backgrounds a dance keeps, as a battle started from the cartridge takes it.
[[nodiscard]] DanceKeptRun danceKeptRunOf(const assets::HiRomImage& cartridge);

// The window palettes a new game writes into the saved game on `cartridge`: colors 1 to 7 of each wallpaper's
// palette (text::defaultWindowPalettes()).
[[nodiscard]] std::array<game::WindowPalette, kWallpaperCount> newGameWindowPalettesOf(
    const assets::HiRomImage& cartridge);

// The battle's cells, $7E:0000-3FFF, one byte per cell.
using BattleCells = std::array<std::uint8_t, 0x4000>;

// A call of the sound program's entry (ExecSound_ext, sound/sound_main.asm:81-82) as the graphics program makes
// it: the command, the song and the volume from $1300-$1302. The oracle answers it in the sound program's place
// and compares no sound.
struct SoundCall {
    std::uint8_t command = 0;
    std::uint8_t song = 0;
    std::uint8_t volume = 0;
    friend bool operator==(const SoundCall&, const SoundCall&) = default;
};

// A place the setup's cast stands a party slot on, as the graphics program keeps it: the entry's x and y doubled,
// or $FFFF each where it gives none.
struct CastPosition {
    std::uint16_t x = 0xFFFF;
    std::uint16_t y = 0xFFFF;
    friend bool operator==(const CastPosition&, const CastPosition&) = default;
};

// The graphics program's cells past $7E:3FFF that show the party as the scene sets it up (cells/battle/
// shown_party.h): the slots shown in the party, the HUD's four lines, the cast's four places and the background
// shown, its low byte.
struct ShownPartyCells {
    std::uint8_t slotsShownInTheParty = 0;
    std::array<std::uint8_t, 4> hudLineOrder{};
    std::array<CastPosition, 4> castPositions{};
    std::uint8_t backgroundShown = 0;
    friend bool operator==(const ShownPartyCells&, const ShownPartyCells&) = default;
};

// The same cells as the port's state shows the party: its slots shown in the party, its HUD's lines
// (battle::hudLineOrder()), the places the scene stands its cast on (BattleState::castPlaces) and the background
// shown (BattleState::backgroundShown).
[[nodiscard]] ShownPartyCells shownPartyOf(const battle::BattleState& state);

// Every line where two readings of the cells part, each naming the cell and both values; empty when they agree.
[[nodiscard]] std::string differences(const ShownPartyCells& port, const ShownPartyCells& guest);

// The battle program's start as the cartridge made it: its cells at the loop's first frame wait, the
// graphics calls up to there, and whether the call reached that wait and then returned.
struct StartResult {
    BattleCells cells{};
    // The graphics program's cells that show the party, read with the cells.
    ShownPartyCells shownParty;
    // The bytes past the party's records as the battle program hands them to the opening's graphics command, before
    // its sheet load lays the first party slot's sheet over them: what the start's equipment refreshes wrote there.
    battle::PastTheRecords pastTheRecordsAtTheOpening;
    std::vector<GraphicsCall> calls;
    // The graphics program's calls of the sound program up to there.
    std::vector<SoundCall> soundCalls;
    bool reachedTheLoop = false;
    bool returned = false;
    // Every cell the start read before anything wrote it, up to the loop's first frame wait (as
    // DamageOracle::unwrittenReads() lists them).
    std::vector<UnwrittenRead> unwrittenReads;
    // Every cell of $7E:0000-3FFF the battle program wrote up to the loop's first frame wait.
    std::set<std::uint32_t> battleWrites;
    // Every read of $7E:0000-3FFF the battle program made after the loop's first frame wait of a cell
    // nothing had written since, with the byte it found: what the comparison point carried on.
    std::vector<UnwrittenRead> readsAfterThePoint;
    // Every read the battle program made of $7E:4000-$7F:FFFF that is not on kCellsNotCompared, with
    // the byte it found.
    std::vector<UnwrittenRead> readsBeyondTheBattlesCells;
};

// A start checked against the cartridge (DamageOracle::checkStart()): every line where the two starts
// part, empty when they agree, with the cartridge's start and the port's.
struct StartCheck {
    std::string differences;
    StartResult cartridge;
    battle::BattleState port;
};

// Every field where two start scenarios differ, one per line naming it and both values; empty when
// they agree.
[[nodiscard]] std::string differences(const StartScenario& a, const StartScenario& b);

// The port's start over `scenario` (battle::startBattle()), with the game's text and the monsters'
// sprites the start reads.
[[nodiscard]] battle::BattleState portStart(const StartScenario& scenario, const TextCorpus& text,
                                            const MonsterSprites& sprites);

}  // namespace ostinato::trace
