// The battle sweep's draws, aimed and plain, and the reach table's rows.

#include "scenarios/battle/battle_draw.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "battle/attack.h"
#include "battle/automatic_actions.h"
#include "battle/battle_inventory.h"
#include "battle/battle_requests.h"
#include "battle/battle_script.h"
#include "battle/battle_start.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/commands.h"
#include "battle/leveling.h"
#include "battle/party_looks.h"
#include "battle/past_a_table.h"
#include "battle/past_the_records.h"
#include "battle/record_index.h"
#include "data/attack_animations.h"
#include "data/attack_properties.h"
#include "data/battle_commands.h"
#include "data/battle_gfx_tables.h"
#include "data/battle_tables.h"
#include "data/char_ai.h"
#include "data/esper_properties.h"
#include "data/formations.h"
#include "game/battle_switches.h"
#include "game/character_record.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/formation_ref.h"
#include "ostinato/game_limits.h"
#include "ostinato/item_id.h"
#include "ostinato/monster_id.h"
#include "ostinato/status_id.h"
#include "ostinato/status_set.h"

#include "cartridge/cells/status/effects.h"
#include "cartridge/course.h"
#include "cartridge/frame/interrupt_frame.h"
#include "scenarios/battle/start.h"
#include "scenarios/battle/start_draw.h"
#include "scenarios/common/draws.h"

namespace ostinato::trace {

using namespace detail;

namespace {

// A member's HP cut to at most this, one time in two, so the monsters can end a battle.
constexpr int kPartyHpMost = 300;
// A monster's HP cut to at most this.
constexpr int kMonsterHpMost = 400;
// A monster's HP cut to at most this in a battle aimed at a win: Gau's and Shadow's.
constexpr int kAimedWinMonsterHpMost = 100;
// One record in this many of the party played becomes Umaro, while no record holds him.
constexpr unsigned kUmaroOneIn = 6;
// One battle in this many holds the run buttons, from a frame up to this one.
constexpr unsigned kRunOneIn = 8;
constexpr std::uint64_t kRunFromMost = 600;
constexpr std::size_t kDances = 8;
constexpr std::size_t kRages = 256;
// Every drawn battle's story countdown runs out by kCountdownLatest, so a battle it ends plays its end out
// before the frame cap: a model is drawn with a countdown of its own one battle in eight, running out on a
// frame up to kCountdownLatest, and a model with none is given one running out on a frame from kCountdownFrom
// to kCountdownLatest.
constexpr std::uint64_t kCountdownFrom = 8'000;
// The drawn battle switches hold the field's countdown run out ($1DD1 bit 5) half the time, which ends a
// battle at its first end check; all but one battle in this many has it cleared.
constexpr unsigned kCountdownAlreadyOutOneIn = 8;
// drawBattle() aims one battle in this many at each of kSweepAims.
constexpr unsigned kAimOneIn = 10;
constexpr std::array<BattleAim, 4> kSweepAims{BattleAim::Dancing, BattleAim::GauTurnsUp, BattleAim::ShadowWalksOff,
                                              BattleAim::FinalStageScrolledOn};
// The spell a battle aimed at Terra's event teaches her and gives her the MP for.
constexpr AttackId kTerrasSpell = AttackId::FIRE;
// A battle aimed at a level up through a bonus past its table sets its record back to this level, with the most
// experience a record holds, so the win levels it up.
constexpr std::uint8_t kFirstLevel = 1;
// A battle aimed at a morph timer's Revert: the meter is this speed times 1 to kMorphUpdatesMost time
// updates, from a supply of kMorphSupply (MorphLaid).
constexpr std::uint16_t kMorphSpeed = 0x0100;
constexpr std::uint16_t kMorphUpdatesMost = 16;
constexpr std::uint8_t kMorphSupply = 200;
// The sum a gauge's word passes as it fills (battle::AtbGauge::fill()): a gauge this less its rate fills at the
// next time update that fills it.
constexpr std::uint32_t kGaugeFillsPast = 0x10000;
// A battle aimed at the first member's sheet under Morph: the meter is the same speed times 1 to
// kLongMorphUpdatesMost time updates, the most a meter holds at that speed, so that an action can end, and
// tell the presentation of the morph, before it runs out.
constexpr std::uint16_t kLongMorphUpdatesMost = 255;
// A battle aimed at a Morph carried into a later stage of the final battle: the fullest meter, run down by the
// least speed, lasts 65,535 time updates, longer than any battle the frame cap lets run.
constexpr std::uint16_t kCarriedMorphMeter = 0xFFFF;
constexpr std::uint16_t kCarriedMorphSpeed = 1;
// The spell a battle aimed at the imp's sheet teaches the first member and gives them the MP for: cast on an
// imp it cures them, and an imp can cast it.
constexpr AttackId kTheImpSpell = AttackId::IMP;

// The part a seated member who is not Umaro and not in the colosseum takes. A Berserk or Muddled member
// holds Rage among their commands one time in three, and a Muddled one Dance one time in three more, so
// the battle's own choosers start a rage or a dance for them (ConfusedCmdTbl, BerserkCmdTbl).
enum class MemberPart : std::uint8_t { Berserk, Muddled, Waiting };
constexpr unsigned kMemberParts = 3;
constexpr unsigned kRageOrDanceOneIn = 3;
// One battle in this many with a Muddled member gives that member Tools and the party a Chain Saw, drawn
// from a generator of its own place.
constexpr unsigned kChainSawOneIn = 2;
constexpr std::uint32_t kChainSawPlace = 2;

constexpr std::array<std::string_view, 57> kReachRows{{
    "a Berserk member",
    "a Muddled member",
    "a dancing member",
    "a raging member",
    "Umaro",
    "a member whose menu is never answered",
    "the colosseum",
    "won",
    "a win with the fanfare off",
    "lost",
    "fled",
    "a final stage scrolled on",
    "Gau turned up",
    "Shadow walked off",
    "a story countdown ran out",
    "an ending a battle event or the story chose",
    "a Chain Saw's roll past the table",
    "the top action slot held by a script's dialog",
    "the top action slot held by a script's effect",
    "a morph timer's Revert",
    "an escape the battle's job made",
    "an escape a member set off",
    "a seat no record holds, refreshed through a record",
    "a seat no record holds, refreshed through the inventory's item ids",
    "a seat no record holds, refreshed through the record below the first",
    "a seat no record holds, taken from the party",
    "the random pick letting the formation change through",
    "the random pick letting the spell with no caster through",
    "the random pick letting the AI's effect through",
    "the random pick dropping a row past the menu's commands",
    "the random pick skipping a removed row",
    "a formation change a script's step ran",
    "a fallen slot a formation change emptied, dropping from past the item table",
    "the first member's Clear look taken at the opening",
    "the first member's sheet Esper Terra's and back",
    "the first member's sheet the imp's and back",
    "a second member's Clear look waiting on the first's fade",
    "a first seat no record holds, under Morph",
    "a later stage's empty slot with the first slot seated",
    "a win with a seat no record holds",
    "a dance changing the background shown",
    "a dance on a background the table keeps",
    "a final stage scrolled on after a dance changed the battle's background",
    "a dance with the background shown past the table",
    "R. Polarity walking a party member to the other row",
    "a later stage's empty slot refreshed with the weapon a carried Morph's sheet left past the records",
    "a run roll leaving its byte below the records",
    "a damage-over-time action leaving its slot below the records",
    "a menu opening leaving its page below the records",
    "a look's load leaving the data bank below the records",
    "a look's load and a menu opening on one frame, the opening's byte standing",
    "a level up's bonus past its table taken",
    "a command past its table taken",
    "a battle handed to the cartridge that returned through the dispatch",
    "a battle handed to the cartridge that ran the loop nested",
    "a battle handed to the cartridge that stalled through a BRK",
    "a battle handed to the cartridge that stalled at the interrupt's trampolines",
}};

// Two courses of a battle handed to the cartridge that no drawn battle reaches, and so no rows of the table, each
// reached by a command written at the dispatch over the second battle's start alone, named where a battle reaches it.
// The landing of command $78 there stalls with its stack outside work RAM; that battle's party, in Magitek armor, picks
// no command at random. The landing of command $6A falls into the battle loop at the loop's own depth and runs on
// without the dispatch's return; no random pick lets $6A through, the confused test masking every member's rows and
// the berserk test a Berserk member's (RandCharAction battle_main.asm:689-703).
constexpr std::string_view kStalledWithItsStackOutsideWorkRamCourse =
    "a battle handed to the cartridge that stalled with its stack outside work RAM";
constexpr std::string_view kRanOnWithoutTheDispatchsReturnCourse =
    "a battle handed to the cartridge that ran on without the dispatch's return";

enum ReachRow : std::size_t {
    kBerserkRow,
    kMuddledRow,
    kDancingRow,
    kRagingRow,
    kUmaroRow,
    kWaitingRow,
    kColosseumRow,
    kWonRow,
    kFanfareOffWinRow,
    kLostRow,
    kFledRow,
    kFinalStageRow,
    kGauRow,
    kShadowRow,
    kCountdownRow,
    kOtherEndingRow,
    kChainSawPastTheTableRow,
    kTopSlotDialogRow,
    kTopSlotEffectRow,
    kMorphTimerRevertRow,
    kEscapeJobRow,
    kEscapeMemberRow,
    kSeatThroughARecordRow,
    kSeatThroughInventoryItemIdsRow,
    kSeatThroughTheRecordBelowTheFirstRow,
    kSeatTakenFromThePartyRow,
    kPickLetsTheFormationChangeThroughRow,
    kPickLetsTheSpellWithNoCasterThroughRow,
    kPickLetsTheAiEffectThroughRow,
    kPickDropsARowPastTheMenusRow,
    kPickSkipsARemovedRow,
    kScriptFormationChangeRow,
    kDropPastTheTableRow,
    kFirstMembersClearAtTheOpeningRow,
    kFirstMembersSheetEsperTerrasAndBackRow,
    kFirstMembersSheetTheImpsAndBackRow,
    kSecondMembersClearWaitsRow,
    kNoRecordFirstSeatUnderMorphRow,
    kLaterStageEmptySlotWithTheFirstSeatedRow,
    kWinWithASeatNoRecordHoldsRow,
    kDanceChangingTheBackgroundShownRow,
    kDanceOnAKeptBackgroundRow,
    kFinalStageAfterADanceRow,
    kDanceWithTheBackgroundShownPastTheTableRow,
    kRPolarityWalksAPartyMemberRow,
    kLaterStageCarriedMorphRow,
    kRunRollBelowTheRecordsRow,
    kDamageOverTimeBelowTheRecordsRow,
    kMenuOpeningBelowTheRecordsRow,
    kLookLoadBelowTheRecordsRow,
    kLookLoadAndMenuOpeningOnOneFrameRow,
    // A jump past each table (PastATable's order), then how the battle the cartridge's battle program took over went
    // on from it.
    kLevelUpBonusPastTheTableRow,
    kCommandPastTheTableRow,
    kReturnedThroughTheDispatchRow,
    kRanTheLoopNestedRow,
    kStalledThroughABreakRow,
    kStalledAtTheTrampolinesRow,
};

// The battle's own commands the random pick can let through, each with its row.
constexpr std::array<std::pair<BattleCommandId, ReachRow>, 3> kOwnCommandsThePickLetsThrough{{
    {battle::kFormationChangeCommand, kPickLetsTheFormationChangeThroughRow},
    {battle::kSpellWithoutCasterCommand, kPickLetsTheSpellWithNoCasterThroughRow},
    {battle::kAiEffectCommand, kPickLetsTheAiEffectThroughRow},
}};

// Bytes past the menu's commands a pick aim writes into its record's rows: one the confused test drops (bit 2 of
// BerserkCmdTbl's first byte, $41), and two with bit 7, which the pick skips before either test: $85, whose bit in the
// bytes past the tables is clear, and $84, whose bit is set ($1D bit 4, RandCmdIDTbl's ninth byte), so only the skip
// keeps it out.
constexpr auto kDroppedByTheConfusedTest = static_cast<BattleCommandId>(0x22);
constexpr auto kRemovedRow = static_cast<BattleCommandId>(0x85);
constexpr auto kRemovedRowThePastBytesWouldLetThrough = static_cast<BattleCommandId>(0x84);

// The seat rows by the kind of place a seat's record index names (battle::RefreshRecordPlace's alternatives, in
// their order).
constexpr std::array<ReachRow, 3> kSeatRowsByPlace{kSeatThroughARecordRow, kSeatThroughInventoryItemIdsRow,
                                                   kSeatThroughTheRecordBelowTheFirstRow};
// The actor byte of a record that holds no one, as the first fight's record 2 holds it.
constexpr auto kNoActor = static_cast<CharacterPropId>(0xFF);


// The word the party's escape stores in its action slot: the escape's command, and the escape job's
// offset or a party slot's as its attack (CreateImmediateAction :12885-12886).
constexpr std::uint8_t kPartyEscapeCommand = static_cast<std::uint8_t>(battle::kPartyEscapeCommand);
constexpr std::uint8_t kPartySlotOffsetsEnd = battle::kPartySlots * 2;

// The action holding the top action slot at a loop step, if any: the slot's targets, compared at every
// step, are what a Jump's ready stance reads.
const battle::Action* topSlotHolder(const battle::BattleState& state) {
    const std::optional<battle::ActionPlace>& holder = state.topActionSlot.holder;
    if (!holder) {
        return nullptr;
    }
    const std::deque<battle::Action>& list =
        holder->list == battle::ActionList::Immediate      ? state.immediateActions
        : holder->list == battle::ActionList::Counterattack ? state.at(*holder->battler).counterActions
                                                             : state.at(*holder->battler).actions;
    return holder->position < list.size() ? &list[holder->position] : nullptr;
}

constexpr std::string_view kTerrasEventName = "Terra's Magic and her event";

bool holds(const game::Party& party, CharacterPropId actor) {
    return std::any_of(party.characters.begin(), party.characters.end(),
                       [actor](const game::CharacterRecord& record) { return record.actor == actor; });
}

bool played(const game::Party& party, std::size_t record) {
    return party.membership[record].party == party.currentParty;
}

std::size_t recordsPlayed(const game::Party& party) {
    std::size_t count = 0;
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        count += played(party, r) ? 1 : 0;
    }
    return count;
}

std::optional<std::size_t> firstPlayed(const game::Party& party) {
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        if (played(party, r)) {
            return r;
        }
    }
    return std::nullopt;
}

