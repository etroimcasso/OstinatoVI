// The port's start over a scenario, and the differences between two start scenarios.

#include "scenarios/battle/start.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "retropp/memory_region.h"

#include "assets/rom_reader.h"
#include "battle/battle_core.h"
#include "battle/battle_hooks.h"
#include "battle/battle_rng.h"
#include "battle/battle_inventory.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/command_executor.h"
#include "battle/items_obtained.h"
#include "data/battle_commands.h"
#include "data/battle_tables.h"
#include "data/esper_properties.h"
#include "data/monster_sprites.h"
#include "data/rom_regions.h"
#include "data/text_corpus.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "game/configuration.h"
#include "ostinato/game_version.h"
#include "ostinato/rom_asset.h"
#include "text/window_art.h"

#include "battle/battle_layout.h"
#include "battle/presentation.h"
#include "data/ai_scripts.h"

#include "cartridge/cells/battle/shown_party.h"
#include "scenarios/common/report_text.h"
#include "scenarios/ending/rewards_shared.h"

namespace ostinato::trace {

using namespace detail;

ShownPartyCells shownPartyOf(const battle::BattleState& state) {
    ShownPartyCells shown;
    shown.slotsShownInTheParty = cartridge::cells::kSlotsShownInThePartyHighBits;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        if (state.slotsShownInTheParty.has(battle::BattlerSlot::character(position))) {
            shown.slotsShownInTheParty = static_cast<std::uint8_t>(shown.slotsShownInTheParty | 1u << position);
        }
    }
    shown.hudLineOrder.fill(cartridge::cells::kNoHudLine);
    const std::vector<int> lines = battle::hudLineOrder(state);
    for (std::size_t line = 0; line < lines.size() && line < shown.hudLineOrder.size(); ++line) {
        shown.hudLineOrder[line] = static_cast<std::uint8_t>(lines[line]);
    }
    // The scene's places: the cell holds the place's x, its angle less the base, and its y.
    for (std::size_t slot = 0; slot < shown.castPositions.size(); ++slot) {
        if (const std::optional<battle::PartyPlace>& place = state.castPlaces[slot]) {
            shown.castPositions[slot] = CastPosition{.x = static_cast<std::uint16_t>(place->angle - battle::kCastAngleBase),
                                                     .y = static_cast<std::uint16_t>(place->y)};
        }
    }
    shown.backgroundShown = static_cast<std::uint8_t>(state.backgroundShown);
    return shown;
}

std::string differences(const ShownPartyCells& port, const ShownPartyCells& guest) {
    std::string out;
    addLine(out, "$7E:6192, the slots shown in the party", port.slotsShownInTheParty, guest.slotsShownInTheParty);
    for (std::size_t line = 0; line < port.hudLineOrder.size(); ++line) {
        addLine(out, ("$7E:64D6, HUD line " + std::to_string(line)).c_str(), port.hudLineOrder[line],
                guest.hudLineOrder[line]);
    }
    for (std::size_t slot = 0; slot < port.castPositions.size(); ++slot) {
        const std::string of = "$7E:6246, party slot " + std::to_string(slot) + "'s cast place ";
        addLine(out, (of + "x").c_str(), port.castPositions[slot].x, guest.castPositions[slot].x);
        addLine(out, (of + "y").c_str(), port.castPositions[slot].y, guest.castPositions[slot].y);
    }
    addLine(out, "$7E:ECB8, the background shown", port.backgroundShown, guest.backgroundShown);
    return out;
}

