#include "battle/party_setup.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>

#include "battle/action_executor.h"
#include "battle/battle_layout.h"
#include "data/battle_commands.h"
#include "data/battle_tables.h"
#include "data/char_ai.h"
#include "data/character.h"
#include "data/formations.h"
#include "data/item_properties.h"

namespace ostinato::battle {

namespace {

constexpr int kStatMax = 255;
using game::kMaxHp;
using game::kMaxMp;

// The fourteen playable characters, Terra to Umaro, each have a bit of an item's equippable-by
// mask of their own.
constexpr int kCharactersWithEquipBits = 14;

// A character's run-factor trait (0-3) gives the most one escape attempt can add: 5 down to 2.
constexpr int kLeastRunFactor = 2;
constexpr int kLargestRunTrait = 3;

// A scripted setup's characters follow the second block of AI scripts.
constexpr std::uint16_t kCharacterAiScripts = 256;
constexpr std::uint8_t kNoAiScript = 0xFF;

// The record status bits a character a scripted setup brings in keeps.
constexpr StatusSet kStatusesKeptWhenJoining =
    StatusSet::of(StatusId::BLIND, StatusId::POISON, StatusId::MAGITEK, StatusId::IMP);

// The statuses the record carries between battles.
constexpr StatusSet kRecordStatuses =
    StatusSet::of(StatusId::BLIND, StatusId::ZOMBIE, StatusId::POISON, StatusId::MAGITEK, StatusId::INVISIBLE,
                  StatusId::IMP, StatusId::PETRIFY, StatusId::DEAD, StatusId::INTERCEPTOR, StatusId::FLOAT);

// The first eight statuses: the ones the battle hands back to the record when equipment changes.
constexpr StatusSet kFirstStatusByte =
    StatusSet::of(StatusId::BLIND, StatusId::ZOMBIE, StatusId::POISON, StatusId::MAGITEK, StatusId::INVISIBLE,
                  StatusId::IMP, StatusId::PETRIFY, StatusId::DEAD);

// Equipment that keeps one of these on its wearer also stops it being put on.
constexpr StatusSet kEquipmentHeldStatuses =
    StatusSet::of(StatusId::SILENCE, StatusId::BERSERK, StatusId::CONFUSE, StatusId::SAP, StatusId::REGEN,
                  StatusId::SLOW, StatusId::HASTE, StatusId::SHELL, StatusId::PROTECT, StatusId::REFLECT);

std::uint8_t saturatingAdd(std::uint8_t a, std::uint8_t b) {
    return static_cast<std::uint8_t>(std::min(kStatMax, a + b));
}

int clampStat(int value) { return std::clamp(value, 0, kStatMax); }

StatusSet unionOf(StatusSet a, const StatusSet& b) {
    for (std::size_t i = 0; i < a.bytes.size(); ++i) {
        a.bytes[i] = static_cast<std::uint8_t>(a.bytes[i] | b.bytes[i]);
    }
    return a;
}

StatusSet intersectionOf(StatusSet a, const StatusSet& b) {
    for (std::size_t i = 0; i < a.bytes.size(); ++i) {
        a.bytes[i] = static_cast<std::uint8_t>(a.bytes[i] & b.bytes[i]);
    }
    return a;
}

// `to` takes `from`'s statuses among `which`, keeping its own others.
StatusSet replaceStatuses(const StatusSet& to, const StatusSet& from, const StatusSet& which) {
    return unionOf(to.without(which), intersectionOf(from, which));
}

ElementSet unionOf(ElementSet a, ElementSet b) { return ElementSet{static_cast<std::uint8_t>(a.bits | b.bits)}; }

template <typename Flags>
Flags unionOf(Flags a, Flags b) {
    return Flags{static_cast<std::uint8_t>(a.bits | b.bits)};
}

// The status bytes of an item record, as statuses of the whole status space. An item's third
// status byte grants Float with its first bit; there is no other way for an item to give Float.
StatusSet statusesOf(Status1Set first) { return StatusSet{{first.bits, 0, 0, 0}}; }
StatusSet statusesOf(Status2Set second) { return StatusSet{{0, second.bits, 0, 0}}; }
StatusSet statusesOf(Status3Set third) {
    StatusSet result{{0, 0, third.bits, 0}};
    if (result.has(StatusId::DANCE)) {
        result.clear(StatusId::DANCE);
        result.set(StatusId::FLOAT);
    }
    return result;
}

enum class HandContents : std::uint8_t {
    Other,    // a shield, or anything that is not a weapon
    Weapon,
    BareHand,
};

MaxBoost boostFrom(RelicEffect1Set effects, RelicEffect1 plus50, RelicEffect1 plus25, RelicEffect1 plus12Point5) {
    if (effects.has(plus50)) return MaxBoost::Plus50Percent;
    if (effects.has(plus25)) return MaxBoost::Plus25Percent;
    if (effects.has(plus12Point5)) return MaxBoost::Plus12Point5Percent;
    return MaxBoost::None;
}

// What one equipped item adds. `slot` is its place in CharacterRecord::equipment().
void addItem(DerivedStats& stats, std::array<HandContents, 2>& hands, ItemId item, std::size_t slot, bool imp) {
    const ItemProperties& properties = getItemProperties(item);

    stats.protection = unionOf(stats.protection, unionOf(statusesOf(properties.status1Protection),
                                                         statusesOf(properties.status2Protection)));
    stats.equipmentStatuses = unionOf(stats.equipmentStatuses, statusesOf(properties.status3Granted));
    stats.relicEffects1 = unionOf(stats.relicEffects1, properties.relicEffects1);
    stats.relicEffects2 = unionOf(stats.relicEffects2, properties.relicEffects2);
    stats.relicEffects3 = unionOf(stats.relicEffects3, properties.relicEffects3);
    stats.relicEffects4 = unionOf(stats.relicEffects4, properties.relicEffects4);
    stats.relicEffects5 = unionOf(stats.relicEffects5, properties.relicEffects5);
    stats.fieldEffects = unionOf(stats.fieldEffects, properties.fieldEffects);

    stats.vigor += properties.vigorSpeed.first();
    stats.speed += properties.vigorSpeed.second();
    stats.stamina += properties.staminaMagicPower.first();
    stats.magicPower += properties.staminaMagicPower.second();
    stats.evade += equipEvadeBoost(properties.evadeMagicBlock.evadeIndex());
    stats.magicBlock += equipEvadeBoost(properties.evadeMagicBlock.mblockIndex());

    // Imp gear works only on an Imp, and other gear only on someone who is not: worn the wrong
    // way round, its power counts as 1.
    const bool fits = properties.equippableBy.impGear() == imp;
    const std::uint8_t power = fits ? properties.power : 1;

    if (properties.typeAndUsage.type() != ItemType::WEAPON) {
        stats.equipmentStatuses = unionOf(stats.equipmentStatuses, statusesOf(properties.status2Set));
        stats.elementsHalved = unionOf(stats.elementsHalved, properties.element);
        stats.elementsWeak = unionOf(stats.elementsWeak, properties.elementsWeak);
        stats.elementsAbsorbed = unionOf(stats.elementsAbsorbed, properties.elementsAbsorbed);
        stats.elementsNullified = unionOf(stats.elementsNullified, properties.elementsNullified);
        stats.defense = saturatingAdd(stats.defense, power);
        stats.magicDefense = saturatingAdd(stats.magicDefense, properties.hitRateOrDefense);
    } else if (slot < hands.size()) {
        // A weapon, or a bare hand, in one of the two hands.
        hands[slot] = item == ItemId::EMPTY ? HandContents::BareHand : HandContents::Weapon;
        Hand& hand = slot == 0 ? stats.weaponHand : stats.shieldHand;
        hand.element = properties.element;
        hand.battlePower = saturatingAdd(hand.battlePower, power);
        hand.hitRate = properties.hitRateOrDefense;
        hand.spellCast = properties.spellCast;
        hand.weaponFlags = properties.weaponFlags;
    }

    // An item that raises magic damage gives the single effect; a second one gives the double.
    if (stats.relicEffects1.has(RelicEffect1::RAISE_MAGIC_DAMAGE)) {
        stats.relicEffects1.clear(RelicEffect1::RAISE_MAGIC_DAMAGE);
        if (stats.relicEffects3.has(RelicEffect3::RAISE_MAGIC_DAMAGE)) {
            stats.relicEffects1.set(RelicEffect1::RAISE_MAGIC_DAMAGE);
        }
        stats.relicEffects3.set(RelicEffect3::RAISE_MAGIC_DAMAGE);
    }

    const ItemSpecialEffect block = properties.specialEffect;
    if (slot == 0) stats.weaponHand.blockEffect = block;
    if (slot == 1) stats.shieldHand.blockEffect = block;
    if (block.blocksPhysical()) stats.physicalBlockGraphics.add(block.blockGraphic());
    if (block.blocksMagic()) stats.magicBlockGraphics.add(block.blockGraphic());
}

void loseTwoHanded(DerivedStats& stats) {
    stats.weaponHand.weaponFlags.clear(WeaponFlags::TWO_HAND);
    stats.shieldHand.weaponFlags.clear(WeaponFlags::TWO_HAND);
}

// Which hand attacks, given what each holds.
void settleHands(DerivedStats& stats, const std::array<HandContents, 2>& hands) {
    const HandContents weaponSlot = hands[0];
    const HandContents shieldSlot = hands[1];
    if (weaponSlot == HandContents::Weapon && shieldSlot == HandContents::Weapon) {
        stats.twoWeapons = true;
        loseTwoHanded(stats);
    } else if (weaponSlot == HandContents::Other && shieldSlot != HandContents::Other) {
        loseTwoHanded(stats);
        stats.weaponHand.battlePower = 0;
    } else if (weaponSlot == HandContents::BareHand && shieldSlot == HandContents::Weapon) {
        stats.weaponHand.battlePower = 0;
    } else if (weaponSlot == HandContents::Weapon && shieldSlot == HandContents::BareHand) {
        stats.shieldHand.battlePower = 0;
    } else if (weaponSlot != HandContents::Other) {
        // A weapon or a bare hand with a shield, or two bare hands.
        loseTwoHanded(stats);
        stats.shieldHand.battlePower = 0;
    }
}

RelicEffect2 relicSwapFlag(BattleCommandId from) {
    switch (from) {
        case BattleCommandId::FIGHT: return RelicEffect2::FIGHT_TO_JUMP;
        case BattleCommandId::MAGIC: return RelicEffect2::MAGIC_TO_X_MAGIC;
        case BattleCommandId::SKETCH: return RelicEffect2::SKETCH_TO_CONTROL;
        case BattleCommandId::SLOT: return RelicEffect2::SLOT_TO_GP_RAIN;
        default: return RelicEffect2::STEAL_TO_CAPTURE;
    }
}

// --- placing the party ---------------------------------------------------------------------------

// Who a party slot holds while the party is being placed.
struct Placement {
    CharacterPropId actor = CharacterPropId::TERRA;
    bool notInParty = false;
    bool enemy = false;
    std::optional<CharacterGfxId> graphics;  // a scripted setup's sprite in place of the record's
    std::optional<std::uint16_t> aiScript;