// The record holding `actor`, in the party played and standing: the record already there, or the record
// holding them swapped into the first record played's place in the party (that record leaving it), or,
// when no record holds them, the first record played made them. Nothing when no record is played. Each
// actor stays in one record, so a scripted setup still finds its cast.
std::optional<std::size_t> bringIntoTheParty(game::Party& party, CharacterPropId actor) {
    const std::optional<std::size_t> first = firstPlayed(party);
    if (!first) {
        return std::nullopt;
    }
    std::size_t record = *first;
    const auto held = std::find_if(party.characters.begin(), party.characters.end(),
                                   [actor](const game::CharacterRecord& r) { return r.actor == actor; });
    if (held == party.characters.end()) {
        party.characters[record].actor = actor;
    } else {
        record = static_cast<std::size_t>(held - party.characters.begin());
        if (!played(party, record)) {
            std::swap(party.membership[record], party.membership[*first]);
        }
    }
    game::CharacterRecord& standing = party.characters[record];
    standing.status = standing.status.without(battle::kFallen);
    standing.maxHp = std::max<std::uint16_t>(standing.maxHp, 1);
    standing.hp = std::max<std::uint16_t>(standing.hp, 1);
    return record;
}

// `caster`, one of the characters who learn spells, given Magic, `spell` and the MP to cast it.
void giveASpell(game::Party& party, game::CharacterRecord& caster, AttackId spell, std::mt19937& rng) {
    if (std::find(caster.commands.begin(), caster.commands.end(), BattleCommandId::MAGIC) == caster.commands.end()) {
        caster.commands[rng() % caster.commands.size()] = BattleCommandId::MAGIC;
    }
    caster.status.clear(StatusId::MAGITEK);
    party.spells[static_cast<std::size_t>(caster.actor)].progress[static_cast<std::size_t>(spell)] =
        game::SpellProgress::kSpellLearned;
    const std::uint16_t cost = getAttackProperties(spell).mpCost;
    caster.mp = std::max(caster.mp, cost);
    caster.maxMp = std::max(caster.maxMp, caster.mp);
}

// Terra given Magic and a spell she can pay for.
void giveTerraHerSpell(game::Party& party, game::CharacterRecord& terra, std::mt19937& rng) {
    giveASpell(party, terra, kTerrasSpell, rng);
}

bool learnsSpells(CharacterPropId actor) { return static_cast<std::size_t>(actor) < game::kSpellLearners; }

// The first record of `parts` taking the Muddled part, other than `aimed`, given Tools in a slot holding
// neither Rage nor Dance (a slot drawn from `rng`), and the party a Chain Saw as the only tool it owns: the
// other tools taken out of the inventory, and the Chain Saw put in its first empty slot, or in place of a
// drawn slot's item when none is empty. Nothing when no such record holds such a slot.
void giveAMuddledMemberTheChainSaw(game::Party& party, const std::array<MemberPart, game::kCharacterRecords>& parts,
                                   std::optional<std::size_t> aimed, std::mt19937& rng) {
    for (std::size_t r = 0; r < parts.size(); ++r) {
        if (parts[r] != MemberPart::Muddled || r == aimed) {
            continue;
        }
        game::CharacterRecord& record = party.characters[r];
        std::vector<std::size_t> free;
        for (std::size_t slot = 0; slot < record.commands.size(); ++slot) {
            if (record.commands[slot] != BattleCommandId::RAGE && record.commands[slot] != BattleCommandId::DANCE) {
                free.push_back(slot);
            }
        }
        if (free.empty()) {
            continue;
        }
        if (std::find(record.commands.begin(), record.commands.end(), BattleCommandId::TOOLS) == record.commands.end()) {
            record.commands[free[rng() % free.size()]] = BattleCommandId::TOOLS;
        }
        // The Chain Saw the only tool the party owns, so Tools works it.
        for (game::InventorySlot& slot : party.inventory) {
            if (battle::ToolSet::isTool(slot.item) && slot.item != ItemId::CHAIN_SAW) {
                slot = game::InventorySlot{.item = ItemId::EMPTY, .quantity = 0};
            }
        }
        const auto owned = std::find_if(party.inventory.begin(), party.inventory.end(), [](const game::InventorySlot& slot) {
            return slot.item == ItemId::CHAIN_SAW;
        });
        if (owned == party.inventory.end()) {
            const auto empty = std::find_if(party.inventory.begin(), party.inventory.end(), [](const game::InventorySlot& slot) {
                return slot.item == ItemId::EMPTY;
            });
            game::InventorySlot& slot = empty != party.inventory.end() ? *empty : party.inventory[rng() % party.inventory.size()];
            slot = game::InventorySlot{.item = ItemId::CHAIN_SAW, .quantity = 1};
        }
        return;
    }
}

// The kind of place a cast slot's character is refreshed through when no record holds them: the place the
// record index its graphics byte gives names (battle::RefreshRecordPlace's alternative), or the record below the
// first for no graphics byte.
std::size_t placeKindOf(const CharAiSlot& cast) {
    const battle::RecordIndex index = cast.graphics.usesCharacterDefault()
                                          ? battle::RecordIndex::none()
                                          : battle::RecordIndex::ofSetupGraphics(cast.graphics.id());
    return index.refreshRecordPlace().index();
}

// A field formation whose scripted setup seats `actor`.
struct CastSeat {
    FormationId formation;
    CharacterPropId actor;
};

// Every field formation and cast character of a scripted setup that `wanted` takes, asked with the party slot
// the setup seats the character in and the cast slot itself.
template <typename Wanted>
std::vector<CastSeat> castSeatsWhere(Wanted wanted) {
    std::vector<CastSeat> seats;
    for (const int id : fieldFormationsWithAScriptedSetup()) {
        const auto formation = static_cast<FormationId>(id);
        const auto& slots = charAiSetup(static_cast<CharAiId>(getFormationAux(formation).characterAiIndex())).slots;
        for (std::size_t slot = 0; slot < slots.size(); ++slot) {
            const CharAiSlot& cast = slots[slot];
            if (!cast.isEmpty() && wanted(slot, cast)) {
                seats.push_back(CastSeat{.formation = formation, .actor = cast.character.characterProperties()});
            }
        }
    }
    return seats;
}

// Every field formation and cast character whose seat, with no record, is refreshed through a place of `kind`; or,
// for `shadow`, whose cast character is Shadow.
std::vector<CastSeat> castSeats(std::optional<std::size_t> kind, bool shadow) {
    return castSeatsWhere([&](std::size_t, const CharAiSlot& cast) {
        return (shadow && cast.character.characterProperties() == CharacterPropId::SHADOW) ||
               (kind && placeKindOf(cast) == *kind);
    });
}

// Every field formation and cast character a scripted setup seats, and the ones it seats in the first party slot.
std::vector<CastSeat> everyCastSeat() {
    return castSeatsWhere([](std::size_t, const CharAiSlot&) { return true; });
}
std::vector<CastSeat> castSeatsInTheFirstSlot() {
    return castSeatsWhere([](std::size_t slot, const CharAiSlot&) { return slot == 0; });
}

// The seats of `seats` whose formation has a present monster other than the event monster (MonsterId::EVENT), so a
// battle there can be won. The event monster's script ends its battle: drawn battles at formation 390, where it
// stands alone, ended by that script or by the story countdown, never in a win.
std::vector<CastSeat> seatsWithAMonsterToDefeat(std::vector<CastSeat> seats) {
    std::erase_if(seats, [](const CastSeat& seat) {
        const Formation& formation = getFormation(seat.formation);
        for (std::size_t slot = 0; slot < formation.monsterIdLow.size(); ++slot) {
            if (formation.isPresent(slot) && !formation.slotEmpty(slot) && formation.monsterId(slot) != MonsterId::EVENT) {
                return false;
            }
        }
        return true;
    });
    return seats;
}

// The kind of place an aim at a seat no record holds is for, and whether it is Shadow's.
std::optional<std::size_t> seatPlaceKind(BattleAim aim) {
    switch (aim) {
        case BattleAim::SeatThroughARecord: return 0;
        case BattleAim::SeatThroughInventoryItemIds: return 1;
        case BattleAim::SeatThroughTheRecordBelowTheFirst: return 2;
        default: return std::nullopt;
    }
}

// The start made one of `seats`' formations, drawn, with no colosseum, no final battle and the Gau-may-appear bit
// clear (with it set the Veldt's setup is the one in force, not the formation's: InitBattle :7786-7792), and the
// record the start's drawing gave its cast character emptied, so the setup seats them with no record. A record of
// the party played holding them leaves the party played first, as a removal from the party leaves it
// (battle::removeFromTheParty()), unless it is the only record played: false then, a try spent, so the start keeps
// a party.
bool seatWithNoRecord(StartScenario& start, const std::vector<CastSeat>& seats, std::mt19937& rng) {
    if (seats.empty()) {
        return false;
    }
    const CastSeat& seat = seats[rng() % seats.size()];
    start.start.formation = FormationRef::of(seat.formation);
    start.start.colosseum.reset();
    start.start.finalBattleOrder.clear();
    start.start.fieldFlags.clearGauMayAppear();
    giveTheCastRecords(start);
    game::Party& party = start.cells.party;
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        if (party.characters[r].actor != seat.actor) {
            continue;
        }
        if (played(party, r)) {
            if (recordsPlayed(party) == 1) {
                return false;
            }
            battle::removeFromTheParty(party, battle::RecordIndex::ofRecord(r));
        }
        party.characters[r].actor = kNoActor;
    }
    return true;
}