std::string differences(const StartScenario& a, const StartScenario& b) {
    std::string lines;
    const auto field = [&](const char* name, long ours, long theirs) {
        if (ours != theirs) {
            lines += std::string{name} + " " + std::to_string(ours) + " / " + std::to_string(theirs) + "\n";
        }
    };
    const battle::BattleStart& x = a.start;
    const battle::BattleStart& y = b.start;
    field("formation", x.formation.raw, y.formation.raw);
    field("background", static_cast<long>(x.background), static_cast<long>(y.background));
    field("byte after the background", x.byteAfterTheBackground, y.byteAfterTheBackground);
    field("field's battle flags", x.fieldFlags.bits, y.fieldFlags.bits);
    for (std::size_t i = 0; i < x.bytesAfterTheFieldFlags.size(); ++i) {
        const std::string name = "byte " + std::to_string(i) + " after the field's battle flags";
        field(name.c_str(), x.bytesAfterTheFieldFlags[i], y.bytesAfterTheFieldFlags[i]);
    }
    field("field's equipment effects", x.fieldEquipmentEffects.bits, y.fieldEquipmentEffects.bits);
    field("Gau recruited", x.gauRecruited, y.gauRecruited);
    field("Shadow available", x.shadowAvailable, y.shadowAvailable);
    field("play clock's frames", x.playTimeFrames, y.playTimeFrames);
    field("frame count", x.frameCount, y.frameCount);
    field("byte above the random numbers' position", a.byteAboveRngPosition, b.byteAboveRngPosition);
    // The Chain Saw's entries, by the first that differs.
    for (std::size_t entry = 0; entry < x.chainSawRollEntries.size(); ++entry) {
        if (x.chainSawRollEntries[entry] != y.chainSawRollEntries[entry]) {
            const std::string name = "Chain Saw's roll entry " + std::to_string(entry);
            field(name.c_str(), x.chainSawRollEntries[entry], y.chainSawRollEntries[entry]);
            break;
        }
    }
    for (std::size_t place = 0; place < x.itemsObtainedTail.size(); ++place) {
        const battle::ItemRecord& ours = x.itemsObtainedTail[place];
        const battle::ItemRecord& theirs = y.itemsObtainedTail[place];
        for (std::size_t byte = 0; byte < ours.size(); ++byte) {
            const std::string name = "items obtained tail " + std::to_string(place) + " byte " + std::to_string(byte);
            field(name.c_str(), ours[byte], theirs[byte]);
        }
    }
    field("a colosseum match", x.colosseum.has_value(), y.colosseum.has_value());
    if (x.colosseum && y.colosseum) {
        field("wager", static_cast<long>(x.colosseum->wager), static_cast<long>(y.colosseum->wager));
        field("prize", static_cast<long>(x.colosseum->prize), static_cast<long>(y.colosseum->prize));
        field("opponent", static_cast<long>(x.colosseum->opponent), static_cast<long>(y.colosseum->opponent));
        field("fighter", static_cast<long>(x.colosseum->fighter), static_cast<long>(y.colosseum->fighter));
    }
    field("final battle's line", static_cast<long>(x.finalBattleOrder.size()), static_cast<long>(y.finalBattleOrder.size()));
    for (std::size_t i = 0; i < std::min(x.finalBattleOrder.size(), y.finalBattleOrder.size()); ++i) {
        field("final battle's line place", static_cast<long>(x.finalBattleOrder[i]), static_cast<long>(y.finalBattleOrder[i]));
    }
    for (std::size_t i = 0; i < game::kBattleVariables; ++i) {
        field("battle switches byte", a.switches.variables[i], b.switches.variables[i]);
    }
    const std::vector<PartyCell> ours = partyImage(a.cells);
    const std::vector<PartyCell> theirs = partyImage(b.cells);
    for (std::size_t i = 0; i < std::min(ours.size(), theirs.size()); ++i) {
        if (ours[i].value != theirs[i].value) {
            lines += partyCellName(ours[i].at) + " " + std::to_string(ours[i].value) + " / " +
                     std::to_string(theirs[i].value) + "\n";
        }
    }
    const game::Party& p = a.cells.party;
    const game::Party& q = b.cells.party;
    field("party played", p.currentParty, q.currentParty);
    for (std::size_t slot = 0; slot < game::kInventorySlots; ++slot) {
        field("inventory item", static_cast<long>(p.inventory[slot].item), static_cast<long>(q.inventory[slot].item));
        field("inventory quantity", p.inventory[slot].quantity, q.inventory[slot].quantity);
    }
    field("steps", p.steps, q.steps);
    field("hours at the last save", p.playTimeAtLastSave.hours, q.playTimeAtLastSave.hours);
    field("minutes at the last save", p.playTimeAtLastSave.minutes, q.playTimeAtLastSave.minutes);
    field("seconds at the last save", p.playTimeAtLastSave.seconds, q.playTimeAtLastSave.seconds);
    field("party's z-level", x.partyZLevel, y.partyZLevel);
    field("actor below the records", x.actorBelowTheRecords, y.actorBelowTheRecords);
    field("monsters' byte of the targets being made", x.targetsMonstersByteAtEntry, y.targetsMonstersByteAtEntry);
    field("top slot's party byte", x.topSlotTargetsAtEntry.characters.bits, y.topSlotTargetsAtEntry.characters.bits);
    field("top slot's monsters' byte", x.topSlotTargetsAtEntry.monsters.bits, y.topSlotTargetsAtEntry.monsters.bits);
    for (std::size_t line = 0; line < battle::kMonsterNameLines; ++line) {
        const std::string which = "name line " + std::to_string(line);
        field((which + "'s name drawn").c_str(),
              x.monsterNamesDrawn[line].name ? static_cast<int>(*x.monsterNamesDrawn[line].name) : -1,
              y.monsterNamesDrawn[line].name ? static_cast<int>(*y.monsterNamesDrawn[line].name) : -1);
        field((which + "'s count drawn").c_str(), x.monsterNamesDrawn[line].alive, y.monsterNamesDrawn[line].alive);
    }
    return lines;
}

