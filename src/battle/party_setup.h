// The party's side of a battle's start: who stands in the four party slots, and each party
// member's battle stats, statuses, commands and spells, worked out from their record and their
// equipment.
//
// A battle start runs these in order (with the battle's own setup between them):
//
//     const BattlerSet fromSetup = placeParty(state, {.fighters = CurrentParty{}, .scriptedSetup = setup});
//     loadParty(state, fromSetup, party.playTimeAtLastSave);
//     loadBattleInventory(state);   // battle/battle_inventory.h
//     loadKnownSkills(state);
//
// and during the battle, after the Item menu, a status or a broken weapon asks for what a party member
// holds to be worked out again, the battle loop calls applyEquipmentChanges().
//
// The rules, and the line in the original each comes from, are in docs/contracts/battle_core.md.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>

#include "battle/battle_state.h"
#include "battle/max_boost.h"
#include "battle/past_the_records.h"
#include "battle/record_index.h"
#include "data/char_ai.h"
#include "data/character.h"
#include "game/character_record.h"
#include "ostinato/char_ai_id.h"
#include "ostinato/character_prop_id.h"

namespace ostinato::battle {

class ActionExecutor;

// A character's stats with everything they have equipped.
struct DerivedStats {
    // Clamped to 0-255, except vigor, which a Hyper Wrist raises by half again after the clamp.
    int vigor = 0;
    int speed = 0;
    int stamina = 0;
    int magicPower = 0;
    int evade = 0;          // the evade rating, 0-255
    int magicBlock = 0;
    std::uint8_t defense = 0;
    std::uint8_t magicDefense = 0;

    Hand weaponHand;
    Hand shieldHand;
    bool twoWeapons = false;  // a weapon in each hand
    ItemId armor = ItemId::EMPTY;
    std::array<ItemId, 2> relics{ItemId::EMPTY, ItemId::EMPTY};

    ElementSet elementsAbsorbed;
    ElementSet elementsNullified;
    ElementSet elementsWeak;
    ElementSet elementsHalved;
    StatusSet protection;          // the statuses the equipment protects against
    StatusSet equipmentStatuses;   // the statuses the equipment keeps on its wearer
    RelicEffect1Set relicEffects1;
    RelicEffect2Set relicEffects2;
    RelicEffect3Set relicEffects3;
    RelicEffect4Set relicEffects4;
    RelicEffect5Set relicEffects5;
    FieldEffectSet fieldEffects;   // the field effects of every piece worn, which the battle ORs into the field's
    BlockGraphicSet physicalBlockGraphics;
    BlockGraphicSet magicBlockGraphics;
    std::uint8_t runFactor = 0;    // 2-5: the most one escape attempt can add

    MaxBoost hpBoost = MaxBoost::None;
    MaxBoost mpBoost = MaxBoost::None;
};

// The stats the character in `record` fights with, from their base battle properties, their own
// stats and their six equipment slots. The first form takes the properties of the record's actor from
// `properties`, as the battle reads them for any actor byte (BattleState::characterProperties); the
// second from the port's own table, for an actor of the sixty-four the table holds.
DerivedStats deriveEquipment(const game::CharacterRecord& record, const CharacterBaseStats& properties);
DerivedStats deriveEquipment(const game::CharacterRecord& record);

// Give the party member in `slot` the stats in `stats`.
void applyDerivedStats(BattleState& state, BattlerSlot slot, const DerivedStats& stats);

// An evade or magic-block rating as the hit check reads it (Battler::evadeFactor): 255 for a
// rating of 0, 256 less twice the rating up to 127, and 1 from 128 on.
std::uint8_t hitCheckFactor(int rating);

// A battler that cannot be given Dead is protected from instant death instead, and Dead becomes
// a status that can be put on it; a battler that nullifies poison cannot be poisoned. Party members
// and monsters both get this once their immunities are set.
void applyDeathAndPoisonImmunity(Battler& battler);

// Narrow which statuses can be put on the battler in `slot`: not Float while its equipment keeps
// Float on, not Morph with a permanent morph, not any of Silence, Berserk, Confuse, Sap, Regen,
// Slow, Haste, Shell, Protect and Reflect its equipment keeps on it; and Regen and Sap, like Slow
// and Haste, either both or neither. Nothing here makes a status possible again.
void refreshStatusImmunity(BattleState& state, BattlerSlot slot);

// Who stands in the party slots.

// The party the player controls, in the slots it is lined up in.
struct CurrentParty {};

// A colosseum match: one fighter in the first slot.
struct ColosseumFighter {
    CharacterPropId fighter = CharacterPropId::TERRA;
};

// A stage of the final battle: the fighters still standing from the stage before, by slot (all
// empty for the first stage). An empty slot takes the next character waiting in
// BattleState::finalBattleReserve.
struct FinalBattleStage {
    std::array<std::optional<CharacterPropId>, 4> standing{};
};

struct PartyLineup {
    std::variant<CurrentParty, ColosseumFighter, FinalBattleStage> fighters;