// The start made one of `formations`, drawn, with no colosseum and no final battle. False when there is none.
bool startAtAScriptedChange(StartScenario& start, const std::vector<int>& formations, std::mt19937& rng) {
    if (formations.empty()) {
        return false;
    }
    start.start.formation = FormationRef::of(static_cast<FormationId>(formations[rng() % formations.size()]));
    start.start.colosseum.reset();
    start.start.finalBattleOrder.clear();
    giveTheCastRecords(start);
    return true;
}

// The start made the final battle's first stage, with no colosseum, its line drawn as a start of that kind draws it.
void startAtTheFinalBattle(StartScenario& start, std::mt19937& rng) {
    start.start.formation = FormationRef::of(kFinalBattleFormations[0]);
    start.start.colosseum.reset();
    drawTheFinalBattlesLine(rng, start.start);
    giveTheCastRecords(start);
}

// The start made the final battle's first stage, with no colosseum, its line `lineRecords` records long.
void startAtTheFinalBattle(StartScenario& start, std::mt19937& rng, std::size_t lineRecords) {
    start.start.formation = FormationRef::of(kFinalBattleFormations[0]);
    start.start.colosseum.reset();
    drawTheFinalBattlesLine(rng, start.start, lineRecords);
    giveTheCastRecords(start);
}

// `record` standing at its full HP, as bringIntoTheParty() makes a record: none of the fallen statuses, its maximum HP
// at least 1 and its HP the maximum.
void standAtFullHp(game::CharacterRecord& record) {
    record.status = record.status.without(battle::kFallen);
    record.maxHp = std::max<std::uint16_t>(record.maxHp, 1);
    record.hp = record.maxHp;
}

// `record` made fit to dance through the final battle's stages: standing at its full HP (standAtFullHp()); out of
// Magitek armor and no zombie, the two record statuses that take the choice of a command away (Magitek turns the
// menu's rows to Magitek and Magic, and the chooser picks a Magitek beam; a zombie's HP is zeroed at every check);
// Dance among its commands and no Rage; and the party knowing a dance other than the one that matches `background`,
// the start's, so the first dance is not danced in place.
void makeFitToDance(game::Party& party, std::size_t record, BattleBackgroundId background, std::mt19937& rng) {
    game::CharacterRecord& dancer = party.characters[record];
    standAtFullHp(dancer);
    dancer.status.clear(StatusId::MAGITEK);
    if (std::find(dancer.commands.begin(), dancer.commands.end(), BattleCommandId::DANCE) == dancer.commands.end()) {
        dancer.commands[rng() % dancer.commands.size()] = BattleCommandId::DANCE;
    }
    std::replace(dancer.commands.begin(), dancer.commands.end(), BattleCommandId::RAGE, BattleCommandId::FIGHT);
    const auto matching = static_cast<std::size_t>(backgroundDance(background));
    std::bitset<kDances> others = party.dancesKnown;
    others.reset(matching);
    if (others.none()) {
        party.dancesKnown.set((matching + 1 + rng() % (kDances - 1)) % kDances);
    }
}

// The four command rows a random-pick aim writes into its record; nothing for another aim.
std::optional<std::array<BattleCommandId, 4>> pickRows(BattleAim aim) {
    switch (aim) {
        case BattleAim::PickLetsTheFormationChangeThrough: return rowsOf(battle::kFormationChangeCommand);
        case BattleAim::PickLetsTheSpellWithNoCasterThrough: return rowsOf(battle::kSpellWithoutCasterCommand);
        case BattleAim::PickLetsTheAiEffectThrough: return rowsOf(battle::kAiEffectCommand);
        case BattleAim::PickDropsARowPastTheMenusCommands:
            return everyRow(kDroppedByTheConfusedTest, kDroppedByTheConfusedTest);
        case BattleAim::PickSkipsARemovedRow: return everyRow(kRemovedRowThePastBytesWouldLetThrough, kRemovedRow);
        default: return std::nullopt;
    }
}

// One battle drawn whole from `rng`, given what `aim` needs.
// A morph laid on the member in party slot `position`, its meter `counter`, already told to the graphics program so
// the slot's next look refresh loads the morph's sheet, with the member's gauge one time update short of full so
// that update opens the member's menu. Lays nothing and answers false when no record holds the seat.
bool layAToldMorphWithItsGaugeAboutToFill(BattleScenario& scenario, const battle::BattleState& started, int position,
                                          std::uint16_t counter) {
    const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
    if (!started.at(slot).actor) {
        return false;
    }
    scenario.firstStep.morph =
        MorphLaid{.member = slot, .counter = counter, .speed = kMorphSpeed, .toldToThePresentation = true};
    scenario.firstStep.gauge =
        GaugeLaid{.member = slot, .counter = static_cast<std::uint16_t>(kGaugeFillsPast - started.at(slot).atbRate)};
    return true;
}

// The party slots a look's load and a menu opening on one frame is laid on, in order: the second, whose look the
// first step's refresh takes, and the third, whose look the second step's takes, for a battle whose first time update
// comes at the second step.
constexpr int kLoadAndOpeningFirstSlot = 1;
constexpr int kLoadAndOpeningSecondSlot = 2;

// How the cartridge's battle program went on from its first jump past a table, by the courses' names (the reach
// table's rows, and the two courses that are none of them): the dispatch returned through; a loop frame
// wait reached below the loop's own, where the jump's step waited; one reached at the loop's own depth before any
// return through the dispatch; and a stall at the engine's guard after a BRK or a COP, or by rule at a loop frame wait
// the console's next interrupt crashes at or whose stack lies outside work RAM.
std::vector<std::string_view> handedCourseRows(const WholeBattleResult& cartridge) {
    std::vector<std::string_view> rows;
    if (cartridge.jumpsPastATable.empty()) {
        return rows;
    }
    const std::size_t jumpStep = cartridge.jumpsPastATable.front().step;
    if (jumpStep >= cartridge.steps.size()) {
        return rows;
    }
    const std::uint16_t loopsOwn = cartridge.calls[cartridge.steps[jumpStep].firstCall].stackPointer;
    if (cartridge.dispatchReturnedAfterSteps) {
        rows.push_back(kReachRows[kReturnedThroughTheDispatchRow]);
    }
    bool nested = false;
    bool ranOn = false;
    for (std::size_t step = jumpStep + 1; step < cartridge.steps.size(); ++step) {
        const std::uint16_t at = cartridge.calls[cartridge.steps[step].firstCall].stackPointer;
        nested = nested || at < loopsOwn;
        ranOn = ranOn || (at == loopsOwn && (!cartridge.dispatchReturnedAfterSteps ||
                                             step < *cartridge.dispatchReturnedAfterSteps));
    }
    if (nested) {
        rows.push_back(kReachRows[kRanTheLoopNestedRow]);
    }
    if (ranOn) {
        rows.push_back(kRanOnWithoutTheDispatchsReturnCourse);
    }
    if (cartridge.course == cartridge::HandedCourse::Stalled) {
        if (cartridge.stalledAtTheGuard && cartridge.breakTaken) {
            rows.push_back(kReachRows[kStalledThroughABreakRow]);
        }
        if (cartridge.stalledAtTheWait && cartridge::theInterruptCrashesAtTheLoopsWait(*cartridge.stalledAtTheWait)) {
            rows.push_back(kReachRows[kStalledAtTheTrampolinesRow]);
        }
        if (cartridge.stalledAtTheWait && cartridge::aWaitsStackLiesOutsideWorkRam(*cartridge.stalledAtTheWait)) {
            rows.push_back(kStalledWithItsStackOutsideWorkRamCourse);
        }
    }
    return rows;
}

// The espers whose bonus past the table, on the first fight's start, ran the battle program again from its dispatch
// until the console's interrupt reached its trampolines.
constexpr std::array<std::uint8_t, 2> kEspersRestartingToTheTrampolines{87, 91};

// The aim a battle is drawn as: an aim over a measured start, or at a course, its plain aim at the jump; any other aim
// itself.
BattleAim drawnAs(BattleAim aim) {
    switch (aim) {
        case BattleAim::LevelUpThroughABonusPastTheTableOnTheFirstFight:
        case BattleAim::LevelUpThroughABonusReturningThroughTheDispatch:
        case BattleAim::LevelUpThroughABonusStallingThroughABreak: return BattleAim::LevelUpThroughABonusPastTheTable;
        case BattleAim::PickOfACommandRunningTheLoopNested: return BattleAim::PickOfACommandPastTheTable;
        default: return aim;
    }
}

// The espers a level up through a bonus past its table is drawn from, by the aim as it was given: the set of its
// course, the two restarting to the trampolines over a measured start, or every esper whose bonus lies past the table.
std::vector<std::uint8_t> espersDrawnFor(BattleAim aimed, const battle::BattleState& seating) {
    switch (aimed) {
        case BattleAim::LevelUpThroughABonusPastTheTableOnTheFirstFight:
            return {kEspersRestartingToTheTrampolines.begin(), kEspersRestartingToTheTrampolines.end()};
        case BattleAim::LevelUpThroughABonusReturningThroughTheDispatch:
            return {kEspersReturningThroughTheDispatch.begin(), kEspersReturningThroughTheDispatch.end()};
        case BattleAim::LevelUpThroughABonusStallingThroughABreak:
            return {kEspersStallingThroughABreak.begin(), kEspersStallingThroughABreak.end()};
        default: return espersWithABonusPastTheTable(seating);
    }
}

// The commands the random pick of a command past its table is drawn from, by the aim as it was given: the set of its
// course, or every command past the table the pick lets through.
std::vector<BattleCommandId> commandsDrawnFor(BattleAim aimed, const battle::BattleState& seating) {
    if (aimed == BattleAim::PickOfACommandRunningTheLoopNested) {
        std::vector<BattleCommandId> commands;
        for (const std::uint8_t command : kCommandsRunningTheLoopNested) {
            commands.push_back(static_cast<BattleCommandId>(command));
        }
        return commands;
    }
    return commandsPastTheTableThePickLetsThrough(seating);
}