battle::RngEntries chainSawRollEntries(const assets::HiRomImage& cartridge, std::uint8_t byteAboveRngPosition) {
    const std::optional<retropp::MemoryRegion> table = romRegion(RomAsset::RNG_TBL, Language::EN);
    if (!table) {
        throw std::logic_error("the US cartridges' RNG table has no place in the region table");
    }
    const std::span<const std::uint8_t> bytes = cartridge.readWithIndexHighByte(*table, byteAboveRngPosition);
    battle::RngEntries entries{};
    std::copy_n(bytes.begin(), entries.size(), entries.begin());
    return entries;
}

void setByteAboveRngPosition(StartScenario& scenario, const assets::HiRomImage& cartridge, std::uint8_t byte) {
    scenario.byteAboveRngPosition = byte;
    scenario.start.chainSawRollEntries = chainSawRollEntries(cartridge, byte);
}

std::span<const CharacterBaseStats, kActorBytes> cartridgeCharacterProperties(const assets::HiRomImage& cartridge) {
    const std::optional<retropp::MemoryRegion> table = romRegion(RomAsset::CHAR_PROP, Language::EN);
    if (!table) {
        throw std::logic_error("the US cartridges' character properties have no place in the region table");
    }
    const std::span<const std::uint8_t> fromTheTable = cartridge.readToEnd(table->at);
    static std::mutex guard;
    static std::map<const std::uint8_t*, std::unique_ptr<const CharacterPropertiesByActor>> read;
    const std::lock_guard<std::mutex> held{guard};
    auto& properties = read[fromTheTable.data()];
    if (!properties) {
        properties = std::make_unique<const CharacterPropertiesByActor>(characterPropertiesFrom(fromTheTable));
    }
    return *properties;
}

namespace {

// The region `asset` places on the US cartridges.
retropp::MemoryRegion usRegion(RomAsset asset, const char* what) {
    const std::optional<retropp::MemoryRegion> region = romRegion(asset, Language::EN);
    if (!region) {
        throw std::logic_error(std::string{"the US cartridges' "} + what + " have no place in the region table");
    }
    return *region;
}

// `read(bytes)` of the cartridge's bytes in `region`, made once per cartridge and kept for the program's life.
template <typename Table, typename Read>
const Table& keptFor(const assets::HiRomImage& cartridge, retropp::MemoryRegion region, Read read) {
    const std::span<const std::uint8_t> bytes = cartridge.read(region);
    static std::mutex guard;
    static std::map<const std::uint8_t*, std::unique_ptr<const Table>> kept;
    const std::lock_guard<std::mutex> held{guard};
    auto& table = kept[bytes.data()];
    if (!table) {
        table = std::make_unique<const Table>(read(bytes));
    }
    return *table;
}

}  // namespace

