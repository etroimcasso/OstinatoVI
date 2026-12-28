// The start sweep's draws, the records given to a setup's cast, and the reach table's rows.

#include "scenarios/battle/start_draw.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/rom_reader.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "data/ai_scripts.h"
#include "data/battle_tables.h"
#include "data/cartridge_color.h"
#include "data/char_ai.h"
#include "data/formations.h"
#include "data/text_corpus.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "game/configuration.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/formation_ref.h"
#include "ostinato/item_id.h"
#include "ostinato/item_effects.h"
#include "ostinato/monster_id.h"
#include "ostinato/status_id.h"

#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/party.h"
#include "scenarios/common/draws.h"
#include "scenarios/ending/records_shared.h"
#include "scenarios/ending/rewards_shared.h"

namespace ostinato::trace {

using namespace detail;
using namespace cartridge::cells;

namespace {

// The colosseum's two formations are the last two, and the formations below them are the field's.
constexpr int kFirstColosseumFormation = 574;
// A randomized formation becomes itself or one of the three after it.
constexpr int kRandomizedSpread = 3;
// The sixth monster slot: Gau comes back from the Veldt only when the formation leaves it empty.
constexpr std::size_t kGauReturnSlot = 5;
constexpr int kConditionalBattles = 8;
// The commands a record holds: Fight to Magitek, or none.
constexpr std::uint8_t kRecordCommands = 0x1E;
// The battle backgrounds, Tentacles the last.
constexpr int kBackgrounds = static_cast<int>(BattleBackgroundId::TENTACLES) + 1;
// The battle speeds the config menu offers, and the eight spell orders the setting's three bits hold: the menu
// offers six, and a won battle's spell learning that lands on the byte, or an edited save, leaves 6 or 7.
constexpr int kSpeedSettings = 6;
constexpr int kSpellOrders = 8;
// The play clock's frames, 1 to 60.
constexpr int kPlayClockFramesMost = 60;
constexpr int kMaxItemQuantity = 99;
constexpr int kSaveHoursMost = 99;
constexpr int kSaveMinutesMost = 59;
constexpr std::uint32_t kStepsMost = 9999999;
// The byte above the random numbers' position: not zero one start in this many, drawn from its own place.
constexpr unsigned kAboveRngPositionSetOneIn = 4;
constexpr std::uint32_t kAboveRngPositionPlace = 1;
// The generator of its own the field's leavings are drawn from, and the saved play time's seconds.
constexpr std::uint32_t kFieldLeavingsPlace = 3;
constexpr int kSaveSecondsMost = 59;
// The generator of its own the bytes past the party's records are drawn from: the record past the records and the
// three bytes of the record below the first in work RAM's second bank, each any byte, as the field's first map
// layer's tiles hold any byte there.
constexpr std::uint32_t kPastTheRecordsPlace = 4;
// The generator of its own the field's cells after the background are drawn from: the byte after the background,
// the five bits of the field's battle flags no program reads, and the seven bytes after the flags, each any byte, as
// the last battle may have left them.
constexpr std::uint32_t kFieldCellsPlace = 5;
constexpr std::uint8_t kFlagsNoProgramReads = 0xF4;
// The generator of its own the rest of the configuration is drawn from: every settings byte but the font color any
// byte, then the message speed and the wallpaper as the config menu offers them.
constexpr std::uint32_t kConfigurationPlace = 6;
constexpr int kMessageSpeeds = 6;
constexpr int kWallpapersOffered = 8;
// The generator of its own the font color and the window palettes are drawn from: a new game's one start in two —
// white and the cartridge's palettes — and otherwise every color any word, as a won battle's spell learning or an
// edited save leaves them.
constexpr std::uint32_t kColorsPlace = 7;
constexpr unsigned kNewGameColorsOneIn = 2;
constexpr int kByteMost = 255;

// The formation's possible battle types, as ChooseBattleType tests them (battle_main.asm:7556-7578).
constexpr std::uint8_t kFrontBit = 0x10;
constexpr std::uint8_t kBackBit = 0x20;
constexpr std::uint8_t kPincerBit = 0x40;
constexpr std::uint8_t kSideBit = 0x80;
constexpr std::uint8_t kAllButPincer = kFrontBit | kBackBit | kSideBit;
constexpr std::uint8_t kAllButBack = kFrontBit | kPincerBit | kSideBit;
constexpr std::uint8_t kAllButSide = kFrontBit | kBackBit | kPincerBit;
constexpr int kAlliesForSideAttack = 3;

// The formation byte and the scripted setup the start lays (LoadBattleProp :7973-7977, InitParty
// :7786-7792): the third byte's top bit turns a setup on, and the fourth names it.
constexpr std::uint32_t kSetupFlags = kWorkRam + 0x2F49;
constexpr std::uint32_t kSetupIndex = kWorkRam + 0x2F4A;
constexpr std::uint8_t kSetupOn = 0x80;
constexpr std::uint8_t kBattleTypeFront = 0;
constexpr std::uint8_t kBattleTypeBack = 1;
constexpr std::uint8_t kBattleTypePincer = 2;
constexpr std::uint8_t kBattleTypeSide = 3;

constexpr std::array<std::string_view, 24> kReachRows{{
    "front attack",
    "back attack",
    "pincer attack",
    "side attack",
    "preemptive strike",
    "colosseum",
    "final battle",
    "scripted setup",
    "Gau's return",
    "empty party slot",
    "morphed member",
    "randomized formation",
    "conditional battle",
    "fewer than three: side attack ruled out",
    "fewer than three: only a side attack",
    "Back Guard: pincer ruled out",
    "Back Guard: only a pincer",
    "Back Guard: back attack ruled out",
    "Back Guard: only a back attack",
    "Gale Hairpin: front attack",
    "Gale Hairpin: side attack",
    "menus shut: no preemptive strike",
    "a spell placed past the list",
    "a spell placed over the field's flags",
}};

// The spell list's places, and the place past them that is the field's battle flags ($11A0 + 68 = $11E4).
constexpr int kListPlaces = 54;
constexpr int kFieldFlagsPlace = 68;

// The places past the list the start's spell lists write (InitSpellList :14101-14121): every spell a seated member
// among the first twelve characters knows, placed by the party's spell order over the battle's order run.
std::set<int> placesPastTheList(const battle::BattleState& port) {
    std::set<int> places;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const std::optional<CharacterPropId> actor = port.at(battle::BattlerSlot::character(position)).actor;
        if (!actor || static_cast<std::size_t>(*actor) >= game::kSpellLearners) {
            continue;
        }
        const game::SpellProgress& known = port.party.spells[static_cast<std::size_t>(*actor)];
        for (int spell = 0; spell < kListPlaces; ++spell) {
            if (!known.knows(static_cast<AttackId>(spell))) {
                continue;
            }
            const std::size_t band = spell < static_cast<int>(AttackId::SCAN)   ? 0
                                     : spell < static_cast<int>(AttackId::CURE) ? 1
                                                                                : 2;
            const int place =
                (spell + port.magicOrderRun[band * kBlackMagicOrder.size() + port.config.magicOrder]) & kByteMost;
            if (place >= kListPlaces) {
                places.insert(place);
            }
        }
    }
    return places;
}

std::uint8_t at(const BattleCells& cells, std::uint32_t cell) { return cells[cell - kWorkRam]; }

// The formations a start asking for `asked` can fight: a conditional battle whose switch is on
// replaces it, last row first, and a randomized formation is itself or one of the three after it
// (LoadBattleProp :7943-7965).
std::vector<FormationId> formationsFought(FormationRef asked, const game::BattleSwitches& switches) {
    for (int row = kConditionalBattles - 1; row >= 0; --row) {
        if (!switches.isSet(game::kConditionalBattleSwitches + row)) {
            continue;
        }
        const ConditionalBattle& conditional = getConditionalBattle(static_cast<std::size_t>(row));
        if (conditional.trigger.raw == asked.raw) {
            asked = conditional.replacement;
        }
    }
    std::vector<FormationId> fought{asked.formationId()};
    if (asked.randomizePlus3()) {
        for (int more = 1; more <= kRandomizedSpread; ++more) {
            fought.push_back(static_cast<FormationId>(static_cast<int>(asked.formationId()) + more));
        }
    }
    return fought;
}

bool holdsActor(const game::Party& party, CharacterPropId actor) {
    return std::any_of(party.characters.begin(), party.characters.end(),
                       [&](const game::CharacterRecord& record) { return record.actor == actor; });
}

// The field's formations (every one below the colosseum's) for which `keep` holds.
std::vector<int> formationsWhere(bool (*keep)(FormationId)) {
    std::vector<int> ids;
    for (int id = 0; id < kFirstColosseumFormation; ++id) {
        if (keep(static_cast<FormationId>(id))) {
            ids.push_back(id);
        }
    }
    return ids;
}

const std::vector<int>& setupFormations() {
    static const std::vector<int> ids =
        formationsWhere([](FormationId id) { return getFormationAux(id).characterAiEnabled(); });
    return ids;
}

const std::vector<int>& formationsOfOnlyAPincerOrABackAttack() {
    static const std::vector<int> ids = formationsWhere([](FormationId id) {
        const std::uint8_t types = getFormationAux(id).possibleBattleTypes();
        return types == kPincerBit || types == kBackBit;
    });
    return ids;
}

const std::vector<int>& formationsOfOnlyASideAttack() {
    static const std::vector<int> ids =
        formationsWhere([](FormationId id) { return getFormationAux(id).possibleBattleTypes() == kSideBit; });
    return ids;
}

const std::vector<int>& formationsWithASideAttack() {
    static const std::vector<int> ids = formationsWhere([](FormationId id) { return getFormationAux(id).sidePossible(); });
    return ids;
}

const std::vector<int>& formationsWithAPincer() {
    static const std::vector<int> ids =
        formationsWhere([](FormationId id) { return getFormationAux(id).pincerPossible(); });
    return ids;
}

const std::vector<int>& formationsWithABackAttack() {
    static const std::vector<int> ids = formationsWhere([](FormationId id) { return getFormationAux(id).backPossible(); });
    return ids;
}

const std::vector<int>& formationsGauMayFollow() {
    static const std::vector<int> ids =
        formationsWhere([](FormationId id) { return getFormation(id).slotEmpty(kGauReturnSlot); });
    return ids;
}

// The steps of a monster's script a walk of a formation's changes reads.
enum class ScriptSteps : std::uint8_t { TurnAndCounterattack, Counterattack };

// Whether a monster in one of `id`'s slots has, among the steps `read` names, a step that changes the formation
// (ai::ChangeBattle) for which `keep` holds, given the slot the monster stands in and the change.
bool aMonsterChangesTheFormation(FormationId id, ScriptSteps read,
                                 bool (*keep)(std::size_t slot, const ai::ChangeBattle& change)) {
    const Formation& formation = getFormation(id);
    for (std::size_t slot = 0; slot < static_cast<std::size_t>(battle::kMonsterSlots); ++slot) {
        if (formation.slotEmpty(slot) || static_cast<std::size_t>(formation.monsterId(slot)) >= aiScripts().size()) {
            continue;
        }
        const AiScript& script = aiScript(formation.monsterId(slot));
        const auto changes = [&](std::span<const AiStep> steps) {
            return std::any_of(steps.begin(), steps.end(), [&](const AiStep& step) {
                const ai::ChangeBattle* change = step.as<ai::ChangeBattle>();
                return change != nullptr && keep(slot, *change);
            });
        };
        if ((read == ScriptSteps::TurnAndCounterattack && changes(script.turn)) || changes(script.counter)) {
            return true;
        }
    }
    return false;
}

int pick(std::mt19937& rng, const std::vector<int>& from) { return from[rng() % from.size()]; }

// The battle type and strike a drawn start aims its play clock at.
enum class Aim : std::uint8_t { Front, Back, Pincer, Side, Preemptive };
constexpr unsigned kAims = 5;

// The kinds of start the sweep draws, one time in twelve each, every one set up to reach what it is
// named for.
enum class StartKind : std::uint8_t {
    Colosseum,
    FinalBattle,
    ScriptedSetup,
    GausReturn,
    ConditionalBattle,
    PermanentMorph,
    SideAttack,
    PincerAttack,
    BackAttack,
    BackGuardWithNothingElse,
    FewerThanThreeWithOnlyASideAttack,
    AnyFormation,
};
constexpr unsigned kStartKinds = 12;

bool aimed(const battle::BattleState& state, Aim aim) {
    switch (aim) {
        case Aim::Front:
            return state.battleType == battle::BattleType::Front && !state.preemptive;
        case Aim::Back:
            return state.battleType == battle::BattleType::Back;
        case Aim::Pincer:
            return state.battleType == battle::BattleType::Pincer;
        case Aim::Side:
            return state.battleType == battle::BattleType::Side;
        case Aim::Preemptive:
            return state.preemptive;
    }
    return false;
}

// The records in the party played, last first.
std::vector<std::size_t> playing(const game::Party& party) {
    std::vector<std::size_t> records;
    for (std::size_t r = game::kCharacterRecords; r-- > 0;) {
        if (party.membership[r].party == party.currentParty) {
            records.push_back(r);
        }
    }
    return records;
}

// The party played made `count` members in slots 0 on, each standing (not dead, petrified or a
// zombie, and with HP); every other record of the party leaves it.
void seatStanding(std::mt19937& rng, game::Party& party, int count) {
    for (game::PartyMembership& member : party.membership) {
        if (member.party == party.currentParty) {
            member.party = 0;
        }
    }
    std::vector<std::size_t> records(game::kCharacterRecords);
    for (std::size_t r = 0; r < records.size(); ++r) {
        records[r] = r;
    }
    std::shuffle(records.begin(), records.end(), rng);
    for (int slot = 0; slot < count; ++slot) {
        const std::size_t r = records[static_cast<std::size_t>(slot)];
        party.membership[r] = game::PartyMembership{.party = party.currentParty,
                                                    .slot = static_cast<std::uint8_t>(slot),
                                                    .backRow = oneIn(rng, 2),
                                                    .enabled = true,
                                                    .visible = true};
        game::CharacterRecord& record = party.characters[r];
        record.status = record.status.without(battle::kFallen);
        record.maxHp = std::max<std::uint16_t>(record.maxHp, 1);
        record.hp = std::max<std::uint16_t>(record.hp, 1);
    }
}

PartyCells drawParty(std::mt19937& rng) {
    PartyCells cells = drawPartyCells(rng);
    game::Party& party = cells.party;
    party.currentParty = static_cast<std::uint8_t>(1 + rng() % 3);
    for (game::CharacterRecord& record : party.characters) {
        for (BattleCommandId& command : record.commands) {
            command = oneIn(rng, 5) ? BattleCommandId::NONE : static_cast<BattleCommandId>(rng() % kRecordCommands);
        }
    }
    for (game::InventorySlot& slot : party.inventory) {
        slot = oneIn(rng, 2) ? game::InventorySlot{.item = ItemId::EMPTY, .quantity = 0}
                             : game::InventorySlot{.item = drawItem(rng),
                                                   .quantity = static_cast<std::uint8_t>(1 + upTo(rng, kMaxItemQuantity - 1))};
    }
    party.steps = static_cast<std::uint32_t>(rng() % (kStepsMost + 1));
    party.playTimeAtLastSave = game::PlayTime{.hours = static_cast<std::uint8_t>(upTo(rng, kSaveHoursMost)),
                                              .minutes = static_cast<std::uint8_t>(upTo(rng, kSaveMinutesMost))};
    return cells;
}

}  // namespace