    // A plain party member, as a scripted setup matches them.
    bool isPlain(CharacterPropId other) const { return !notInParty && !enemy && actor == other; }
};

using Placements = std::array<std::optional<Placement>, kPartySlots>;

Placements currentParty(BattleState& state) {
    Placements placed{};
    int partySize = 0;
    for (std::size_t record = game::kCharacterRecords; record-- > 0;) {
        const game::PartyMembership& member = state.party.membership[record];
        if (member.party != state.party.currentParty) {
            continue;
        }
        ++partySize;
        placed[member.slot] = Placement{.actor = state.party.characters[record].actor};
    }
    // Gau can only come back from the Veldt to a party with room for him, when he has not already
    // joined, and when the battle leaves the last monster slot empty.
    const bool lastMonsterSlotUsed = !getFormation(state.formation).slotEmpty(kMonsterSlots - 1);
    if (state.gauRecruited || lastMonsterSlotUsed || partySize >= kPartySlots) {
        state.fieldFlags.clearGauMayAppear();
    }
    return placed;
}

Placements finalBattleParty(BattleState& state, const FinalBattleStage& stage) {
    Placements placed{};
    for (int slot = 0; slot < kPartySlots; ++slot) {
        if (stage.standing[slot]) {
            placed[slot] = Placement{.actor = *stage.standing[slot]};
        } else if (!state.finalBattleReserve.empty()) {
            const std::size_t record = state.finalBattleReserve.front();
            state.finalBattleReserve.pop_front();
            placed[slot] = Placement{.actor = state.party.characters[record].actor};
        }
    }
    return placed;
}

void stageScriptedSetup(Placements& placed, BattlerSet& fromSetup, CharAiId id) {
    const CharAiSetup& setup = charAiSetup(id);
    if (setup.flags.hidesPartyCharacters()) {
        placed = Placements{};
    }
    for (const CharAiSlot& cast : setup.slots) {
        if (cast.isEmpty()) {
            continue;
        }
        const CharacterPropId actor = cast.character.characterProperties();
        auto at = std::find_if(placed.begin(), placed.end(),
                               [&](const std::optional<Placement>& p) { return p && p->isPlain(actor); });
        if (at == placed.end()) {
            at = std::find_if(placed.begin(), placed.end(), [](const std::optional<Placement>& p) { return !p; });
        }
        if (at == placed.end()) {
            continue;  // every slot is taken: this character sits the battle out
        }
        const int slot = static_cast<int>(at - placed.begin());
        fromSetup.add(BattlerSlot::character(slot));
        *at = Placement{
            .actor = actor,
            .notInParty = cast.character.isNotInParty(),
            .enemy = cast.character.isEnemy(),
            .graphics = cast.graphics.usesCharacterDefault() ? std::nullopt
                                                              : std::optional<CharacterGfxId>(cast.graphics.id()),
            .aiScript = cast.aiScript == kNoAiScript
                            ? std::nullopt
                            : std::optional<std::uint16_t>(kCharacterAiScripts + cast.aiScript),
        };
    }
}

// The equippable-by bits a character's items must share. A character beyond the fourteen with a
// bit of their own (Banon, Leo, the ghosts and the other guests) gets the last two letters of
// their name instead.
EquipPermissions equipBitsFor(const game::CharacterRecord& record) {
    const int actor = static_cast<int>(record.actor);
    if (actor < kCharactersWithEquipBits) {
        const auto bits = static_cast<std::uint16_t>(1u << actor);
        return EquipPermissions{static_cast<std::uint8_t>(bits & 0xFF), static_cast<std::uint8_t>(bits >> 8)};
    }
    // LEGACY VERBATIM (docs/Bugs.md): the original takes the word it last read, the name's fifth
    // and sixth letters.
    return EquipPermissions{record.name[4], record.name[5]};
}

void seat(BattleState& state, BattlerSlot slot, const Placement& placement) {
    Battler& battler = state.at(slot);
    battler.present = !placement.notInParty;
    battler.actsAsEnemy = placement.enemy;
    battler.actor = placement.actor;
    if (placement.aiScript) {
        battler.aiScript = placement.aiScript;
        battler.aiTakesTurns = true;
    }
    // The record index starts as the setup's graphics byte, or none, and a record that holds the actor
    // replaces it (InitParty :7827-7833, :7875-7878). The member's graphics are written from that record
    // alone (:7880-7887): a seat no record holds keeps none.
    battler.recordIndex =
        placement.graphics ? RecordIndex::ofSetupGraphics(*placement.graphics) : RecordIndex::none();
    for (std::size_t index = game::kCharacterRecords; index-- > 0;) {
        const game::CharacterRecord& record = state.party.characters[index];
        if (record.actor != placement.actor) {
            continue;
        }
        battler.backRow = state.party.membership[index].backRow;
        battler.record = index;
        battler.recordIndex = RecordIndex::ofRecord(index);
        battler.graphics = placement.graphics.value_or(record.graphics);
        battler.equipsAs = equipBitsFor(record);
    }
}

// An equipment refresh writes the boosts the equipment gives into the record it refreshes through, in the
// top two bits of the record's maximum HP and maximum MP (UpdateEquip :2349-2362, CheckHPBoost :2456-2472):
// a battle loads the maxima raised by them (CalcMaxHPMP :6669-6712).
void keepTheBoosts(game::CharacterRecord& record, const DerivedStats& stats) {
    record.maxHpBoost = stats.hpBoost;
    record.maxMpBoost = stats.mpBoost;
}

// A maximum's high byte with its top two bits replaced by the two a record keeps for `boost`: the refresh
// keeps the low six bits (UpdateEquip :2349-2362).
std::uint8_t withTheBoost(std::uint8_t highByte, MaxBoost boost) {
    constexpr std::uint8_t kMaximumsBitsInTheHighByte = 0x3F;
    constexpr int kBoostBitsPlace = 6;
    return static_cast<std::uint8_t>((highByte & kMaximumsBitsInTheHighByte) |
                                     game::topBitsOfARecordsMaximum(boost) << kBoostBitsPlace);
}

// What an equipment refresh through `place` reads, as a record holding those bytes in the fields the refresh
// reads them as: the actor, the four stats, the first status byte and the six pieces of equipment
// (UpdateEquip :2311-2348). A run of inventory item ids gives record byte n from item id n.
game::CharacterRecord recordAtTheRefreshPlace(const BattleState& state, const RefreshRecordPlace& place,
                                              const RecordBelowTheFirst& belowTheFirst) {
    if (const auto* at = std::get_if<CharacterRecordAt>(&place)) {
        return state.party.characters[at->record];
    }
    game::CharacterRecord record;
    if (const auto* items = std::get_if<InventoryItemIdsFrom>(&place)) {
        const auto byte = [&](game::RecordByte field) {
            return static_cast<std::uint8_t>(state.party.inventory[items->slot + static_cast<std::size_t>(field)].item);
        };
        const auto item = [&](game::RecordByte field) { return static_cast<ItemId>(byte(field)); };
        record.actor = static_cast<CharacterPropId>(byte(game::RecordByte::Actor));
        record.vigor = byte(game::RecordByte::Vigor);
        record.speed = byte(game::RecordByte::Speed);
        record.stamina = byte(game::RecordByte::Stamina);
        record.magicPower = byte(game::RecordByte::MagicPower);
        record.status.bytes[0] = byte(game::RecordByte::FirstStatus);
        record.weapon = item(game::RecordByte::Weapon);
        record.shield = item(game::RecordByte::Shield);
        record.helmet = item(game::RecordByte::Helmet);
        record.armor = item(game::RecordByte::Armor);
        record.relic1 = item(game::RecordByte::Relic1);
        record.relic2 = item(game::RecordByte::Relic2);
        return record;
    }
    record.actor = static_cast<CharacterPropId>(belowTheFirst.actor);
    record.vigor = belowTheFirst.vigor;
    record.speed = belowTheFirst.speed;
    record.stamina = belowTheFirst.stamina;
    record.magicPower = belowTheFirst.magicPower;
    record.status.bytes[0] = belowTheFirst.status1;
    record.weapon = state.pastTheRecords.weaponBelowTheFirst;
    record.shield = belowTheFirst.shield;
    record.helmet = belowTheFirst.helmet;
    record.armor = belowTheFirst.armor;
    record.relic1 = belowTheFirst.relic1;
    record.relic2 = belowTheFirst.relic2;
    return record;
}

// The refresh's two boosts written into the place it read, in the top two bits of the maxima's high bytes: a
// record's boosts, the two inventory item ids at those bytes (their quantities untouched), or the two bytes of
// the record below the first past the records.
void writeTheBoosts(BattleState& state, const RefreshRecordPlace& place, const DerivedStats& stats) {
    if (const auto* at = std::get_if<CharacterRecordAt>(&place)) {
        keepTheBoosts(state.party.characters[at->record], stats);
        return;
    }
    if (const auto* items = std::get_if<InventoryItemIdsFrom>(&place)) {
        const auto boost = [&](game::RecordByte field, MaxBoost with) {
            ItemId& item = state.party.inventory[items->slot + static_cast<std::size_t>(field)].item;
            item = static_cast<ItemId>(withTheBoost(static_cast<std::uint8_t>(item), with));
        };
        boost(game::RecordByte::MaxHpHighByte, stats.hpBoost);
        boost(game::RecordByte::MaxMpHighByte, stats.mpBoost);
        return;
    }
    PastTheRecords& past = state.pastTheRecords;
    past.maxHpHighByteBelowTheFirst = withTheBoost(past.maxHpHighByteBelowTheFirst, stats.hpBoost);
    past.maxMpHighByteBelowTheFirst = withTheBoost(past.maxMpHighByteBelowTheFirst, stats.mpBoost);
}

// A party member's equipment refresh leaves the member's stamina in the byte that holds the last
// attack's physical flag (UpdateEquip :2334-2339 into $11A2, read by CheckRetal :12567-12569).
void refreshTheLastAttackPhysical(BattleState& state, const DerivedStats& stats) {
    constexpr int kPhysicalBit = 0x01;
    state.lastAttackPhysical = (stats.stamina & kPhysicalBit) != 0;
}

// LEGACY VERBATIM (docs/Bugs.md): a party member's equipment refresh leaves the shield hand's hit rate
// in the byte that holds the last attack's level — a second weapon's, the empty hand's 200, or 0 with
// anything else there (UpdateEquip :2301-2304, CalcEquipEffect :2640-2641 into $11af). The next condemned
// count is worked out from it (StartCondemn :1513-1516), and so is an action that sets no level of its
// own, until an attack sets one.
void refreshTheLastAttackLevel(BattleState& state, const DerivedStats& stats) {
    state.lastAttackLevel = stats.shieldHand.hitRate;
}

// LEGACY VERBATIM (docs/Bugs.md): the same refresh leaves the weapon hand's hit rate in the byte that holds
// the last attack's attacker stat — a weapon's, the empty hand's 200, or 0 with a shield there (CalcEquipEffect
// :2640-2641 into $11ae). An attack whose setup writes no stat of its own is made with it (Possess, Cmd_1c
// :3847-3854), until an attack sets one.
void refreshTheLastAttackStat(BattleState& state, const DerivedStats& stats) {
    state.lastAttackStat = stats.weaponHand.hitRate;
}

}  // namespace

std::uint8_t hitCheckFactor(int rating) {
    if (rating == 0) return kStatMax;
    if (rating >= 128) return 1;
    return static_cast<std::uint8_t>(256 - 2 * rating);
}

// --- equipment -----------------------------------------------------------------------------------

DerivedStats deriveEquipment(const game::CharacterRecord& record) {
    return deriveEquipment(record, getCharacterBaseStats(record.actor));
}

DerivedStats deriveEquipment(const game::CharacterRecord& record, const CharacterBaseStats& base) {
    DerivedStats stats;
    stats.weaponHand.item = record.weapon;
    stats.shieldHand.item = record.shield;
    stats.armor = record.armor;
    stats.relics = {record.relic1, record.relic2};
    stats.weaponHand.battlePower = base.battlePower;
    stats.shieldHand.battlePower = base.battlePower;
    stats.defense = base.defense;
    stats.magicDefense = base.magicDefense;
    stats.evade = base.evade;
    stats.magicBlock = base.magicBlock;
    stats.runFactor = static_cast<std::uint8_t>(
        kLeastRunFactor + kLargestRunTrait - static_cast<int>(base.traits.runFactor()));
    stats.vigor = record.vigor;
    stats.speed = record.speed;
    stats.stamina = record.stamina;
    stats.magicPower = record.magicPower;

    // The relics are worn first and the weapon last; the order decides which of two items that
    // raise magic damage gives the single effect.
    const bool imp = record.status.has(StatusId::IMP);
    const auto equipment = record.equipment();
    std::array<HandContents, 2> hands{HandContents::Other, HandContents::Other};
    for (std::size_t slot = equipment.size(); slot-- > 0;) {
        addItem(stats, hands, equipment[slot], slot, imp);
    }

    stats.hpBoost = boostFrom(stats.relicEffects1, RelicEffect1::HP_PLUS_50, RelicEffect1::HP_PLUS_25,
                              RelicEffect1::HP_PLUS_12_5);
    stats.mpBoost = boostFrom(stats.relicEffects1, RelicEffect1::MP_PLUS_50, RelicEffect1::MP_PLUS_25,
                              RelicEffect1::MP_PLUS_12_5);

    stats.vigor = clampStat(stats.vigor);
    stats.speed = clampStat(stats.speed);
    stats.stamina = clampStat(stats.stamina);
    stats.magicPower = clampStat(stats.magicPower);
    stats.evade = clampStat(stats.evade);
    stats.magicBlock = clampStat(stats.magicBlock);

    settleHands(stats, hands);

    if (stats.relicEffects3.has(RelicEffect3::RAISE_VIGOR_50_PERCENT)) {
        stats.vigor += stats.vigor / 2;
    }
    return stats;
}

void applyDerivedStats(BattleState& state, BattlerSlot slot, const DerivedStats& stats) {
    Battler& battler = state.at(slot);
    if (stats.armor == ItemId::MOOGLE_SUIT) {
        battler.graphics = CharacterGfxId::MOG;
    }
    battler.mayHoldTwoWeapons = stats.relicEffects4.has(RelicEffect4::EQUIP_2_WEAPONS);

    // The battle's vigor is twice the character's. A Hyper Wrist can take the character's past
    // 255 only from a vigor of 171, which the 128 the game lets a stat reach plus 42 from six
    // items cannot make.
    battler.vigor = static_cast<std::uint8_t>(std::min(kStatMax, 2 * stats.vigor));
    battler.speed = static_cast<std::uint8_t>(stats.speed);
    battler.stamina = static_cast<std::uint8_t>(stats.stamina);
    battler.magicPower = static_cast<std::uint8_t>(stats.magicPower);
    battler.evadeFactor = hitCheckFactor(stats.evade);
    battler.magicBlockFactor = hitCheckFactor(stats.magicBlock);
    battler.equipmentStatuses = stats.equipmentStatuses;
    battler.runFactor = stats.runFactor;
    // The equipment writes the party member's whole nature: human always, undead with a Relic Ring,
    // and none of a monster's — which takes back whatever a Rage gave.
    battler.diesAtZeroMp = false;
    battler.nameHidden = false;
    battler.human = true;
    battler.impCritical = false;
    battler.undead = stats.relicEffects5.has(RelicEffect5::MAKE_UNDEAD);

    battler.relicEffects1 = stats.relicEffects1;
    battler.relicEffects2 = stats.relicEffects2;
    battler.relicEffects3 = stats.relicEffects3;
    battler.relicEffects4 = stats.relicEffects4;
    battler.relicEffects5 = stats.relicEffects5;
    if (stats.twoWeapons) {
        battler.relicEffects4.clear(RelicEffect4::EQUIP_2_WEAPONS);
    }
    state.partyRelicEffects2 = unionOf(state.partyRelicEffects2, stats.relicEffects2);
    // The field effects go into the field's own byte, which the battle never clears (CalcEquipEffect :2487-2488;
    // UpdateEquip clears $11A0-$11DE, :2301-2304).
    state.fieldEquipmentEffects = unionOf(state.fieldEquipmentEffects, stats.fieldEffects);

    battler.weaponHand = stats.weaponHand;
    battler.shieldHand = stats.shieldHand;
    if (!stats.relicEffects4.has(RelicEffect4::USE_WEAPON_2_HANDED)) {
        battler.weaponHand.weaponFlags.clear(WeaponFlags::TWO_HAND);
        battler.shieldHand.weaponFlags.clear(WeaponFlags::TWO_HAND);
    }
    battler.relics = stats.relics;
    battler.defense = stats.defense;
    battler.magicDefense = stats.magicDefense;

    // The first sixteen statuses can be put on the battler unless its equipment protects it.
    const StatusSet firstTwoBytes =
        unionOf(kFirstStatusByte, StatusSet::of(StatusId::CONDEMNED, StatusId::NEAR_FATAL, StatusId::IMAGE,
                                                StatusId::SILENCE, StatusId::BERSERK, StatusId::CONFUSE,
                                                StatusId::SAP, StatusId::SLEEP));
    battler.inflictableStatuses =
        replaceStatuses(battler.inflictableStatuses, firstTwoBytes.without(stats.protection), firstTwoBytes);

    battler.elementsAbsorbed = stats.elementsAbsorbed;
    battler.elementsNullified = stats.elementsNullified;
    battler.elementsWeak = stats.elementsWeak;
    battler.elementsHalved = stats.elementsHalved;
    battler.physicalBlockGraphics = stats.physicalBlockGraphics;
    battler.magicBlockGraphics = stats.magicBlockGraphics;

    const bool heavy = stats.relicEffects4.has(RelicEffect4::EQUIP_HEAVY_ITEMS);
    const auto heavyBit = static_cast<std::uint8_t>(static_cast<std::uint16_t>(EquipSpecial::HEAVY) >> 8);
    battler.equipsAs.hi = static_cast<std::uint8_t>(heavy ? battler.equipsAs.hi | heavyBit : battler.equipsAs.hi & ~heavyBit);

    applyDeathAndPoisonImmunity(battler);
}

void applyDeathAndPoisonImmunity(Battler& battler) {
    battler.instantDeathProtected = !battler.inflictableStatuses.has(StatusId::DEAD);
    battler.inflictableStatuses.set(StatusId::DEAD);
    if (battler.elementsNullified.has(Element::POISON)) {
        battler.inflictableStatuses.clear(StatusId::POISON);
    }
}

void refreshStatusImmunity(BattleState& state, BattlerSlot slot) {
    Battler& battler = state.at(slot);
    StatusSet& inflictable = battler.inflictableStatuses;
    if (battler.equipmentStatuses.has(StatusId::FLOAT)) inflictable.clear(StatusId::FLOAT);
    if (state.permanentMorph) inflictable.clear(StatusId::MORPH);
    inflictable = inflictable.without(intersectionOf(battler.equipmentStatuses, kEquipmentHeldStatuses));
    if (!inflictable.has(StatusId::REGEN) || !inflictable.has(StatusId::SAP)) {
        inflictable.clear(StatusId::REGEN);
        inflictable.clear(StatusId::SAP);
    }
    if (!inflictable.has(StatusId::SLOW) || !inflictable.has(StatusId::HASTE)) {
        inflictable.clear(StatusId::SLOW);
        inflictable.clear(StatusId::HASTE);
    }
}

// --- the party -----------------------------------------------------------------------------------

std::optional<CharAiId> setupInForce(const BattleState& state, const PartyLineup& lineup) {
    if (std::holds_alternative<CurrentParty>(lineup.fighters) && state.fieldFlags.gauMayAppear()) {
        return CharAiId::GAU_VELDT;
    }
    return lineup.scriptedSetup;
}

BattlerSet placeParty(BattleState& state, const PartyLineup& lineup) {
    Placements placed{};
    BattlerSet fromSetup;
    if (std::holds_alternative<CurrentParty>(lineup.fighters)) {
        placed = currentParty(state);
    } else if (const auto* colosseum = std::get_if<ColosseumFighter>(&lineup.fighters)) {
        // The colosseum fighter, like a scripted setup's cast, enters at full strength.
        placed[0] = Placement{.actor = colosseum->fighter};
        fromSetup.add(BattlerSlot::character(0));
        state.colosseum = true;
    } else {
        placed = finalBattleParty(state, std::get<FinalBattleStage>(lineup.fighters));
    }
    if (const std::optional<CharAiId> setup = setupInForce(state, lineup)) {
        stageScriptedSetup(placed, fromSetup, *setup);
    }

    for (int position = kPartySlots - 1; position >= 0; --position) {
        if (placed[position]) {
            seat(state, BattlerSlot::character(position), *placed[position]);
        }
    }
    return fromSetup;
}

MatchedCast matchTheCast(const BattleState& state, const CharAiSetup& setup) {
    MatchedCast matched;
    // An entry goes to `position`: its flags, and its place unless it gives none and the slot has one already
    // (_c2be6e btlgfx_main.asm:41387-41411, :41430-41452).
    const auto take = [&](std::size_t entry, int position) {
        const CharAiSlot& cast = setup.slots[entry];
        const BattlerSlot slot = BattlerSlot::character(position);
        if (cast.character.isEnemy()) {
            matched.shownAsAnEnemy = slot;
        }
        if (cast.character.isNotInParty()) {
            matched.shownOutOfTheParty.add(slot);
        }
        std::optional<std::size_t>& placedBy = matched.entryOfSlot[static_cast<std::size_t>(position)];
        if (cast.hasPlace() || !placedBy) {
            placedBy = entry;
        }
    };
    if (setup.flags.hidesPartyCharacters()) {
        // Entry n goes to slot n; an unused entry sets nothing (:41427-41459).
        for (std::size_t entry = 0; entry < setup.slots.size(); ++entry) {
            if (!setup.slots[entry].isEmpty()) {
                take(entry, static_cast<int>(entry));
            }
        }
        return matched;
    }
    // Each entry to the first slot whose block holds its actor, which only a record match writes (InitParty
    // :7868-7890); the first unused entry ends the walk (:41375-41377).
    for (std::size_t entry = 0; entry < setup.slots.size(); ++entry) {
        const CharAiSlot& cast = setup.slots[entry];
        if (cast.isEmpty()) {
            break;
        }
        const CharacterPropId actor = cast.character.characterProperties();
        for (int position = 0; position < kPartySlots; ++position) {
            const Battler& member = state.at(BattlerSlot::character(position));
            if (member.record && member.actor == actor) {
                take(entry, position);
                break;
            }
        }
    }
    return matched;
}

namespace {

// The place the cast entry the matcher gave a party slot stands it on: twice the entry's x past the angle's base and
// twice its y (_c2be6e btlgfx_main.asm:41430-41452). None for a slot no entry went to, or whose entry gives no place.
std::optional<PartyPlace> castPlace(const CharAiSetup& setup, std::optional<std::size_t> entry) {
    if (!entry || !setup.slots[*entry].hasPlace()) {
        return std::nullopt;
    }
    const CharAiSlot& cast = setup.slots[*entry];
    return PartyPlace{.angle = 2 * cast.x + kCastAngleBase, .y = 2 * cast.y};
}

}  // namespace

void showTheParty(BattleState& state) {
    BattlerSet outOfTheParty;
    state.slotShownAsAnEnemy.reset();
    state.castPlaces = {};
    state.backgroundShown = state.background;
    if (state.scriptedSetup) {
        const CharAiSetup& setup = charAiSetup(*state.scriptedSetup);
        const MatchedCast cast = matchTheCast(state, setup);
        state.slotShownAsAnEnemy = cast.shownAsAnEnemy;
        outOfTheParty = cast.shownOutOfTheParty;
        for (std::size_t slot = 0; slot < state.castPlaces.size(); ++slot) {
            state.castPlaces[slot] = castPlace(setup, cast.entryOfSlot[slot]);
        }
        // The opening takes the battle's background, and the scene's setup its own in its place when it names one
        // (InitBattleGfx btlgfx_main.asm:2247-2248, scene_init :41253-41265).
        if (setup.background != BattleBackgroundId::DEFAULT) {
            state.backgroundShown = setup.background;
        }
    }
    // The HUD's lines are hidden by the setup byte as the HUD's order reads it, with no test of the bit that turns
    // the setup on: the setup in force, which Gau's coming back writes there, or the formation's own byte
    // (InitCharMenuOrder :2115-2126).
    const CharAiId hudReads = state.scriptedSetup.value_or(
        static_cast<CharAiId>(getFormationAux(state.formation).characterAiIndex()));
    state.partyLinesHidden = charAiSetup(hudReads).flags.hidesNames();
    // A slot whose block holds Kefka's last form is shown out of the party, with a setup or without
    // (scene_init btlgfx_main.asm:41314-41327).
    for (int position = 0; position < kPartySlots; ++position) {
        const Battler& member = state.at(BattlerSlot::character(position));
        if (member.record && member.actor == CharacterPropId::KEFKA_7) {
            outOfTheParty.add(BattlerSlot::character(position));
        }
    }
    state.slotsShownInTheParty = BattlerSet::allCharacters().without(outOfTheParty);
}

void loadPartyMember(BattleState& state, BattlerSlot slot, bool joinedFromSetup) {
    Battler& battler = state.at(slot);
    game::CharacterRecord& record = state.recordOf(slot);
    battler.hp = record.hp;
    battler.mp = record.mp;
    battler.maxHp = static_cast<std::uint16_t>(std::min(kMaxHp, boostedMaximum(record.maxHp, record.maxHpBoost)));
    battler.maxMp = static_cast<std::uint16_t>(std::min(kMaxMp, boostedMaximum(record.maxMp, record.maxMpBoost)));
    if (joinedFromSetup) {
        battler.hp = battler.maxHp;
        battler.mp = battler.maxMp;
        record.status = replaceStatuses(record.status, intersectionOf(record.status, kStatusesKeptWhenJoining),
                                        kFirstStatusByte);
    }
    if (battler.equipmentStatuses.has(StatusId::CONDEMNED)) {
        battler.pendingUpdates.stopCondemned = false;
    }
    battler.statusesToSet = unionOf(intersectionOf(record.status, kRecordStatuses), battler.equipmentStatuses);
    if (record.status.has(StatusId::MAGITEK)) {
        state.mimic.last.command = BattleCommandId::MAGITEK;
        state.mimic.last.attack = AttackId::FIRE_BEAM;
    }
    battler.level = record.level;
}

void buildCommandList(BattleState& state, BattlerSlot slot) {
    Battler& battler = state.at(slot);
    const game::CharacterRecord& record = state.recordOf(slot);
    std::array<BattleCommandId, 4> commands = record.commands;

    // In Magitek armor, and in places where only magic works, Fight becomes Magitek and every
    // command but Magic, Item and Mimic goes. Where only magic works, Magitek then becomes Magic and
    // Magic goes.
    if (record.status.has(StatusId::MAGITEK) || state.magicOnly) {
        for (BattleCommandId& command : commands) {
            if (command == BattleCommandId::ITEM || command == BattleCommandId::MIMIC) {
                continue;
            }
            if (battler.actor == CharacterPropId::GAU && command == BattleCommandId::RAGE) {
                command = BattleCommandId::FIGHT;
            }
            if (command == BattleCommandId::FIGHT) {
                command = BattleCommandId::MAGITEK;
            } else if (command != BattleCommandId::MAGIC) {
                command = BattleCommandId::NONE;
            }
            if (state.magicOnly) {
                if (command == BattleCommandId::MAGIC) {
                    command = BattleCommandId::NONE;
                } else if (command == BattleCommandId::MAGITEK) {
                    command = BattleCommandId::MAGIC;
                }
            }
        }
    }

    bool hasMp = false;
    for (std::size_t row = 0; row < commands.size(); ++row) {
        BattleCommandId command = commands[row];
        for (auto swap = kRelicCommandSwaps.rbegin(); swap != kRelicCommandSwaps.rend(); ++swap) {
            if (command == swap->from && battler.relicEffects2.has(relicSwapFlag(swap->from))) {
                command = swap->to;
            }
        }
        switch (command) {
            case BattleCommandId::MORPH:
                if (!state.morphAvailable) {
                    command = BattleCommandId::NONE;
                } else if (state.permanentMorph) {
                    battler.statusesToSet.set(StatusId::MORPH);
                    state.party.morphSupply = kStatMax;
                    command = BattleCommandId::NONE;
                }
                break;
            case BattleCommandId::LEAP:
                if (!state.fieldFlags.onTheVeldt()) command = BattleCommandId::NONE;
                break;
            case BattleCommandId::DANCE:
                if (state.party.dancesKnown.none()) command = BattleCommandId::NONE;
                break;
            case BattleCommandId::MAGIC:
            case BattleCommandId::X_MAGIC:
                if (battler.spellCount != 0 || battler.spells.esper) {
                    hasMp = true;
                } else {
                    command = BattleCommandId::NONE;
                }
                break;
            case BattleCommandId::LORE:
                hasMp = true;
                break;
            default:
                break;
        }
        // A byte under 128 is a command, its targeting read from the command properties that many rows on,
        // past the table's own for a byte past them; a byte with bit 7 set is a removed row, kMenuRowRemoved
        // with the byte kept as it is (InitCmdList :13786-13793).
        const bool present = (static_cast<std::uint8_t>(command) & kRemovedCommandBit) == 0;
        MenuCommand built = kMenuRowRemoved;
        built.command = command;
        if (present) {
            built.usable = true;
            built.targeting = state.commandProperties[static_cast<std::size_t>(command)].targeting;
        }
        battler.commands[row] = built;
    }

    // A party member with nothing that uses MP has none.
    if (!hasMp) {
        battler.mp = 0;
        battler.maxMp = 0;
    }
}

void loadParty(BattleState& state, BattlerSet joinedFromSetup, game::PlayTime savedPlayTime,
               const RecordBelowTheFirst& belowTheFirst) {
    buildSpellLists(state, savedPlayTime);
    // The spell lists are built over $FF in the bytes that hold the last attack's physical flag, its
    // attack stat and its level (InitSpellList :14055-14059); each member's refresh below writes all
    // three again. A start that refreshes no one keeps the flag and the stat at the fill. The level
    // needs no write: the battle's start sets it to 20 before anything reads it (:6130-6131).
    state.lastAttackPhysical = true;
    state.lastAttackStat = 0xFF;
    for (int position = kPartySlots - 1; position >= 0; --position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        Battler& battler = state.at(slot);
        if (!battler.actor) {
            continue;
        }
        state.partyPresentAtStart.add(slot);
        // Each member is refreshed through the place its record index reaches (InitChars :6214-6215), and
        // loaded through its record, or the record past the records for a member no record holds.
        const RefreshRecordPlace place = battler.recordIndex.refreshRecordPlace();
        const game::CharacterRecord refreshed = recordAtTheRefreshPlace(state, place, belowTheFirst);
        const DerivedStats stats =
            deriveEquipment(refreshed, state.characterProperties[static_cast<std::size_t>(refreshed.actor)]);
        writeTheBoosts(state, place, stats);
        applyDerivedStats(state, slot, stats);
        refreshTheLastAttackPhysical(state, stats);
        refreshTheLastAttackLevel(state, stats);
        refreshTheLastAttackStat(state, stats);
        loadPartyMember(state, slot, joinedFromSetup.has(slot));
        loadSpellList(state, slot);
        buildCommandList(state, slot);
    }
}

void applyEquipmentChanges(BattleState& state, ActionExecutor& executor, std::optional<WrapUpCaller> atTheWrapUp) {
    // A slot whose record index is none is refreshed through the record below the first, as the loop's call of
    // the refresh leaves it or, at the wrap-up, the call that reached the wrap-up; the cartridge's call sites are
    // read only then.
    std::optional<RecordBelowTheFirst> belowTheFirst;
    for (int position = kPartySlots - 1; position >= 0; --position) {
        const BattlerSlot slot = BattlerSlot::character(position);
        Battler& battler = state.at(slot);
        if (std::exchange(state.equipmentChangeFlags[static_cast<std::size_t>(position)], 0) == 0) {
            continue;
        }
        // LEGACY VERBATIM (docs/Bugs.md): the refresh tests the flag alone, never whether anyone is in the slot
        // (UpdateCharProp :5597-5631). It stores the slot's hands and first status byte through the slot's record
        // offset — the record holding its member, or the record past the records for a seat no record holds and
        // for an empty slot (:5610-5620) — and refreshes through the slot's record index (:5622-5623), an empty
        // slot's being none: at a final-battle stage after the first, whose start leaves every flag at the fill,
        // an empty slot is refreshed from the record below the first. The wrap-up's refresh reads the frame of the
        // call that reached it, which in play refreshes a seated member alone. The record's actor is the byte last
        // left below the first record, the interrupt's unless the frame's work wrote it after (past_the_records.h).
        game::CharacterRecord& stored = state.recordOf(slot);
        stored.weapon = state.inventory.weaponHands[static_cast<std::size_t>(position)].item;
        stored.shield = state.inventory.shieldHands[static_cast<std::size_t>(position)].item;
        stored.status = replaceStatuses(stored.status, battler.status, kFirstStatusByte);
        const RefreshRecordPlace place = battler.recordIndex.refreshRecordPlace();
        if (std::holds_alternative<TheRecordBelowTheFirst>(place) && !belowTheFirst) {
            belowTheFirst = atTheWrapUp ? recordBelowTheFirstAtTheWrapUp(*atTheWrapUp, state.actorLeftBelowTheRecords,
                                                                         state.partyZLevel, state.version)
                                        : recordBelowTheFirstAtALoopStep(state.actorLeftBelowTheRecords,
                                                                         state.partyZLevel, state.version);
        }
        const game::CharacterRecord refreshed =
            recordAtTheRefreshPlace(state, place, belowTheFirst.value_or(RecordBelowTheFirst{}));
        const DerivedStats stats =
            deriveEquipment(refreshed, state.characterProperties[static_cast<std::size_t>(refreshed.actor)]);
        writeTheBoosts(state, place, stats);
        applyDerivedStats(state, slot, stats);
        refreshTheLastAttackPhysical(state, stats);
        refreshTheLastAttackLevel(state, stats);
        refreshTheLastAttackStat(state, stats);
        executor.refreshCommandList(state, slot);
        refreshStatusImmunity(state, slot);
    }
}

void statusChangeAsksForEquipmentRefresh(BattleState& state, BattlerSlot slot) {
    // RemoveStatus_18 (:11423-11432) runs inside UpdateStatus, whose accumulator is sixteen bits wide
    // (:11034-11035), so its `inc $2f30,x` adds one to the slot's flag and the byte above it together.
    const auto position = static_cast<std::size_t>(slot.position());
    std::uint8_t& flag = state.equipmentChangeFlags[position];
    if (++flag != 0) {
        return;
    }
    if (position + 1 < state.equipmentChangeFlags.size()) {
        ++state.equipmentChangeFlags[position + 1];
    } else {
        ++state.menuWindowDesign;
    }
}

void brokenWeaponAsksForEquipmentRefresh(BattleState& state, BattlerSlot slot) {
    // AttackerEffect_0e (:10177-10197) runs with an eight-bit accumulator: its `inc $2f30,x` adds one to
    // the slot's flag alone.
    ++state.equipmentChangeFlags[static_cast<std::size_t>(slot.position())];
}

}  // namespace ostinato::battle