    // A scripted battle (CharAI) the formation stages: its characters take the slot of the party
    // member they match, or an empty one.
    std::optional<CharAiId> scriptedSetup;
};

// Fill the four party slots: each party member's actor, record, graphics, row, presence, which
// side it fights on, and the items it may hold. A Veldt battle may stage Gau's return
// (FieldBattleFlags::gauMayAppear() in BattleState::fieldFlags, which this clears when Gau cannot come
// back now). Returns the
// party slots a scripted setup or a colosseum match filled; loadParty() heals those characters to
// full.
BattlerSet placeParty(BattleState& state, const PartyLineup& lineup);

// The scripted setup a battle runs with: Gau's return (CharAiId::GAU_VELDT) when the current party
// fights and Gau may appear, else the formation's own, if it has one. placeParty() stages it; the
// battle's opening reads which monsters it leaves in reach.
std::optional<CharAiId> setupInForce(const BattleState& state, const PartyLineup& lineup);

// How a scripted setup's cast entries meet the party slots as the presentation shows them, by the setup's own
// walk:
//
//   - when the setup hides the party, cast entry n goes to party slot n, an unused entry to none;
//   - otherwise each cast entry in turn goes to the first slot whose member a record holds (Battler::record)
//     and whose actor is the entry's character, until the first unused entry, which ends the walk; an entry
//     no such slot holds goes nowhere, and so does every entry for a seat no record holds.
//
// An entry that goes to a slot shows it as an enemy if the entry is one, the last such entry's slot standing,
// and shows it out of the party if the entry is not in the party. The slot stands on the entry's place when
// the entry gives one (CharAiSlot::x not $FF); a later entry for the same slot with no place leaves an
// earlier one's.
struct MatchedCast {
    // The entry, by index into CharAiSetup::slots, whose place the party slot stands on, or with no place the
    // entry last matched to it; empty for a slot no entry went to.
    std::array<std::optional<std::size_t>, kPartySlots> entryOfSlot{};
    std::optional<BattlerSlot> shownAsAnEnemy;
    BattlerSet shownOutOfTheParty;
};

// `setup`'s cast walked over the party slots of `state` as it stands (the actors and records placeParty()
// seated). Takes the setup's record, so a setup the table does not hold can be walked.
//
//     const MatchedCast cast = matchTheCast(state, charAiSetup(*state.scriptedSetup));
//     if (const auto entry = cast.entryOfSlot[slot]) { /* the slot stands on that entry's place */ }
MatchedCast matchTheCast(const BattleState& state, const CharAiSetup& setup);

// Work out the scene, how the presentation shows the party, as a battle or a later final-battle stage starts, and
// keep it in `state` until the next stage: a formation change leaves it as it is.
//
//   - BattleState::slotsShownInTheParty and slotShownAsAnEnemy: the setup in force's matched cast (matchTheCast()),
//     with every slot whose member a record holds as Kefka's last form shown out of the party too, setup or none;
//   - BattleState::castPlaces: the place each matched entry that gives one stands its slot on, twice the entry's x
//     past kCastAngleBase as the angle and twice its y;
//   - BattleState::partyLinesHidden: the hidden-names flag of the setup in force, or of the formation's own setup
//     byte when none is in force;
//   - BattleState::backgroundShown: the setup's background when it names one, else left as the caller laid it — the
//     battle's background at the opening, the stage before's stepped by one at a later stage.
//
//     state.scriptedSetup = setupInForce(state, lineup);
//     state.backgroundShown = start.background;
//     showTheParty(state);
//     layOutParty(state);  // the cast stands on state.castPlaces
void showTheParty(BattleState& state);

// Load every placed party member: the party's spell list, then for each, their equipment, HP, MP
// and statuses, their own spell list and their battle commands. Each member's equipment is worked out
// through the place their record index reaches (battle/record_index.h), the boosts written back there, and
// the rest is loaded through the record BattleState::recordOf() names. `belowTheFirst` is the record below
// the first as the start reads it, for a member whose record index is none
// (recordBelowTheFirstAtTheStart()).
void loadParty(BattleState& state, BattlerSet joinedFromSetup, game::PlayTime savedPlayTime,
               const RecordBelowTheFirst& belowTheFirst = {});

// The party member in `slot` takes their HP, MP, level and lasting statuses from their record, their
// maximum HP and MP raised by the boosts the record keeps (game::CharacterRecord::maxHpBoost and
// maxMpBoost, which the member's equipment refresh writes); `joinedFromSetup` heals them to full.
void loadPartyMember(BattleState& state, BattlerSlot slot, bool joinedFromSetup);

// Build the party member in `slot`'s battle command menu from their record.
void buildCommandList(BattleState& state, BattlerSlot slot);

// Work out again every party slot whose equipment-change flag is not zero (BattleState::equipmentChangeFlags),
// from the fourth slot to the first, zeroing each flag read. Each such slot, whoever is in it, stores its two
// hands' items and its first status byte into the record it is loaded through (BattleState::recordOf(): the
// member's record, or the record past the records for a seat no record holds and for an empty slot), and is
// refreshed through the place its record index reaches (RecordIndex::refreshRecordPlace()) — for an index of
// none, the record below the first as a loop step leaves it (recordBelowTheFirstAtALoopStep()), or, when
// `atTheWrapUp` names the call that reached the battle's wrap-up, as that call leaves it
// (recordBelowTheFirstAtTheWrapUp()); either way its actor is BattleState::actorLeftBelowTheRecords when the
// frame's work left one. The refresh writes the place's boosts, the slot's battle stats, the last attack's level,
// attacker stat and physical flag, the slot's command rows and the statuses it can be given, and marks its menu
// to be drawn again (BattleState::menusToRefresh). An empty slot at a final-battle stage after the first is
// refreshed so, since that stage starts with every flag set:
//
//     BattleState next = startNextFinalBattleStage(finished, writeBack(finished), start, text, sprites, executor);
//     applyEquipmentChanges(next, executor);  // the stage's first step
//     // next.lastAttackLevel: the empty slot's shield hand's hit rate if it was refreshed last
//
// Throws std::runtime_error when a slot whose index is none is refreshed on a version whose call sites have no
// known place (the Japanese cartridge).
void applyEquipmentChanges(BattleState& state, ActionExecutor& executor,
                           std::optional<WrapUpCaller> atTheWrapUp = std::nullopt);

// Ask for the party member in `slot`'s equipment to be worked out again, as Imp going on or coming off
// and Rage coming off do: one is added to the slot's flag and the byte above it as one sixteen-bit
// number. A flag at $FF goes to 0 and carries one into the next slot's flag, or, from the fourth slot,
// into BattleState::menuWindowDesign. In a fight the flags stay small and nothing carries; at a
// final-battle stage's start every flag stands at $FF, so a party member put in Imp there is not
// refreshed at the stage's first step, nor the party member in the next slot.
void statusChangeAsksForEquipmentRefresh(BattleState& state, BattlerSlot slot);

// Ask for the party member in `slot`'s equipment to be worked out again as an Ogre Nix breaking does:
// one is added to the slot's flag alone, wrapping at $FF with nothing carried.
void brokenWeaponAsksForEquipmentRefresh(BattleState& state, BattlerSlot slot);

}  // namespace ostinato::battle