BattleScenario drawOnce(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                        BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge, BattleAim aim,
                        const std::optional<StartScenario>& measuredStart) {
    // A battle over a measured start is drawn as its aim is over a start of its own, its landing the measured one.
    const bool overAMeasuredStart = measuredBattleOf(aim).has_value();
    const BattleAim aimed = aim;
    aim = drawnAs(aim);
    BattleScenario scenario{.start = overAMeasuredStart ? *measuredStart
                                                        : drawStartScenario(rng, text, sprites, noDanceBackground, cartridge),
                            .model = {},
                            .firstStep = {},
                            .frameCap = kBattleFrameCap};
    // A start whose formation the party can roll to run from: drawn again while the run difficulty the formation
    // gives is 0; a side attack or a preemptive start, which turns it to 0, is left to spend the try.
    if (aim == BattleAim::ARunRollAtTheLoopsWait) {
        while (true) {
            const battle::BattleState opened = portStart(scenario.start, text, sprites);
            if (opened.runDifficulty != 0 || opened.battleType == battle::BattleType::Side || opened.preemptive) {
                break;
            }
            scenario.start = drawStartScenario(rng, text, sprites, noDanceBackground, cartridge);
        }
    }
    game::Party& party = scenario.start.cells.party;
    // A seat no record holds: a setup's formation, its character's record emptied; in a battle aimed at a win, a
    // formation with a monster to defeat.
    const std::optional<std::size_t> seatKind = seatPlaceKind(aim);
    const bool shadowWithNoRecord =
        aim == BattleAim::ShadowWithNoRecordWalksOff &&
        seatWithNoRecord(scenario.start, seatsWithAMonsterToDefeat(castSeats(std::nullopt, true)), rng);
    if (seatKind) {
        seatWithNoRecord(scenario.start, castSeats(seatKind, false), rng);
    }
    if (shadowWithNoRecord) {
        scenario.start.start.shadowAvailable = true;
        scenario.start.switches.clear(game::kShadowStaysSwitch);
    }
    // The looks' seats no record holds: one in the first party slot, to be morphed, and one anywhere, in a
    // battle aimed at a win.
    if (aim == BattleAim::NoRecordFirstSeatUnderMorph) {
        seatWithNoRecord(scenario.start, castSeatsInTheFirstSlot(), rng);
    }
    const bool winWithNoRecord = aim == BattleAim::WinWithASeatNoRecordHolds &&
                                 seatWithNoRecord(scenario.start, seatsWithAMonsterToDefeat(everyCastSeat()), rng);
    // A formation a monster's script changes from, or one whose monster's counterattack changes it to one leaving
    // that monster's own slot empty.
    const bool scriptedChange =
        (aim == BattleAim::FormationChangeByAScript &&
         startAtAScriptedChange(scenario.start, fieldFormationsWhoseScriptsChangeTheFormation(), rng)) ||
        (aim == BattleAim::WinWithAFallenSlotAFormationChangeEmptied &&
         startAtAScriptedChange(scenario.start, fieldFormationsWhoseCounterattackScriptsEmptyTheirSlot(), rng));
    // The final battle, for a dance in it.
    const bool dancingInTheFinalBattle = aim == BattleAim::FinalStageAfterADanceChangedTheBattlesBackground ||
                                         aim == BattleAim::DanceWithTheBackgroundShownPastTheTable;
    if (dancingInTheFinalBattle) {
        startAtTheFinalBattle(scenario.start, rng);
    }
    // The final battle for R. Polarity, every member waiting: the first tier's monsters act until Face casts it.
    const bool waitingForRPolarity = aim == BattleAim::RPolarityWalksAPartyMember;
    if (waitingForRPolarity) {
        startAtTheFinalBattle(scenario.start, rng);
    }
    // Every record played waits on a menu never answered, with no Umaro drawn: for R. Polarity, and so that each
    // seated member opens a menu at the clock's time update.
    const bool membersWait = waitingForRPolarity || aim == BattleAim::ALookLoadAndAMenuOpeningOnOneFrame;
    // The final battle for a Morph carried into its next stage beside an empty slot: a line of four, every record
    // seated at the first stage and none left to fill a slot whose member is taken out at the stage's end.
    const bool carryingAMorph = aim == BattleAim::LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot;
    if (carryingAMorph) {
        startAtTheFinalBattle(scenario.start, rng, kFinalLineLeast);
    }
    const bool colosseum = scenario.start.start.colosseum.has_value();
    // A battle aimed through a dancing member, and the two aimed at the background shown, whose start's background
    // is drawn from those a dance does not keep, or from those it keeps; and a final battle started on one of the last
    // three backgrounds, which its later stages step past the table.
    const bool dancing = aim == BattleAim::Dancing || aim == BattleAim::DanceChangingTheBackgroundShown ||
                         aim == BattleAim::DanceOnABackgroundTheTableKeeps || dancingInTheFinalBattle;
    if (aim == BattleAim::DanceWithTheBackgroundShownPastTheTable) {
        constexpr std::array<BattleBackgroundId, 3> kLastThree{BattleBackgroundId::FINAL_BATTLE_3,
                                                               BattleBackgroundId::FINAL_BATTLE_4,
                                                               BattleBackgroundId::TENTACLES};
        scenario.start.start.background = kLastThree[rng() % kLastThree.size()];
    }
    if (aim == BattleAim::DanceChangingTheBackgroundShown || aim == BattleAim::DanceOnABackgroundTheTableKeeps) {
        const bool keptOnes = aim == BattleAim::DanceOnABackgroundTheTableKeeps;
        std::vector<BattleBackgroundId> backgrounds;
        for (const DanceKeptBackgroundEntry& entry : danceKeptBackgrounds()) {
            if (entry.kept == keptOnes) {
                backgrounds.push_back(entry.background);
            }
        }
        scenario.start.start.background = backgrounds[rng() % backgrounds.size()];
    }

    // A dancer and a rager each have one to choose from.
    if (party.dancesKnown.none()) {
        party.dancesKnown.set(rng() % kDances);
    }
    if (party.ragesKnown.none()) {
        party.ragesKnown.set(rng() % kRages);
    }
    // The field's countdown already run out, kept one battle in kCountdownAlreadyOutOneIn.
    if (!oneIn(rng, kCountdownAlreadyOutOneIn)) {
        scenario.start.switches.clear(game::kTimerExpiredSwitch);
    }
    // A battle that seats Shadow, free to walk off.
    const bool shadowBattle = aim == BattleAim::ShadowWalksOff && !colosseum &&
                              bringIntoTheParty(party, CharacterPropId::SHADOW).has_value();
    if (shadowBattle) {
        scenario.start.start.shadowAvailable = true;
        scenario.start.switches.clear(game::kShadowStaysSwitch);
    }
    // A battle aimed at a win: every seat Berserk and the monsters weaker.
    const bool finalBattle = scenario.start.start.formation.raw == FormationRef::of(kFinalBattleFormations[0]).raw;
    // A level up through a bonus past its table: a win outside the colosseum, whose experience levels the record up.
    const bool levelingUpPastTheTable = aim == BattleAim::LevelUpThroughABonusPastTheTable && !colosseum;
    const bool aimedAtAWin = shadowBattle || shadowWithNoRecord || scriptedChange || winWithNoRecord ||
                             levelingUpPastTheTable ||
                             (aim == BattleAim::GauTurnsUp && scenario.start.start.fieldFlags.gauMayAppear()) ||
                             ((aim == BattleAim::FinalStageScrolledOn ||
                               aim == BattleAim::LaterStageEmptySlotWithTheFirstSeated ||
                               aim == BattleAim::LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot ||
                               dancingInTheFinalBattle) &&
                              finalBattle);
    // The looks that come from a record's statuses: the record seated in the first party slot as the battle
    // starts, and the record in the next slot seated, in Clear or an imp from the start.
    std::optional<std::size_t> firstSeatsRecord;
    std::optional<std::size_t> secondSeatsRecord;
    if (aim == BattleAim::FirstMemberInClearAtTheOpening || aim == BattleAim::SecondMembersClearWaits ||
        aim == BattleAim::FirstMembersSheetTheImpsAndBack) {
        const battle::BattleState seating = portStart(scenario.start, text, sprites);
        firstSeatsRecord = seating.at(battle::BattlerSlot::character(0)).record;
        for (int position = 1; position < battle::kPartySlots && !secondSeatsRecord; ++position) {
            secondSeatsRecord = seating.at(battle::BattlerSlot::character(position)).record;
        }
    }
    if (firstSeatsRecord &&
        (aim == BattleAim::FirstMemberInClearAtTheOpening || aim == BattleAim::SecondMembersClearWaits)) {
        party.characters[*firstSeatsRecord].status.set(StatusId::INVISIBLE);
    }
    if (firstSeatsRecord && secondSeatsRecord && aim == BattleAim::SecondMembersClearWaits) {
        party.characters[*secondSeatsRecord].status.set(StatusId::INVISIBLE);
    }
    // The record a dance, the random pick or Terra's event is aimed through.
    std::optional<std::array<BattleCommandId, 4>> aimedRows = pickRows(aim);
    if (aim == BattleAim::PickOfACommandPastTheTable) {
        const std::vector<BattleCommandId> commands = commandsDrawnFor(aimed, portStart(scenario.start, text, sprites));
        aimedRows = rowsOf(commands[rng() % commands.size()]);
    }
    std::optional<std::size_t> aimedRecord;
    if (dancingInTheFinalBattle) {
        // The final battle seats its line, not the party played: the dancer is the record seated first.
        const battle::BattleState seating = portStart(scenario.start, text, sprites);
        for (int position = 0; position < battle::kPartySlots && !aimedRecord; ++position) {
            aimedRecord = seating.at(battle::BattlerSlot::character(position)).record;
        }
    } else if (dancing || aimedRows) {
        aimedRecord = firstPlayed(party);
    } else if (aim == BattleAim::TerrasMagicEvent && !colosseum) {
        aimedRecord = bringIntoTheParty(party, CharacterPropId::TERRA);
        if (aimedRecord) {
            scenario.start.switches.set(game::kTerraMagicSceneSwitch);
        }
    } else if (aim == BattleAim::FirstMembersSheetTheImpsAndBack && !colosseum && firstSeatsRecord &&
               learnsSpells(party.characters[*firstSeatsRecord].actor)) {
        // The first member an imp from the start, Muddled, casting the spell that cures an imp.
        aimedRecord = firstSeatsRecord;
        party.characters[*firstSeatsRecord].status.set(StatusId::IMP);
    }

    // Each record of the party played: its HP, Umaro or Shadow, and the part it takes if it is seated.
    std::array<MemberPart, game::kCharacterRecords> parts{};
    parts.fill(MemberPart::Waiting);
    for (std::size_t r = 0; r < game::kCharacterRecords; ++r) {
        if (!played(party, r)) {
            continue;
        }
        game::CharacterRecord& record = party.characters[r];
        if (oneIn(rng, 2)) {
            record.hp = std::min<std::uint16_t>(record.hp, static_cast<std::uint16_t>(1 + upTo(rng, kPartyHpMost - 1)));
        }
        if (!aimedAtAWin && !membersWait && r != aimedRecord && !colosseum &&
            !holds(party, CharacterPropId::UMARO) && oneIn(rng, kUmaroOneIn)) {
            record.actor = CharacterPropId::UMARO;
            continue;
        }
        BattleCommandId& slotTaken = record.commands[rng() % record.commands.size()];
        if (r == aimedRecord && dancing) {
            parts[r] = MemberPart::Muddled;
        } else if (aimedAtAWin) {
            parts[r] = MemberPart::Berserk;
        } else if (r == aimedRecord) {
            parts[r] = MemberPart::Muddled;
        } else if (membersWait) {
            parts[r] = MemberPart::Waiting;
        } else {
            parts[r] = static_cast<MemberPart>(rng() % kMemberParts);
        }
        if (r == aimedRecord && dancing) {
            slotTaken = BattleCommandId::DANCE;
            std::replace(record.commands.begin(), record.commands.end(), BattleCommandId::RAGE, BattleCommandId::FIGHT);
        } else if (r == aimedRecord && aim == BattleAim::TerrasMagicEvent) {
            giveTerraHerSpell(party, record, rng);
        } else if (r == aimedRecord && aim == BattleAim::FirstMembersSheetTheImpsAndBack) {
            giveASpell(party, record, kTheImpSpell, rng);
        } else if (parts[r] != MemberPart::Waiting && oneIn(rng, kRageOrDanceOneIn)) {
            slotTaken = BattleCommandId::RAGE;
        } else if (parts[r] == MemberPart::Muddled && oneIn(rng, kRageOrDanceOneIn)) {
            slotTaken = BattleCommandId::DANCE;
        }
    }

    // A level up through a bonus past its table: the first seated record given an esper whose bonus lies past the
    // bonus table, at level 1 with the most experience a record holds, so the win levels it up.
    if (levelingUpPastTheTable) {
        const battle::BattleState seating = portStart(scenario.start, text, sprites);
        std::optional<std::size_t> leveled;
        for (int position = 0; position < battle::kPartySlots && !leveled; ++position) {
            leveled = seating.at(battle::BattlerSlot::character(position)).record;
        }
        if (leveled) {
            const std::vector<std::uint8_t> espers = espersDrawnFor(aimed, seating);
            game::CharacterRecord& record = party.characters[*leveled];
            record.esper = EquippedEsper::fromByte(espers[rng() % espers.size()]);
            record.level = kFirstLevel;
            record.experience = kMaxExperience;
        }
    }

    // A Morph carried into the next stage: the record the line seats first, who takes the Morph, standing at its full
    // HP, and the three others standing at 1 HP, so the first hit that lands on one of them takes them out. Whether one
    // falls and the first stands when the stage is won is the battle's.
    if (carryingAMorph && finalBattle) {
        const battle::BattleState seating = portStart(scenario.start, text, sprites);
        bool firstSeated = true;
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const std::optional<std::size_t> record = seating.at(battle::BattlerSlot::character(position)).record;
            if (!record) {
                continue;
            }
            game::CharacterRecord& member = party.characters[*record];
            standAtFullHp(member);
            if (!firstSeated) {
                member.hp = 1;
            }
            firstSeated = false;
        }
    }

    // A final battle's dancer, the record its line seats first, made fit to dance through the stages, and the switch
    // that lets only magic work cleared, which empties every command row but Magic's.
    if (aimedRecord && dancingInTheFinalBattle) {
        makeFitToDance(party, *aimedRecord, scenario.start.start.background, rng);
        scenario.start.switches.clear(game::kMagicOnlySwitch);
    }

    // The random pick's rows, written whole into the record it is aimed through.
    if (aimedRows && aimedRecord && parts[*aimedRecord] == MemberPart::Muddled) {
        party.characters[*aimedRecord].commands = *aimedRows;
    }

    // A Muddled member picks a command among ConfusedCmdTbl's, Tools one of them, and Tools a tool the party
    // owns (RandCharAction :656-745, RandTools :906-914). One battle in kChainSawOneIn with a Muddled member
    // not aimed at something else gives them Tools, in a slot holding neither the Rage nor the Dance drawn
    // for them, and the party a Chain Saw, so its roll comes up with the byte above the random numbers'
    // position as the start drew it.
    std::mt19937 chainSaw = generatorOfItsOwn(rng, kChainSawPlace);
    if (oneIn(chainSaw, kChainSawOneIn)) {
        giveAMuddledMemberTheChainSaw(party, parts, aimedRecord, chainSaw);
    }

    // The battle as it starts, for who is seated and which monsters are there. A seated member takes the part its
    // record of the party played was given, Umaro and a colosseum match aside; in a battle aimed at a win every
    // seat is Berserk, a seat no record holds and a cast member seated through a record not played among them, so
    // no seat stands still until the countdown ends the battle.
    const battle::BattleState started = portStart(scenario.start, text, sprites);
    const int monsterHpMost = aimedAtAWin ? kAimedWinMonsterHpMost : kMonsterHpMost;
    for (int index = 0; index < battle::kBattlerSlots; ++index) {
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
        const battle::Battler& battler = started.at(slot);
        if (slot.isMonster()) {
            if (battler.monster && battler.hp > 0) {
                scenario.firstStep.hp[static_cast<std::size_t>(index)] =
                    std::min<std::uint16_t>(battler.hp, static_cast<std::uint16_t>(1 + upTo(rng, monsterHpMost - 1)));
            }
            continue;
        }
        if (!battler.actor || started.colosseum || *battler.actor == CharacterPropId::UMARO) {
            continue;
        }
        StatusSet& added = scenario.firstStep.statusesAdded[static_cast<std::size_t>(index)];
        if (aimedAtAWin) {
            // The dancing member a win is aimed through dances Muddled beside the Berserk.
            const bool theDancer = dancing && battler.record && battler.record == aimedRecord;
            added.set(theDancer ? StatusId::CONFUSE : StatusId::BERSERK);
            continue;
        }
        if (!battler.record) {
            continue;
        }
        switch (parts[*battler.record]) {
            case MemberPart::Berserk: added.set(StatusId::BERSERK); break;
            case MemberPart::Muddled: added.set(StatusId::CONFUSE); break;
            case MemberPart::Waiting: break;
        }
    }

    // A morph laid on the first member seated, its meter running out while the battle runs.
    if (aim == BattleAim::MorphTimerRevert) {
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
            if (started.at(slot).actor) {
                const auto updates = static_cast<std::uint16_t>(1 + rng() % kMorphUpdatesMost);
                scenario.firstStep.morph = MorphLaid{
                    .member = slot, .counter = static_cast<std::uint16_t>(updates * kMorphSpeed), .speed = kMorphSpeed};
                party.morphSupply = kMorphSupply;
                break;
            }
        }
    }

    // A morph laid on the member seated in the second party slot, as a morph timer's Revert lays one: the first loop
    // wait's look refresh is that slot's.
    if (aim == BattleAim::ALookLoadAtTheLoopsWait) {
        const battle::BattlerSlot second = battle::BattlerSlot::character(1);
        if (started.at(second).actor) {
            const auto updates = static_cast<std::uint16_t>(1 + rng() % kMorphUpdatesMost);
            scenario.firstStep.morph =
                MorphLaid{.member = second, .counter = static_cast<std::uint16_t>(updates * kMorphSpeed), .speed = kMorphSpeed};
            party.morphSupply = kMorphSupply;
        }
    }

    // A morph told to the graphics program on the member in the second party slot, whose look the first step's refresh
    // loads, with that member's gauge filling at the first time update; on the third slot when no record holds the
    // second (drawAimedBattleScenario() moves it there on a miss).
    if (aim == BattleAim::ALookLoadAndAMenuOpeningOnOneFrame) {
        const auto updates = static_cast<std::uint16_t>(1 + rng() % kMorphUpdatesMost);
        const auto counter = static_cast<std::uint16_t>(updates * kMorphSpeed);
        if (layAToldMorphWithItsGaugeAboutToFill(scenario, started, kLoadAndOpeningFirstSlot, counter) ||
            layAToldMorphWithItsGaugeAboutToFill(scenario, started, kLoadAndOpeningSecondSlot, counter)) {
            party.morphSupply = kMorphSupply;
        }
    }

    // Poison laid on the first member seated, whose beat the status timers' job queues as a damage-over-time action.
    if (aim == BattleAim::ADamageOverTimeActionAtTheLoopsWait) {
        for (int position = 0; position < battle::kPartySlots; ++position) {
            if (started.at(battle::BattlerSlot::character(position)).actor) {
                scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)].set(StatusId::POISON);
                break;
            }
        }
    }

    // A morph laid on the member in the first party slot of the final battle, its meter outlasting the stage.
    if (aim == BattleAim::LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot && finalBattle) {
        const battle::BattlerSlot first = battle::BattlerSlot::character(0);
        if (started.at(first).actor) {
            scenario.firstStep.morph = MorphLaid{.member = first, .counter = kCarriedMorphMeter, .speed = kCarriedMorphSpeed};
            party.morphSupply = kMorphSupply;
        }
    }

    // A morph laid on the member in the first party slot, its meter long enough for an action to end first.
    if (aim == BattleAim::FirstMembersSheetEsperTerrasAndBack || aim == BattleAim::NoRecordFirstSeatUnderMorph) {
        const battle::BattlerSlot first = battle::BattlerSlot::character(0);
        if (started.at(first).actor) {
            const auto updates = static_cast<std::uint16_t>(1 + rng() % kLongMorphUpdatesMost);
            scenario.firstStep.morph =
                MorphLaid{.member = first, .counter = static_cast<std::uint16_t>(updates * kMorphSpeed), .speed = kMorphSpeed};
            party.morphSupply = kMorphSupply;
        }
    }

    scenario.model = drawPresentationModel(rng(), kCountdownLatest + 1);
    if (!scenario.model.timerRunsOutAt) {
        scenario.model.timerRunsOutAt = kCountdownFrom + rng() % (kCountdownLatest - kCountdownFrom + 1);
    }
    if (oneIn(rng, kRunOneIn)) {
        scenario.model.runButtonsHeldFrom = rng() % (kRunFromMost + 1);
    }
    if (waitingForRPolarity || aim == BattleAim::ARunRollAtTheLoopsWait) {
        scenario.model.runButtonsHeldFrom = 0;
    }
    // The console's way to the trampolines, over the first fight's measured start: A pressed at every menu through the
    // battles the landing restarts.
    if (overAMeasuredStart && aim == BattleAim::LevelUpThroughABonusPastTheTable) {
        scenario.model.pressesAFromTheHandOver = true;
    }
    return scenario;
}