const std::vector<int>& fieldFormationsWithAScriptedSetup() { return setupFormations(); }

namespace {

// The sixteen records in an order drawn from `rng`.
std::vector<std::size_t> everyRecordInADrawnOrder(std::mt19937& rng) {
    std::vector<std::size_t> records(game::kCharacterRecords);
    for (std::size_t r = 0; r < records.size(); ++r) {
        records[r] = r;
    }
    std::shuffle(records.begin(), records.end(), rng);
    return records;
}

}  // namespace

void drawTheFinalBattlesLine(std::mt19937& rng, battle::BattleStart& start) {
    std::vector<std::size_t> records = everyRecordInADrawnOrder(rng);
    records.resize(kFinalLineLeast + rng() % (kFinalLineMost - kFinalLineLeast + 1));
    start.finalBattleOrder = records;
}

void drawTheFinalBattlesLine(std::mt19937& rng, battle::BattleStart& start, std::size_t records) {
    std::vector<std::size_t> line = everyRecordInADrawnOrder(rng);
    line.resize(records);
    start.finalBattleOrder = line;
}

const std::vector<int>& fieldFormationsWhoseScriptsChangeTheFormation() {
    static const std::vector<int> ids = formationsWhere([](FormationId id) {
        return aMonsterChangesTheFormation(id, ScriptSteps::TurnAndCounterattack,
                                           [](std::size_t, const ai::ChangeBattle&) { return true; });
    });
    return ids;
}