void takeTheCartridgesTables(battle::BattleStart& start, const assets::HiRomImage& cartridge) {
    start.characterProperties = cartridgeCharacterProperties(cartridge);
    start.esperProperties = keptFor<EsperPropertiesByNumber>(
        cartridge, usRegion(RomAsset::GENJU_PROP, "esper properties"),
        [](std::span<const std::uint8_t> bytes) { return esperPropertiesFrom(bytes); });
    start.commandProperties = keptFor<BattleCommandPropertiesByCommand>(
        cartridge, usRegion(RomAsset::BATTLE_CMD_PROP, "battle command properties"),
        [](std::span<const std::uint8_t> bytes) { return battleCommandPropertiesFrom(bytes); });
    start.magicOrderRun = MagicOrderRun{cartridge.read(usRegion(RomAsset::MAGIC_ORDER, "spell-order tables")).data(),
                                        kMagicOrderRunBytes};
    start.randomPickRun = RandomPickRun{
        cartridge.read(usRegion(RomAsset::CONFUSED_CMD_TBL, "random pick's command tables")).data(), kRandomPickRunBytes};
    start.levelUpExpRun = levelUpExpRunOf(cartridge);
    start.monsterItemsRun = monsterItemsRunOf(cartridge);
    start.danceKeptRun = danceKeptRunOf(cartridge);
    start.aiScriptPointers = aiScriptPointersOf(cartridge);
    start.cartridgeImage = cartridge.bytes();
}

void takeTheCartridgesTables(battle::BattleState& state, const assets::HiRomImage& cartridge) {
    battle::BattleStart start;
    takeTheCartridgesTables(start, cartridge);
    state.characterProperties = start.characterProperties;
    state.esperProperties = start.esperProperties;
    state.commandProperties = start.commandProperties;
    state.magicOrderRun = start.magicOrderRun;
    state.randomPickRun = start.randomPickRun;
    state.levelUpExpRun = start.levelUpExpRun;
    state.monsterItemsRun = start.monsterItemsRun;
    state.danceKeptRun = start.danceKeptRun;
}

LevelUpExpRun levelUpExpRunOf(const assets::HiRomImage& cartridge) {
    return LevelUpExpRun{cartridge.read(usRegion(RomAsset::LEVEL_UP_EXP_RUN, "experience steps")).data(),
                         kLevelUpExpRunBytes};
}

MonsterItemsRun monsterItemsRunOf(const assets::HiRomImage& cartridge) {
    return MonsterItemsRun{cartridge.read(usRegion(RomAsset::MONSTER_ITEMS_RUN, "monster item table")).data(),
                           kMonsterItemsRunBytes};
}

DanceKeptRun danceKeptRunOf(const assets::HiRomImage& cartridge) {
    return DanceKeptRun{
        cartridge.read(usRegion(RomAsset::DANCE_NO_CHANGE_BG_RUN, "backgrounds a dance keeps")).data(),
        kDanceKeptRunBytes};
}

std::span<const std::uint8_t> aiScriptPointersOf(const assets::HiRomImage& cartridge) {
    return cartridge.read(usRegion(RomAsset::AI_SCRIPT_PTRS, "monster script pointers")).first(kAiScriptPointerBytes);
}

std::array<game::WindowPalette, kWallpaperCount> newGameWindowPalettesOf(const assets::HiRomImage& cartridge) {
    return text::defaultWindowPalettes(
        text::WindowArt{.palettes = cartridge.read(usRegion(RomAsset::WINDOW_PAL, "window palettes"))});
}

battle::BattleState portStart(const StartScenario& scenario, const TextCorpus& text, const MonsterSprites& sprites) {
    battle::BattleHooks hooks;
    battle::CommandExecutor executor{hooks, text, sprites};
    // The start check reads the cartridge's cells at the loop's first frame wait, after the loop is entered: the
    // port's start is taken to the same place.
    battle::BattleState state =
        battle::startBattle(scenario.start, scenario.cells.party, scenario.switches, text, sprites, executor);
    battle::enterTheLoop(state);
    return state;
}

}  // namespace ostinato::trace