// Whether the port's own battle over `scenario` reaches `aim`.
bool portReaches(const BattleScenario& scenario, BattleAim aim, const TextCorpus& text, const MonsterSprites& sprites,
                 const CharacterBattleSheets& sheets) {
    BattleCheck check;
    check.port = portBattle(scenario, text, sprites, sheets);
    if (aim == BattleAim::TerrasMagicEvent) {
        return std::any_of(check.port.requests.begin(), check.port.requests.end(), [](const battle::BattleRequest& request) {
            const auto* script = std::get_if<battle::RunBattleScript>(&request);
            return script != nullptr &&
                   std::any_of(script->commands.begin(), script->commands.end(), [](const battle::BattleScriptCommand& command) {
                       const auto* event = std::get_if<battle::BattleEventPlays>(&command);
                       return event != nullptr && event->event == battle::kBattleEventTerraMagicScene;
                   });
        });
    }
    // An aim at a course is reached at its jump, which is the row of the aim it is drawn as.
    const std::vector<std::string_view> reached = battleReached(scenario, check);
    return std::find(reached.begin(), reached.end(), aimName(drawnAs(aim))) != reached.end();
}

}  // namespace

std::vector<std::uint8_t> espersWithABonusPastTheTable(const battle::BattleState& state) {
    std::vector<std::uint8_t> espers;
    for (std::size_t esper = 0; esper < kEsperNumbers; ++esper) {
        if (battle::jumpsPastTheBonusTable(state.esperProperties[esper].bonus)) {
            espers.push_back(static_cast<std::uint8_t>(esper));
        }
    }
    return espers;
}

std::vector<BattleCommandId> commandsPastTheTableThePickLetsThrough(const battle::BattleState& state) {
    std::vector<BattleCommandId> commands;
    for (unsigned byte = battle::kCommandTableRows; byte < battle::kPastATableNoneBit; ++byte) {
        const auto command = static_cast<BattleCommandId>(byte);
        if (confusedPickAllows(state.randomPickRun, command)) {
            commands.push_back(command);
        }
    }
    return commands;
}

std::optional<cartridge::cells::MeasuredBattle> measuredBattleOf(BattleAim aim) {
    switch (aim) {
        case BattleAim::LevelUpThroughABonusPastTheTableOnTheFirstFight: return cartridge::cells::MeasuredBattle::TheFirstFight;
        default: return std::nullopt;
    }
}

std::string_view handedCourseRow(HandedCourseRow row) {
    switch (row) {
        case HandedCourseRow::ReturnedThroughTheDispatch: return kReachRows[kReturnedThroughTheDispatchRow];
        case HandedCourseRow::RanTheLoopNested: return kReachRows[kRanTheLoopNestedRow];
        case HandedCourseRow::RanOnWithoutTheDispatchsReturn: return kRanOnWithoutTheDispatchsReturnCourse;
        case HandedCourseRow::StalledThroughABreak: return kReachRows[kStalledThroughABreakRow];
        case HandedCourseRow::StalledAtTheTrampolines: return kReachRows[kStalledAtTheTrampolinesRow];
        case HandedCourseRow::StalledWithItsStackOutsideWorkRam: return kStalledWithItsStackOutsideWorkRamCourse;
    }
    return kStalledWithItsStackOutsideWorkRamCourse;
}