const std::vector<int>& fieldFormationsWhoseCounterattackScriptsEmptyTheirSlot() {
    static const std::vector<int> ids = formationsWhere([](FormationId id) {
        return aMonsterChangesTheFormation(id, ScriptSteps::Counterattack,
                                           [](std::size_t slot, const ai::ChangeBattle& change) {
                                               return getFormation(change.formation).slotEmpty(slot);
                                           });
    });
    return ids;
}

void giveTheCastRecords(StartScenario& scenario) {
    game::Party& party = scenario.cells.party;
    std::set<CharAiId> setups;
    for (const FormationId fought : formationsFought(scenario.start.formation, scenario.switches)) {
        const FormationAux& aux = getFormationAux(fought);
        if (aux.characterAiEnabled()) {
            setups.insert(static_cast<CharAiId>(aux.characterAiIndex()));
        }
    }
    if (scenario.start.fieldFlags.gauMayAppear()) {
        setups.insert(CharAiId::GAU_VELDT);
    }
    // The records a start reads besides the party played's: the final battle's line and the
    // colosseum's fighter.
    std::set<std::size_t> kept{scenario.start.finalBattleOrder.begin(), scenario.start.finalBattleOrder.end()};
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        if (party.membership[r].party == party.currentParty ||
            (scenario.start.colosseum && party.characters[r].actor == scenario.start.colosseum->fighter)) {
            kept.insert(r);
        }
    }
    for (const CharAiId setup : setups) {
        for (const CharAiSlot& cast : charAiSetup(setup).slots) {
            if (cast.isEmpty()) {
                continue;
            }
            const CharacterPropId actor = cast.character.characterProperties();
            if (holdsActor(party, actor)) {
                continue;
            }
            for (std::size_t record = game::kCharacterRecords; record-- > 0;) {
                if (!kept.contains(record)) {
                    party.characters[record].actor = actor;
                    kept.insert(record);
                    break;
                }
            }
        }
    }
}