AimedBattle drawAimedBattleScenario(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                    BattleBackgroundId noDanceBackground,
                                    const assets::HiRomImage& cartridge, BattleAim aim,
                                    const std::optional<StartScenario>& measuredStart) {
    AimedBattle drawn{.aim = aim};
    if (measuredBattleOf(aim) && !measuredStart) {
        throw std::invalid_argument("a battle aimed at " + std::string{aimName(aim)} +
                                    " over a measured start was handed none");
    }
    if (aim == BattleAim::None) {
        drawn.scenario = drawOnce(rng, text, sprites, noDanceBackground, cartridge, aim, measuredStart);
        return drawn;
    }
    const CharacterBattleSheets sheets = characterSheetsOf(cartridge);
    for (int tried = 0; tried < kAimTries; ++tried) {
        drawn.scenario = drawOnce(rng, text, sprites, noDanceBackground, cartridge, aim, measuredStart);
        if (portReaches(drawn.scenario, aim, text, sprites, sheets)) {
            drawn.reached = true;
            return drawn;
        }
        // A look's load and a menu opening on one frame laid on the second slot and missed: the first time update came
        // at the second step, whose refresh is the third slot's. The same draw, laid there.
        if (aim == BattleAim::ALookLoadAndAMenuOpeningOnOneFrame && drawn.scenario.firstStep.morph &&
            drawn.scenario.firstStep.morph->member == battle::BattlerSlot::character(kLoadAndOpeningFirstSlot)) {
            const battle::BattleState started = portStart(drawn.scenario.start, text, sprites);
            if (layAToldMorphWithItsGaugeAboutToFill(drawn.scenario, started, kLoadAndOpeningSecondSlot,
                                                     drawn.scenario.firstStep.morph->counter) &&
                portReaches(drawn.scenario, aim, text, sprites, sheets)) {
                drawn.reached = true;
                return drawn;
            }
        }
    }
    return drawn;
}

AimedBattle drawBattle(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                       BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    const unsigned pick = rng() % kAimOneIn;
    const BattleAim aim = pick < kSweepAims.size() ? kSweepAims[pick] : BattleAim::None;
    return drawAimedBattleScenario(rng, text, sprites, noDanceBackground, cartridge, aim);
}

BattleScenario drawBattleScenario(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                  BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    return drawBattle(rng, text, sprites, noDanceBackground, cartridge).scenario;
}

std::string_view aimName(BattleAim aim) {
    switch (aim) {
        case BattleAim::None: return "nothing";
        case BattleAim::Dancing: return kReachRows[kDancingRow];
        case BattleAim::GauTurnsUp: return kReachRows[kGauRow];
        case BattleAim::ShadowWalksOff: return kReachRows[kShadowRow];
        case BattleAim::FinalStageScrolledOn: return kReachRows[kFinalStageRow];
        case BattleAim::TerrasMagicEvent: return kTerrasEventName;
        case BattleAim::MorphTimerRevert: return kReachRows[kMorphTimerRevertRow];
        case BattleAim::SeatThroughARecord: return kReachRows[kSeatThroughARecordRow];
        case BattleAim::SeatThroughInventoryItemIds: return kReachRows[kSeatThroughInventoryItemIdsRow];
        case BattleAim::SeatThroughTheRecordBelowTheFirst: return kReachRows[kSeatThroughTheRecordBelowTheFirstRow];
        case BattleAim::ShadowWithNoRecordWalksOff: return kReachRows[kSeatTakenFromThePartyRow];
        case BattleAim::FormationChangeByAScript: return kReachRows[kScriptFormationChangeRow];
        case BattleAim::WinWithAFallenSlotAFormationChangeEmptied: return kReachRows[kDropPastTheTableRow];
        case BattleAim::PickLetsTheFormationChangeThrough: return kReachRows[kPickLetsTheFormationChangeThroughRow];
        case BattleAim::PickLetsTheSpellWithNoCasterThrough: return kReachRows[kPickLetsTheSpellWithNoCasterThroughRow];
        case BattleAim::PickLetsTheAiEffectThrough: return kReachRows[kPickLetsTheAiEffectThroughRow];
        case BattleAim::PickDropsARowPastTheMenusCommands: return kReachRows[kPickDropsARowPastTheMenusRow];
        case BattleAim::PickSkipsARemovedRow: return kReachRows[kPickSkipsARemovedRow];
        case BattleAim::FirstMemberInClearAtTheOpening: return kReachRows[kFirstMembersClearAtTheOpeningRow];
        case BattleAim::FirstMembersSheetEsperTerrasAndBack: return kReachRows[kFirstMembersSheetEsperTerrasAndBackRow];
        case BattleAim::FirstMembersSheetTheImpsAndBack: return kReachRows[kFirstMembersSheetTheImpsAndBackRow];
        case BattleAim::SecondMembersClearWaits: return kReachRows[kSecondMembersClearWaitsRow];
        case BattleAim::NoRecordFirstSeatUnderMorph: return kReachRows[kNoRecordFirstSeatUnderMorphRow];
        case BattleAim::LaterStageEmptySlotWithTheFirstSeated:
            return kReachRows[kLaterStageEmptySlotWithTheFirstSeatedRow];
        case BattleAim::LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot:
            return kReachRows[kLaterStageCarriedMorphRow];
        case BattleAim::WinWithASeatNoRecordHolds: return kReachRows[kWinWithASeatNoRecordHoldsRow];
        case BattleAim::DanceChangingTheBackgroundShown: return kReachRows[kDanceChangingTheBackgroundShownRow];
        case BattleAim::DanceOnABackgroundTheTableKeeps: return kReachRows[kDanceOnAKeptBackgroundRow];
        case BattleAim::FinalStageAfterADanceChangedTheBattlesBackground: return kReachRows[kFinalStageAfterADanceRow];
        case BattleAim::DanceWithTheBackgroundShownPastTheTable:
            return kReachRows[kDanceWithTheBackgroundShownPastTheTableRow];
        case BattleAim::RPolarityWalksAPartyMember: return kReachRows[kRPolarityWalksAPartyMemberRow];
        case BattleAim::ALookLoadAtTheLoopsWait: return kReachRows[kLookLoadBelowTheRecordsRow];
        case BattleAim::ALookLoadAndAMenuOpeningOnOneFrame: return kReachRows[kLookLoadAndMenuOpeningOnOneFrameRow];
        case BattleAim::ARunRollAtTheLoopsWait: return kReachRows[kRunRollBelowTheRecordsRow];
        case BattleAim::ADamageOverTimeActionAtTheLoopsWait: return kReachRows[kDamageOverTimeBelowTheRecordsRow];
        case BattleAim::LevelUpThroughABonusPastTheTable: return kReachRows[kLevelUpBonusPastTheTableRow];
        case BattleAim::PickOfACommandPastTheTable: return kReachRows[kCommandPastTheTableRow];
        case BattleAim::LevelUpThroughABonusPastTheTableOnTheFirstFight: return kReachRows[kLevelUpBonusPastTheTableRow];
        case BattleAim::LevelUpThroughABonusReturningThroughTheDispatch:
            return kReachRows[kReturnedThroughTheDispatchRow];
        case BattleAim::LevelUpThroughABonusStallingThroughABreak: return kReachRows[kStalledThroughABreakRow];
        case BattleAim::PickOfACommandRunningTheLoopNested: return kReachRows[kRanTheLoopNestedRow];
    }
    return "nothing";
}

std::optional<BattleAim> aimFor(std::string_view row) {
    for (const BattleAim aim : {BattleAim::Dancing, BattleAim::GauTurnsUp, BattleAim::ShadowWalksOff,
                                BattleAim::FinalStageScrolledOn, BattleAim::MorphTimerRevert,
                                BattleAim::SeatThroughARecord, BattleAim::SeatThroughInventoryItemIds,
                                BattleAim::SeatThroughTheRecordBelowTheFirst, BattleAim::ShadowWithNoRecordWalksOff,
                                BattleAim::FormationChangeByAScript,
                                BattleAim::WinWithAFallenSlotAFormationChangeEmptied,
                                BattleAim::PickLetsTheFormationChangeThrough,
                                BattleAim::PickLetsTheSpellWithNoCasterThrough, BattleAim::PickLetsTheAiEffectThrough,
                                BattleAim::PickDropsARowPastTheMenusCommands, BattleAim::PickSkipsARemovedRow,
                                BattleAim::FirstMemberInClearAtTheOpening,
                                BattleAim::FirstMembersSheetEsperTerrasAndBack,
                                BattleAim::FirstMembersSheetTheImpsAndBack, BattleAim::SecondMembersClearWaits,
                                BattleAim::NoRecordFirstSeatUnderMorph,
                                BattleAim::LaterStageEmptySlotWithTheFirstSeated,
                                BattleAim::LaterStageWithACarriedMorphInTheFirstSlotAndAnEmptySlot,
                                BattleAim::WinWithASeatNoRecordHolds, BattleAim::DanceChangingTheBackgroundShown,
                                BattleAim::DanceOnABackgroundTheTableKeeps,
                                BattleAim::FinalStageAfterADanceChangedTheBattlesBackground,
                                BattleAim::DanceWithTheBackgroundShownPastTheTable,
                                BattleAim::RPolarityWalksAPartyMember, BattleAim::ALookLoadAtTheLoopsWait,
                                BattleAim::ALookLoadAndAMenuOpeningOnOneFrame, BattleAim::ARunRollAtTheLoopsWait,
                                BattleAim::ADamageOverTimeActionAtTheLoopsWait,
                                BattleAim::LevelUpThroughABonusPastTheTable, BattleAim::PickOfACommandPastTheTable}) {
        if (aimName(aim) == row) {
            return aim;
        }
    }
    // How a battle handed to the cartridge went on, by the landings that went that way on the measured starts: espers
    // 66 and 77 return through the dispatch, five espers stall through a BRK and the command $52 runs the loop nested;
    // espers 87 and 91 restart the battle program until the interrupt's trampolines on the first fight's start, the
    // player pressing A through the battles they restart.
    for (const auto [course, aim] :
         {std::pair{kReturnedThroughTheDispatchRow, BattleAim::LevelUpThroughABonusReturningThroughTheDispatch},
          std::pair{kStalledThroughABreakRow, BattleAim::LevelUpThroughABonusStallingThroughABreak},
          std::pair{kStalledAtTheTrampolinesRow, BattleAim::LevelUpThroughABonusPastTheTableOnTheFirstFight},
          std::pair{kRanTheLoopNestedRow, BattleAim::PickOfACommandRunningTheLoopNested}}) {
        if (kReachRows[course] == row) {
            return aim;
        }
    }
    return std::nullopt;
}

std::string describe(const BattleScenario& scenario) {
    std::string line = describe(scenario.start) + ", members";
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const StatusSet& added = scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)];
        line += added.has(StatusId::BERSERK)   ? " berserk"
                : added.has(StatusId::CONFUSE) ? " muddled"
                                               : " -";
        if (added.has(StatusId::POISON)) {
            line += "+poisoned";
        }
    }
    if (scenario.model.runButtonsHeldFrom) {
        line += ", running from frame " + std::to_string(*scenario.model.runButtonsHeldFrom);
    }
    return line;
}

std::span<const std::string_view> battleReachRows() { return kReachRows; }

std::span<const std::string_view> battleJumpRows() {
    return std::span<const std::string_view>(kReachRows).subspan(kLevelUpBonusPastTheTableRow, 2);
}