StartScenario drawStartScenario(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    StartScenario s;
    s.start.noDanceBackground = noDanceBackground;
    // The byte above the random numbers' position, from a generator of its own so every other draw is
    // what it would be without it: 0 three times in four, 1 to 255 otherwise.
    std::mt19937 above = generatorOfItsOwn(rng, kAboveRngPositionPlace);
    setByteAboveRngPosition(
        s, cartridge, oneIn(above, kAboveRngPositionSetOneIn) ? static_cast<std::uint8_t>(1 + upTo(above, kByteMost - 1)) : 0);
    for (std::uint8_t& variable : s.switches.variables) {
        variable = byte(rng);
    }
    s.cells = drawParty(rng);
    game::Party& party = s.cells.party;
    battle::BattleStart& start = s.start;
    // What the field leaves the battle besides the party, from a generator of its own so every other draw is
    // what it would be without it: the party's z-level and the byte below the first record, any byte, the
    // saved play time's seconds, and the monsters' byte of the targets being made, any byte.
    takeTheCartridgesTables(start, cartridge);
    std::mt19937 field = generatorOfItsOwn(rng, kFieldLeavingsPlace);
    start.partyZLevel = byte(field);
    start.actorBelowTheRecords = byte(field);
    party.playTimeAtLastSave.seconds = static_cast<std::uint8_t>(upTo(field, kSaveSecondsMost));
    start.targetsMonstersByteAtEntry = byte(field);
    start.topSlotTargetsAtEntry = battle::BattlerSet{BattleSlotMask(byte(field)), BattleSlotMask(byte(field))};
    std::mt19937 past = generatorOfItsOwn(rng, kPastTheRecordsPlace);
    std::array<std::uint8_t, kRecordSize> recordPastTheRecords{};
    for (std::uint8_t& recordByte : recordPastTheRecords) {
        recordByte = byte(past);
    }
    start.pastTheRecords.recordForNoRecord = recordFromBytes(recordPastTheRecords);
    start.pastTheRecords.weaponBelowTheFirst = static_cast<ItemId>(byte(past));
    start.pastTheRecords.maxHpHighByteBelowTheFirst = byte(past);
    start.pastTheRecords.maxMpHighByteBelowTheFirst = byte(past);
    for (std::uint8_t& upperPlaneByte : start.pastTheRecords.upperPlanesOfTheEquipmentRows) {
        upperPlaneByte = byte(past);
    }

    start.background = static_cast<BattleBackgroundId>(rng() % kBackgrounds);
    const bool onTheVeldt = oneIn(rng, 4);
    const bool keepFieldMusic = oneIn(rng, 4);
    start.fieldFlags = battle::FieldBattleFlags::of(/*gauMayAppear=*/false, onTheVeldt, keepFieldMusic);
    std::mt19937 fieldCells = generatorOfItsOwn(rng, kFieldCellsPlace);
    start.byteAfterTheBackground = byte(fieldCells);
    start.fieldFlags.bits = static_cast<std::uint8_t>(start.fieldFlags.bits | (byte(fieldCells) & kFlagsNoProgramReads));
    for (std::uint8_t& afterTheFlags : start.bytesAfterTheFieldFlags) {
        afterTheFlags = byte(fieldCells);
    }
    // The field's equipment effects: any byte, the field's sum of whatever the party wears, which the start ORs
    // every member's into.
    start.fieldEquipmentEffects = FieldEffectSet{.bits = byte(fieldCells)};
    start.gauRecruited = oneIn(rng, 2);
    start.shadowAvailable = oneIn(rng, 2);
    party.config.battleMode = oneIn(rng, 2) ? game::BattleMode::Wait : game::BattleMode::Active;
    party.config.battleSpeed = static_cast<std::uint8_t>(rng() % kSpeedSettings);
    party.config.gaugeShown = oneIn(rng, 2);
    party.config.spellOrder = static_cast<std::uint8_t>(rng() % kSpellOrders);
    {
        const game::Configuration drawn = party.config;
        std::mt19937 settings = generatorOfItsOwn(rng, kConfigurationPlace);
        for (const game::ConfigurationByte which :
             {game::ConfigurationByte::BattleAndMessage, game::ConfigurationByte::MenuAndWallpaper,
              game::ConfigurationByte::SecondControllerSlots, game::ConfigurationByte::ButtonsAB,
              game::ConfigurationByte::ButtonsXY, game::ConfigurationByte::ButtonsLR,
              game::ConfigurationByte::ButtonsStartSelect, game::ConfigurationByte::ControllersColorAndOrder}) {
            game::setByte(party.config, which, byte(settings));
        }
        party.config.battleMode = drawn.battleMode;
        party.config.battleSpeed = drawn.battleSpeed;
        party.config.gaugeShown = drawn.gaugeShown;
        party.config.spellOrder = drawn.spellOrder;
        party.config.messageSpeed = static_cast<std::uint8_t>(settings() % kMessageSpeeds);
        party.config.wallpaper = static_cast<std::uint8_t>(settings() % kWallpapersOffered);
    }
    {
        std::mt19937 colors = generatorOfItsOwn(rng, kColorsPlace);
        if (oneIn(colors, kNewGameColorsOneIn)) {
            party.config.fontColor = game::kNewGameFontColor;
            party.config.windowPalettes = newGameWindowPalettesOf(cartridge);
        } else {
            party.config.fontColor.word = static_cast<std::uint16_t>(colors());
            for (game::WindowPalette& palette : party.config.windowPalettes) {
                for (CartridgeColor& color : palette) {
                    color.word = static_cast<std::uint16_t>(colors());
                }
            }
        }
    }
    // The SwdTechs' names as a new game writes them: the first 48 bytes of the SwdTech names' table
    // (field/init.asm:129-135).
    {
        std::vector<std::uint8_t> names;
        for (std::size_t index = 0; names.size() < kSwdTechNameBytes; ++index) {
            const std::span<const std::uint8_t> name = text.bushidoName(index);
            names.insert(names.end(), name.begin(), name.end());
        }
        for (std::size_t at = 0; at < kSwdTechNameBytes; ++at) {
            party.swdTechNames[at / game::kNameBytes][at % game::kNameBytes] = names[at];
        }
    }
    start.playTimeFrames =
        oneIn(rng, 8) ? byte(rng) : static_cast<std::uint8_t>(1 + upTo(rng, kPlayClockFramesMost - 1));

    // What the start is drawn to reach: the play clock is aimed at a battle type or a preemptive
    // strike half the time, or always where the kind of start asks for one.
    std::optional<Aim> aim;
    int backGuardOneIn = 4;
    int galeHairpinOneIn = 4;
    const auto anyFormation = [&](int formation) {
        const bool randomized = formation + kRandomizedSpread < kFirstColosseumFormation && oneIn(rng, 3);
        start.formation = FormationRef::of(static_cast<FormationId>(formation), randomized);
    };
    switch (static_cast<StartKind>(rng() % kStartKinds)) {
        case StartKind::Colosseum: {
            const auto fighter = static_cast<std::size_t>(rng() % game::kCharacterRecords);
            start.formation = FormationRef::of(static_cast<FormationId>(kFirstColosseumFormation + rng() % 2));
            start.colosseum = battle::ColosseumMatch{.wager = drawItem(rng),
                                                     .prize = drawItem(rng),
                                                     .opponent = static_cast<MonsterId>(byte(rng)),
                                                     .fighter = party.characters[fighter].actor};
            break;
        }
        case StartKind::FinalBattle:
            start.formation = FormationRef::of(kFinalBattleFormations[0]);
            drawTheFinalBattlesLine(rng, start);
            break;
        case StartKind::ScriptedSetup:
            anyFormation(pick(rng, setupFormations()));
            break;
        case StartKind::GausReturn:
            start.formation = FormationRef::of(static_cast<FormationId>(pick(rng, formationsGauMayFollow())));
            start.fieldFlags.bits =
                static_cast<std::uint8_t>(start.fieldFlags.bits | battle::FieldBattleFlags::kGauMayAppearBit);
            start.gauRecruited = false;
            seatStanding(rng, party, 1 + static_cast<int>(rng() % 3));
            break;
        case StartKind::ConditionalBattle: {
            const int row = static_cast<int>(rng() % kConditionalBattles);
            s.switches.set(game::kConditionalBattleSwitches + row);
            start.formation = getConditionalBattle(static_cast<std::size_t>(row)).trigger;
            break;
        }
        case StartKind::PermanentMorph: {
            anyFormation(static_cast<int>(rng() % kFirstColosseumFormation));
            seatStanding(rng, party, 1 + static_cast<int>(rng() % battle::kPartySlots));
            s.switches.set(game::kPermanentMorphSwitch);
            s.switches.set(game::kMorphAvailableSwitch);
            s.switches.clear(game::kMagicOnlySwitch);
            const std::vector<std::size_t> members = playing(party);
            game::CharacterRecord& morpher = party.characters[members[rng() % members.size()]];
            morpher.commands[rng() % morpher.commands.size()] = BattleCommandId::MORPH;
            morpher.status.clear(StatusId::MAGITEK);
            break;
        }
        case StartKind::SideAttack:
            anyFormation(pick(rng, formationsWithASideAttack()));
            seatStanding(rng, party, 3 + static_cast<int>(rng() % 2));
            aim = Aim::Side;
            galeHairpinOneIn = 2;
            break;
        case StartKind::PincerAttack:
            anyFormation(pick(rng, formationsWithAPincer()));
            aim = Aim::Pincer;
            backGuardOneIn = 0;
            break;
        case StartKind::BackAttack:
            anyFormation(pick(rng, formationsWithABackAttack()));
            aim = Aim::Back;
            backGuardOneIn = 0;
            break;
        case StartKind::BackGuardWithNothingElse:
            start.formation = FormationRef::of(static_cast<FormationId>(pick(rng, formationsOfOnlyAPincerOrABackAttack())));
            seatStanding(rng, party, 1 + static_cast<int>(rng() % battle::kPartySlots));
            backGuardOneIn = 1;
            break;
        case StartKind::FewerThanThreeWithOnlyASideAttack:
            start.formation = FormationRef::of(static_cast<FormationId>(pick(rng, formationsOfOnlyASideAttack())));
            seatStanding(rng, party, 1 + static_cast<int>(rng() % 2));
            break;
        case StartKind::AnyFormation:
            anyFormation(static_cast<int>(rng() % kFirstColosseumFormation));
            if (oneIn(rng, 8)) {
                start.fieldFlags.bits =
                    static_cast<std::uint8_t>(start.fieldFlags.bits | battle::FieldBattleFlags::kGauMayAppearBit);
            }
            break;
    }

    // A Back Guard or a Gale Hairpin on someone playing.
    const std::vector<std::size_t> members = playing(party);
    if (!members.empty()) {
        if (backGuardOneIn != 0 && oneIn(rng, static_cast<unsigned>(backGuardOneIn))) {
            party.characters[members[rng() % members.size()]].relic1 = ItemId::BACK_GUARD;
        }
        if (oneIn(rng, static_cast<unsigned>(galeHairpinOneIn))) {
            party.characters[members[rng() % members.size()]].relic2 = ItemId::GALE_HAIRPIN;
        }
    }
    giveTheCastRecords(s);

    // The play clock aimed: the first frames whose start the port makes the battle type or strike.
    if (!aim && oneIn(rng, 2)) {
        aim = static_cast<Aim>(rng() % kAims);
    }
    if (aim) {
        for (int frames = 1; frames <= kPlayClockFramesMost; ++frames) {
            StartScenario tried = s;
            tried.start.playTimeFrames = static_cast<std::uint8_t>(frames);
            if (aimed(portStart(tried, text, sprites), *aim)) {
                start.playTimeFrames = static_cast<std::uint8_t>(frames);
                break;
            }
        }
    }
    return s;
}