std::vector<std::string_view> battleReached(const BattleScenario& scenario, const BattleCheck& check) {
    std::vector<std::string_view> reached;
    const auto reach = [&](ReachRow row) { reached.push_back(kReachRows[row]); };
    const PortBattle& port = check.port;
    // A battle handed to the cartridge's battle program counts what the port's own steps show and the requests made
    // before the last of them, its jump and how the cartridge's battle program went on from it (handedCourseRows());
    // nothing of how its own end plays.
    const std::optional<battle::JumpPastATable>& handedOver = port.handedOver;
    const std::size_t compared = port.steps.size();
    if (compared == 0) {
        return reached;
    }
    const std::span<const battle::BattleState> portSteps = std::span(port.steps).first(compared);
    const std::size_t requestsMade = handedOver ? port.stepRequests[compared - 1] : port.requests.size();
    const std::span<const battle::BattleRequest> portRequests = std::span(port.requests).first(requestsMade);
    const std::span<const battle::PartyLooks> portLooks = std::span(port.looks).first(compared);
    const battle::BattleState& first = portSteps.front();
    bool waiting = false;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& member = first.at(battle::BattlerSlot::character(position));
        const StatusSet& added = scenario.firstStep.statusesAdded[static_cast<std::size_t>(position)];
        if (!member.actor || first.colosseum) {
            continue;
        }
        if (*member.actor == CharacterPropId::UMARO) {
            reach(kUmaroRow);
        } else if (added.has(StatusId::BERSERK)) {
            reach(kBerserkRow);
        } else if (added.has(StatusId::CONFUSE)) {
            reach(kMuddledRow);
        } else {
            waiting = true;
        }
    }
    if (waiting) reach(kWaitingRow);
    if (first.colosseum) reach(kColosseumRow);
    // A seat no record holds, by the place its record index names.
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& member = first.at(battle::BattlerSlot::character(position));
        if (member.actor && !member.record) {
            reach(kSeatRowsByPlace[member.recordIndex.refreshRecordPlace().index()]);
        }
    }
    // A dance or a rage the battle's choosers began for a member.
    const auto someMember = [&](StatusId status) {
        return std::any_of(portSteps.begin(), portSteps.end(), [&](const battle::BattleState& state) {
            for (int position = 0; position < battle::kPartySlots; ++position) {
                if (state.at(battle::BattlerSlot::character(position)).status.has(status)) {
                    return true;
                }
            }
            return false;
        });
    };
    if (someMember(StatusId::DANCE)) reach(kDancingRow);
    if (someMember(StatusId::RAGE)) reach(kRagingRow);

    if (std::any_of(portRequests.begin(), portRequests.end(), [](const battle::BattleRequest& request) {
            return std::holds_alternative<battle::ScrollFinalBattleBackground>(request);
        })) {
        reach(kFinalStageRow);
    }
    if (std::any_of(portSteps.begin(), portSteps.end(), [](const battle::BattleState& state) { return state.gauJoining; })) {
        reach(kGauRow);
    }
    // A Chain Saw worked with the byte above the random numbers' position not zero: its roll read past the
    // table.
    const auto chainSawWorked = [](const battle::BattleRequest& request) {
        const auto* script = std::get_if<battle::RunBattleScript>(&request);
        return script != nullptr &&
               std::any_of(script->commands.begin(), script->commands.end(), [](const battle::BattleScriptCommand& command) {
                   const auto* animation = std::get_if<battle::AttackAnimation>(&command);
                   const auto* what = animation != nullptr ? std::get_if<BattleCommandId>(&animation->what) : nullptr;
                   return what != nullptr && *what == BattleCommandId::TOOLS && animation->item == ItemId::CHAIN_SAW;
               });
    };
    if (scenario.start.byteAboveRngPosition != 0 && std::any_of(portRequests.begin(), portRequests.end(), chainSawWorked)) {
        reach(kChainSawPastTheTableRow);
    }
    // A script's three-byte steps' actions holding the top slot at a step, their targets the next step's
    // first byte.
    const auto topSlotHeldBy = [&](auto kind) {
        using Kind = decltype(kind);
        return std::any_of(portSteps.begin(), portSteps.end(), [](const battle::BattleState& state) {
            const battle::Action* holder = topSlotHolder(state);
            return holder != nullptr && std::holds_alternative<Kind>(*holder);
        });
    };
    if (topSlotHeldBy(battle::MonsterDialogAction{})) reach(kTopSlotDialogRow);
    if (topSlotHeldBy(battle::AiEffectAction{})) reach(kTopSlotEffectRow);
    // A formation change a monster's script queued (its ChangeBattle step, battle/ai.cpp): a FormationChange in one
    // of the lists the top action slot reads, at a step.
    const auto holdsAFormationChange = [](const std::deque<battle::Action>& list) {
        return std::any_of(list.begin(), list.end(),
                           [](const battle::Action& action) { return std::holds_alternative<battle::FormationChange>(action); });
    };
    if (std::any_of(portSteps.begin(), portSteps.end(), [&](const battle::BattleState& state) {
            return holdsAFormationChange(state.immediateActions) ||
                   std::any_of(state.battlers.begin(), state.battlers.end(), [&](const battle::Battler& battler) {
                       return holdsAFormationChange(battler.actions) || holdsAFormationChange(battler.counterActions);
                   });
        })) {
        reach(kScriptFormationChangeRow);
    }
    // The random pick's rows, from the port's steps. A party member's list of actions holding one of the battle's own
    // commands as a command action: only the pick makes one. And a pick made with a row past the menu's commands its
    // tests drop, or with a removed row other than an empty one: a member who picks its own commands, with no dance,
    // rage or Magitek armor choosing for it, whose list of actions is empty at a step and holds a command action at
    // the next (RandCharAction :690-703).
    std::array<bool, kOwnCommandsThePickLetsThrough.size()> letThrough{};
    bool dropped = false;
    bool skipped = false;
    for (std::size_t step = 0; step < portSteps.size(); ++step) {
        const battle::BattleState& state = portSteps[step];
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
            const battle::Battler& member = state.at(slot);
            bool holdsACommand = false;
            for (const battle::Action& action : member.actions) {
                const auto* command = std::get_if<battle::CommandAction>(&action);
                holdsACommand = holdsACommand || command != nullptr;
                for (std::size_t own = 0; command != nullptr && own < letThrough.size(); ++own) {
                    letThrough[own] = letThrough[own] || command->command == kOwnCommandsThePickLetsThrough[own].first;
                }
            }
            if (step == 0 || !holdsACommand) {
                continue;
            }
            const battle::BattleState& before = portSteps[step - 1];
            const battle::Battler& picker = before.at(slot);
            const bool picksItsOwn = (battle::choosesItsOwnAttack(before, slot) || picker.status.has(StatusId::ZOMBIE)) &&
                                     !picker.status.has(StatusId::DANCE) && !picker.status.has(StatusId::RAGE) &&
                                     !picker.status.has(StatusId::MAGITEK);
            if (!picker.actions.empty() || !picksItsOwn) {
                continue;
            }
            const bool berserkRules = picker.status.has(StatusId::BERSERK) ||
                                      !(picker.status.has(StatusId::CONFUSE) || picker.charmedBy || before.colosseum);
            for (const battle::MenuCommand& row : picker.commands) {
                if ((static_cast<std::uint8_t>(row.command) & kRemovedCommandBit) != 0) {
                    skipped = skipped || row.command != BattleCommandId::NONE;
                } else if (!isMenuCommand(row.command)) {
                    dropped = dropped || !confusedPickAllows(before.randomPickRun, row.command) ||
                              (berserkRules && !berserkPickAllows(before.randomPickRun, row.command));
                }
            }
        }
    }
    for (std::size_t own = 0; own < letThrough.size(); ++own) {
        if (letThrough[own]) reach(kOwnCommandsThePickLetsThrough[own].second);
    }
    if (dropped) reach(kPickDropsARowPastTheMenusRow);
    if (skipped) reach(kPickSkipsARemovedRow);
    // A morph's meter running out at a time update: a step whose meter is below its speed, and the next
    // step holding no morph.
    for (std::size_t step = 0; step + 1 < portSteps.size(); ++step) {
        const battle::BattleState& state = portSteps[step];
        if (state.morphedBattler && state.morphCounter < state.morphCounterSpeed &&
            !portSteps[step + 1].morphedBattler) {
            reach(kMorphTimerRevertRow);
            break;
        }
    }
    // The party's looks, from the port's looks at each step. The first member's Clear look as the opening leaves
    // it; its sheet Esper Terra's, or the imp's, at a step and its own graphics' at a later one; a member told of
    // Clear and not yet in the look while the first's fade runs, and in it at a later step; and a first seat no
    // record holds with Esper Terra's sheet loaded for it.
    const battle::BattlerSlot firstSlot = battle::BattlerSlot::character(0);
    if (portLooks.front().members[0].clearLook) reach(kFirstMembersClearAtTheOpeningRow);
    const auto sheetAndBack = [&](CharacterGfxId sheet) {
        bool loaded = false;
        for (std::size_t step = 0; step < portSteps.size(); ++step) {
            const std::optional<CharacterGfxId>& now = portLooks[step].members[0].sheetLoaded;
            const std::optional<CharacterGfxId>& own = portSteps[step].at(firstSlot).graphics;
            if (now == sheet) {
                loaded = true;
            } else if (loaded && own && now == own) {
                return true;
            }
        }
        return false;
    };
    if (sheetAndBack(CharacterGfxId::ESPER_TERRA)) reach(kFirstMembersSheetEsperTerrasAndBackRow);
    if (sheetAndBack(CharacterGfxId::IMP)) reach(kFirstMembersSheetTheImpsAndBackRow);
    std::array<bool, battle::kPartySlots> waitedOnTheFirst{};
    bool aSecondWaited = false;
    for (std::size_t step = 0; step < portSteps.size(); ++step) {
        const battle::PartyLooks& looks = portLooks[step];
        for (std::size_t slot = 1; slot < looks.members.size(); ++slot) {
            const bool toldOfClear = portSteps[step].statusesForThePresentation[slot].has(StatusId::INVISIBLE);
            if (toldOfClear && !looks.members[slot].clearLook && looks.vanishFading &&
                looks.members[0].vanishFadeLeft != 0) {
                waitedOnTheFirst[slot] = true;
            }
            aSecondWaited = aSecondWaited || (waitedOnTheFirst[slot] && looks.members[slot].clearLook);
        }
    }
    if (aSecondWaited) reach(kSecondMembersClearWaitsRow);
    if (first.at(firstSlot).actor && !first.at(firstSlot).record &&
        std::any_of(portLooks.begin(), portLooks.end(), [](const battle::PartyLooks& looks) {
            return looks.members[0].sheetLoaded == CharacterGfxId::ESPER_TERRA;
        })) {
        reach(kNoRecordFirstSeatUnderMorphRow);
    }
    // A later stage of the final battle with the first party slot seated and another empty: the stage's start
    // refreshes the empty slot through the record below the first, in the first slot's sheet.
    if (std::any_of(portSteps.begin(), portSteps.end(), [&](const battle::BattleState& state) {
            bool anEmptySlot = false;
            for (int position = 1; position < battle::kPartySlots; ++position) {
                anEmptySlot = anEmptySlot || !state.at(battle::BattlerSlot::character(position)).actor;
            }
            return state.finalBattleChain && state.formation != state.startingFormation &&
                   state.at(firstSlot).actor.has_value() && anEmptySlot;
        })) {
        reach(kLaterStageEmptySlotWithTheFirstSeatedRow);
    }
    // A later stage's first step with the first slot's member Morphed and a slot empty, Esper Terra's sheet loaded
    // for the first slot by then: the empty slot is refreshed with the weapon byte that sheet leaves past the records.
    for (std::size_t step = 1; step < portSteps.size(); ++step) {
        const battle::BattleState& state = portSteps[step];
        bool anEmptySlot = false;
        for (int position = 1; position < battle::kPartySlots; ++position) {
            anEmptySlot = anEmptySlot || !state.at(battle::BattlerSlot::character(position)).actor;
        }
        if (state.finalBattleChain && state.formation != portSteps[step - 1].formation &&
            state.at(firstSlot).status.has(StatusId::MORPH) && anEmptySlot &&
            portLooks[step].members[0].sheetLoaded == CharacterGfxId::ESPER_TERRA) {
            reach(kLaterStageCarriedMorphRow);
            break;
        }
    }
    // What a step frame's work left below the records, from the byte each step records (PortBattle::steps), the
    // step after it and the looks: a run roll's byte; a damage-over-time action gained across the step with its
    // slot's byte; a member's menu opened across the step with the menu opening's byte; and the look the step frame
    // refreshed loaded anew, with the data bank the load saves.
    for (std::size_t step = 0; step + 1 < portSteps.size(); ++step) {
        const battle::BattleState& state = portSteps[step];
        const battle::BattleState& next = portSteps[step + 1];
        if (!state.actorLeftBelowTheRecords) {
            continue;
        }
        const std::uint8_t left = *state.actorLeftBelowTheRecords;
        if (left == battle::actorTheRunRollLeaves(state.version)) reach(kRunRollBelowTheRecordsRow);
        for (int index = 0; index < battle::kBattlerSlots; ++index) {
            const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(index);
            const auto damageOverTime = [](const std::deque<battle::Action>& list) {
                return std::count_if(list.begin(), list.end(), [](const battle::Action& action) {
                    return std::holds_alternative<battle::DamageOverTime>(action);
                });
            };
            if (damageOverTime(next.at(slot).counterActions) > damageOverTime(state.at(slot).counterActions) &&
                left == battle::actorADamageOverTimeActionLeaves(slot)) {
                reach(kDamageOverTimeBelowTheRecordsRow);
            }
        }
        bool aMenuOpened = false;
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
            aMenuOpened = aMenuOpened || (!state.at(slot).inBattleMenu && next.at(slot).inBattleMenu);
        }
        if (aMenuOpened && left == battle::actorAMenuOpeningLeaves(state.version)) {
            reach(kMenuOpeningBelowTheRecordsRow);
        }
        const std::size_t refreshed = portLooks[step].nextLookSlot;
        const std::optional<CharacterGfxId>& loaded = portLooks[step + 1].members[refreshed].sheetLoaded;
        const bool aSheetLoaded = loaded && loaded != portLooks[step].members[refreshed].sheetLoaded;
        if (aSheetLoaded && left == battle::kActorASheetLoadLeaves) {
            reach(kLookLoadBelowTheRecordsRow);
        }
    }
    // A look's load and a menu opening on the step's own frame: the step frame's refresh handed the battle the data
    // bank its load leaves (PortBattle::handedBelowTheRecords), and the byte the step records is the menu opening's,
    // whose pushes leave it over the load's. The hand is the load's own mark and the byte the opening's, so neither the
    // looks nor the menus are read: a load or an opening on a script's frames, across the step, shows in neither.
    const std::span<const std::optional<std::uint8_t>> handed = std::span(port.handedBelowTheRecords).first(compared);
    for (std::size_t step = 0; step < portSteps.size(); ++step) {
        if (handed[step] == battle::kActorASheetLoadLeaves &&
            portSteps[step].actorLeftBelowTheRecords == battle::actorAMenuOpeningLeaves(portSteps[step].version)) {
            reach(kLookLoadAndMenuOpeningOnOneFrameRow);
            break;
        }
    }
    // The background shown: a dance changing the battle's background, the one writer of BattleState::background in a
    // battle, with the background shown before it one the run a dance reads does not keep, or one it keeps, and with it
    // past the table; and a later final-battle stage whose first step holds a battle's background other than the
    // start's, which only a dance in a stage before leaves.
    bool changedTheShown = false;
    bool onAKeptOne = false;
    bool pastTheTable = false;
    bool stageAfterADance = false;
    for (std::size_t step = 1; step < portSteps.size(); ++step) {
        const battle::BattleState& before = portSteps[step - 1];
        const battle::BattleState& state = portSteps[step];
        if (state.finalBattleChain && state.formation != before.formation && state.formation != state.startingFormation &&
            state.background != scenario.start.start.background) {
            stageAfterADance = true;
        }
        if (state.background == before.background) {
            continue;
        }
        (danceKeepsBackground(before.danceKeptRun, before.backgroundShown) ? onAKeptOne : changedTheShown) = true;
        if (static_cast<std::size_t>(before.backgroundShown) >= kDanceKeptBackgroundCount) {
            pastTheTable = true;
        }
    }
    if (changedTheShown) reach(kDanceChangingTheBackgroundShownRow);
    if (onAKeptOne) reach(kDanceOnAKeptBackgroundRow);
    if (stageAfterADance) reach(kFinalStageAfterADanceRow);
    if (pastTheTable) reach(kDanceWithTheBackgroundShownPastTheTableRow);
    // R. Polarity's animation walking a party member to the other row: a script holding the attack shown by its command,
    // aimed at a party member it did not bounce off and that showed no shield block (InitAnim btlgfx_main.asm:25747-25767).
    const auto walksAPartyMember = [](const battle::BattleRequest& request) {
        const auto* script = std::get_if<battle::RunBattleScript>(&request);
        return script != nullptr &&
               std::any_of(script->commands.begin(), script->commands.end(), [](const battle::BattleScriptCommand& command) {
                   const auto* animation = std::get_if<battle::AttackAnimation>(&command);
                   const auto* what = animation != nullptr ? std::get_if<BattleCommandId>(&animation->what) : nullptr;
                   if (what == nullptr || *what == battle::kNothingShown ||
                       !animationWalksTheTargetsToTheOtherRow(animation->attack)) {
                       return false;
                   }
                   const battle::AttackAnimationParams& params = animation->params;
                   for (int position = 0; position < battle::kPartySlots; ++position) {
                       const battle::BattlerSlot member = battle::BattlerSlot::character(position);
                       if (params.targets.has(member) && !params.reflectedOff.has(member) &&
                           params.blocks[static_cast<std::size_t>(position)] != battle::BlockShown::Shield) {
                           return true;
                       }
                   }
                   return false;
               });
    };
    if (std::any_of(portRequests.begin(), portRequests.end(), walksAPartyMember)) {
        reach(kRPolarityWalksAPartyMemberRow);
    }
    // The party's escape, read from the cartridge's slots: a slot whose word becomes the escape's between two
    // steps, its attack the escape job's offset or a party slot's.
    bool byTheJob = false;
    bool byAMember = false;
    const std::vector<CartridgeStep>& steps = check.cartridge.steps;
    for (std::size_t step = 1; step < steps.size(); ++step) {
        for (std::uint32_t slot = 0; slot < cartridge::cells::kActionSlots; ++slot) {
            const std::size_t at = cartridge::cells::kActionCommand + slot * 2 - cartridge::cells::kWorkRam;
            const bool same = steps[step].cells[at] == steps[step - 1].cells[at] &&
                              steps[step].cells[at + 1] == steps[step - 1].cells[at + 1];
            if (same || steps[step].cells[at] != kPartyEscapeCommand) {
                continue;
            }
            const std::uint8_t attack = steps[step].cells[at + 1];
            byTheJob = byTheJob || attack == battle::kEscapeJobOffset;
            byAMember = byAMember || (attack < kPartySlotOffsetsEnd && attack % 2 == 0);
        }
    }
    if (byTheJob) reach(kEscapeJobRow);
    if (byAMember) reach(kEscapeMemberRow);
    if (handedOver) {
        reach(handedOver->where == battle::PastATable::LevelUpBonus ? kLevelUpBonusPastTheTableRow
                                                                    : kCommandPastTheTableRow);
        for (const std::string_view course : handedCourseRows(check.cartridge)) {
            reached.push_back(course);
        }
        return reached;
    }
    if (!port.result) {
        return reached;
    }
    if (port.result->shadowLeftParty) reach(kShadowRow);
    // A seat no record holds taken from the party at the end, through its record index: Shadow walking off, or a
    // member the write-back removes.
    const battle::BattleState& closed = port.closed ? *port.closed : port.steps.back();
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        const battle::Battler& member = first.at(slot);
        const bool shadowLeft = port.result->shadowLeftParty && member.actor == CharacterPropId::SHADOW;
        if (member.actor && !member.record && (shadowLeft || closed.takenFromTheParty.has(slot))) {
            reach(kSeatTakenFromThePartyRow);
            break;
        }
    }
    const battle::BattleOutcome& outcome = port.result->outcome;
    if (std::holds_alternative<battle::BattleWon>(outcome)) {
        reach(kWonRow);
        // A win with a seat no record holds: what the game keeps of that seat is written through the record
        // for no record, in the first slot's sheet.
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::Battler& member = first.at(battle::BattlerSlot::character(position));
            if (member.actor && !member.record) {
                reach(kWinWithASeatNoRecordHoldsRow);
                break;
            }
        }
        // The fanfare off by the formation's flag, or because Shadow has just left.
        if (getFormationAux(closed.formation).fanfareDisabled() || closed.noVictoryFanfare) {
            reach(kFanfareOffWinRow);
        }
        // A fallen monster slot holding no monster, which a formation change leaves: the drop reads its item past
        // the item table. The drop takes a slot Wounded, Petrified or a Zombie (WinBattle :15482-15484).
        for (int position = 0; position < battle::kMonsterSlots; ++position) {
            const battle::Battler& slot = closed.at(battle::BattlerSlot::monster(position));
            if (!slot.monster && slot.status.hasAny(battle::kFallen)) {
                reach(kDropPastTheTableRow);
                break;
            }
        }
    } else if (std::holds_alternative<battle::BattleLost>(outcome)) {
        reach(kLostRow);
    } else {
        const battle::BattleEndReason reason = std::get<battle::BattleEnded>(outcome).reason;
        if (reason == battle::BattleEndReason::TimerExpired) {
            reach(kCountdownRow);
        } else if (reason == battle::BattleEndReason::RanOutOfTime && scenario.model.runButtonsHeldFrom) {
            reach(kFledRow);
        } else if (reason != battle::BattleEndReason::FinalBattleNextStage) {
            reach(kOtherEndingRow);
        }
    }
    return reached;
}