std::string describe(const StartScenario& scenario) {
    const battle::BattleStart& start = scenario.start;
    const game::Party& party = scenario.cells.party;
    std::string line = "formation " + std::to_string(static_cast<int>(start.formation.formationId()));
    if (start.formation.randomizePlus3()) {
        line += " (one of four)";
    }
    line += ", party " + std::to_string(party.currentParty) + " [";
    bool first = true;
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        if (party.membership[r].party == party.currentParty) {
            line += (first ? "" : " ") + std::to_string(r) + ":" + std::to_string(static_cast<int>(party.characters[r].actor)) +
                    "@" + std::to_string(party.membership[r].slot);
            first = false;
        }
    }
    line += "], play clock " + std::to_string(start.playTimeFrames);
    if (start.colosseum) {
        line += ", colosseum fighter " + std::to_string(static_cast<int>(start.colosseum->fighter)) + " against " +
                std::to_string(static_cast<int>(start.colosseum->opponent));
    }
    if (!start.finalBattleOrder.empty()) {
        line += ", final battle line of " + std::to_string(start.finalBattleOrder.size());
    }
    if (start.fieldFlags.gauMayAppear()) {
        line += ", Gau may appear";
    }
    return line;
}

std::span<const std::string_view> startReachRows() { return kReachRows; }

std::vector<std::string_view> startReached(const StartScenario& scenario, const battle::BattleState& port,
                                           const BattleCells& cartridge) {
    std::vector<std::string_view> reached;
    const auto reach = [&](std::size_t row) { reached.push_back(kReachRows[row]); };
    const std::uint8_t type = at(cartridge, kBattleType);
    if (type == kBattleTypeFront) reach(0);
    if (type == kBattleTypeBack) reach(1);
    if (type == kBattleTypePincer) reach(2);
    if (type == kBattleTypeSide) reach(3);
    if ((at(cartridge, kBattleFlags0) & kPreemptiveBit) != 0) reach(4);
    if (scenario.start.colosseum) reach(5);
    if (port.finalBattleChain) reach(6);
    const bool setupOn = (at(cartridge, kSetupFlags) & kSetupOn) != 0;
    const bool gauReturns = setupOn && at(cartridge, kSetupIndex) == static_cast<std::uint8_t>(CharAiId::GAU_VELDT);
    if (setupOn && !gauReturns) reach(7);
    if (gauReturns) reach(8);
    if (!port.colosseum) {
        for (int position = 0; position < battle::kPartySlots; ++position) {
            if (!port.at(battle::BattlerSlot::character(position)).actor) {
                reach(9);
                break;
            }
        }
    }
    for (int position = 0; position < battle::kPartySlots; ++position) {
        if (port.at(battle::BattlerSlot::character(position)).status.has(StatusId::MORPH)) {
            reach(10);
            break;
        }
    }
    if (scenario.start.formation.randomizePlus3()) reach(11);
    if (port.startingFormation != scenario.start.formation.formationId() && !scenario.start.formation.randomizePlus3()) {
        reach(12);
    }

    // ChooseBattleType's branches (:7556-7578), over the types the formation fought allows.
    std::uint8_t possible = getFormationAux(port.formation).possibleBattleTypes();
    if (port.partyRelicEffects2.has(RelicEffect2::PREVENT_BACK_PINCER)) {
        if ((possible & kAllButPincer) != 0) {
            possible = static_cast<std::uint8_t>(possible & kAllButPincer);
            reach(15);
        } else {
            reach(16);
        }
        if ((possible & kAllButBack) != 0) {
            possible = static_cast<std::uint8_t>(possible & kAllButBack);
            reach(17);
        } else {
            reach(18);
        }
    }
    if (port.allyCount < kAlliesForSideAttack) {
        reach((possible & kAllButSide) != 0 ? 13 : 14);
    }
    // InitBattleType_00/_03 (:7621-7641): the Gale Hairpin doubles the chance in a front or side
    // attack the menus and the formation leave open to a preemptive strike; with the menus shut there
    // is no draw.
    const FormationAux& aux = getFormationAux(port.formation);
    if ((type == kBattleTypeFront || type == kBattleTypeSide) && !aux.preemptiveDisabled()) {
        if (port.menusDisabled) {
            reach(21);
        } else if (port.partyRelicEffects2.has(RelicEffect2::RAISE_PREEMPTIVE_RATE)) {
            reach(type == kBattleTypeFront ? 19 : 20);
        }
    }
    const std::set<int> pastTheList = placesPastTheList(port);
    if (!pastTheList.empty()) reach(22);
    if (pastTheList.contains(kFieldFlagsPlace)) reach(23);
    return reached;
}

}  // namespace ostinato::trace