LoopStep loopStepOf(PortBattle port, std::size_t step, std::uint8_t byteAboveRngPosition) {
    // A step's own frame begins at the interrupt's byte below the records; the routine checks lay the frame's work
    // themselves.
    port.steps[step].actorLeftBelowTheRecords.reset();
    return LoopStep{.state = std::move(port.steps[step]), .byteAboveRngPosition = byteAboveRngPosition};
}

LoopStep drawLoopStep(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                      BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    while (true) {
        const BattleScenario scenario = drawBattleScenario(rng, text, sprites, noDanceBackground, cartridge);
        PortBattle port = portBattle(scenario, text, sprites, characterSheetsOf(cartridge));
        if (port.steps.empty()) {
            continue;
        }
        const auto step = static_cast<std::size_t>(rng() % port.steps.size());
        return loopStepOf(std::move(port), step, scenario.start.byteAboveRngPosition);
    }
}

std::optional<LoopStep> drawLaterFinalStageStep(std::mt19937& rng, const TextCorpus& text,
                                                const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                                const assets::HiRomImage& cartridge) {
    for (int tried = 0; tried < kAimTries; ++tried) {
        const AimedBattle drawn =
            drawAimedBattleScenario(rng, text, sprites, noDanceBackground, cartridge, BattleAim::FinalStageScrolledOn);
        if (!drawn.reached) {
            continue;
        }
        PortBattle port = portBattle(drawn.scenario, text, sprites, characterSheetsOf(cartridge));
        std::vector<std::size_t> later;
        for (std::size_t step = 0; step < port.steps.size(); ++step) {
            const battle::BattleState& state = port.steps[step];
            bool anEmptySlot = false;
            for (int position = 0; position < battle::kPartySlots; ++position) {
                anEmptySlot = anEmptySlot || !state.at(battle::BattlerSlot::character(position)).actor;
            }
            if (state.finalBattleChain && state.formation != state.startingFormation && anEmptySlot) {
                later.push_back(step);
            }
        }
        if (later.empty()) {
            continue;
        }
        const std::size_t step = later[rng() % later.size()];
        return loopStepOf(std::move(port), step, drawn.scenario.start.byteAboveRngPosition);
    }
    return std::nullopt;
}

}  // namespace ostinato::trace
