// The equipment-change and command-lists cases, their port sides and their reach tables.

#include "scenarios/battle/equipment_change.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "battle/actions.h"
#include "battle/battle_hooks.h"
#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/command_executor.h"
#include "battle/command_menu.h"
#include "battle/item_menu_writes.h"
#include "battle/party_setup.h"
#include "battle/record_index.h"
#include "battle/spell_lists.h"
#include "data/battle_commands.h"
#include "data/item_properties.h"
#include "data/monster_sprites.h"
#include "game/character_record.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_flags.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/item_effects.h"
#include "ostinato/item_id.h"
#include "ostinato/item_type.h"
#include "ostinato/status_id.h"
#include "ostinato/weapon_flags.h"

#include "scenarios/common/draws.h"
#include "scenarios/common/report_text.h"

namespace ostinato::trace {

using namespace detail;

namespace {

using Id = BattleCommandId;

template <typename T>
const T& pick(std::mt19937& rng, const std::vector<T>& from) {
    return from[rng() % from.size()];
}

// The flag the Item menu leaves for a party member whose hands it opened (btlgfx_main.asm:21434-21435,
// :21542-21543); the flag two status changes leave (RemoveStatus_18 :11423-11432, each adding one); and the
// fill each final-battle stage's start leaves in every slot's (InitBattle :6061-6067).
constexpr std::uint8_t kChangedInTheMenu = 1;
constexpr std::uint8_t kTwoStatusChanges = 2;
constexpr std::uint8_t kStageStartFill = 0xFF;
// The Morph supply below which Morph is grayed (UpdateCmd_00 :13686-13689), and the most it holds.
constexpr int kMorphSupplyMost = 255;
// MP from which a spell's cost is compared against 255 (UpdateEnabledMagic :14369-14375).
constexpr int kMpCapped = 255;

// What the Item menu did to a party member's hands.
enum class HandsChanged : std::uint8_t { Unchanged, Swapped, Traded, Emptied };

// The hand rows name what the refresh meets: a member's hands against the items its record names, which the
// refresh writes over (UpdateCharProp :5610-5618).
constexpr std::array<std::string_view, 18> kChangeRows{{
    "a member flagged with the hands its record names",
    "a member flagged with its record's hands swapped",
    "a member flagged holding an item its record does not name",
    "a member flagged with a hand emptied of its record's item",
    "a flag of two",
    "two members refreshed or more",
    "an empty slot refreshed at a later final stage",
    "the last refreshed holding a second weapon",
    "the last refreshed holding a shield",
    "the last refreshed with nothing in its shield hand",
    "a member with a Genji Glove",
    "a member Imp",
    "a slot with no record index refreshed with a byte left below the first record",
    "a hand traded with the list item chosen first",
    "a hand traded with the hand chosen first",
    "a trade with the list full, the old record dropped",
    "a trade with the list full, the first weapon hand written over",
    "two places of the list swapped",
}};

enum ChangeRow : std::size_t {
    kUnchangedRow,
    kSwappedRow,
    kTradedRow,
    kEmptiedRow,
    kFlagOfTwoRow,
    kTwoRefreshedRow,
    kEmptySlotRow,
    kSecondWeaponRow,
    kShieldRow,
    kNothingInTheShieldHandRow,
    kGenjiGloveRow,
    kImpRow,
    kHandedRow,
    kListItemFirstRow,
    kHandFirstRow,
    kListFullDroppedRow,
    kListFullOverwrittenRow,
    kListPlacesSwappedRow,
};
static_assert(kListPlacesSwappedRow + 1 == kChangeRows.size(), "one enumerator per equipment row");

// The rows a command made after the refresh reaches: one per command of kCommandsWithABody, after the rows
// above.
const std::vector<std::string>& afterRefreshNames() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> made;
        const std::span<const std::string_view> rows = commandReachRows();
        for (std::size_t id = 0; id < kCommandsWithABody.size(); ++id) {
            made.push_back("then " + std::string{rows[id]});
        }
        return made;
    }();
    return names;
}

const std::vector<std::string_view>& allChangeRows() {
    static const std::vector<std::string_view> rows = [] {
        std::vector<std::string_view> made(kChangeRows.begin(), kChangeRows.end());
        for (const std::string& name : afterRefreshNames()) {
            made.emplace_back(name);
        }
        return made;
    }();
    return rows;
}

// The command a row of the command after names, if it is one.
std::optional<Id> commandOfRow(std::string_view aimed) {
    const std::vector<std::string>& names = afterRefreshNames();
    for (std::size_t id = 0; id < names.size(); ++id) {
        if (aimed == names[id]) {
            return static_cast<Id>(id);
        }
    }
    return std::nullopt;
}

bool standing(const battle::Battler& battler) {
    return battler.actor && battler.present && !battler.status.has(StatusId::DEAD);
}

// The places of the inventory the menu lets into a hand of the member in `slot` beside `other`: every one
// holding an item it may, and the empty places.
std::vector<std::size_t> placesFor(const battle::BattleState& state, battle::BattlerSlot slot,
                                   const battle::BattleItem& other, bool emptyOnly) {
    std::vector<std::size_t> places;
    for (std::size_t i = 0; i < state.inventory.items.size(); ++i) {
        const battle::BattleItem& item = state.inventory.items[i];
        if (emptyOnly ? item.item == ItemId::EMPTY : item.item != ItemId::EMPTY && battle::theItemMenuLetsItIn(state, slot, item, other)) {
            places.push_back(i);
        }
    }
    return places;
}

// A Genji Glove worn by the member in `slot`, in its record's first relic place, and its equipment worked
// out again from the record.
void wearAGenjiGlove(battle::BattleState& state, battle::BattlerSlot slot) {
    battle::Battler& member = state.at(slot);
    game::CharacterRecord& record = state.party.characters[*member.record];
    record.relic1 = ItemId::GENJI_GLOVE;
    member.relics[0] = ItemId::GENJI_GLOVE;
    battle::applyDerivedStats(state, slot, battle::deriveEquipment(record));
}

// Every empty place of the list given two of an item the member's hand does not hold, and `place` two at least, so
// that a trade with it leaves the old record no place.
void fillTheList(battle::BattleState& state, ItemId inTheHand, std::size_t place) {
    const ItemId filler = inTheHand == ItemId::POTION ? ItemId::ETHER : ItemId::POTION;
    for (battle::BattleItem& held : state.inventory.items) {
        if (held.item == ItemId::EMPTY) {
            held = battle::battleItem(state, filler, 2);
        }
    }
    battle::BattleItem& chosen = state.inventory.items[place];
    chosen.quantity = std::max<std::uint8_t>(chosen.quantity, 2);
}

// The member's records as the Item menu leaves them, aimed at `aimed`, written through the menu's own writes
// (battle/item_menu_writes.h): as they were one case in four (the menu sets the flag before anything is chosen), the
// two hands swapped one in four, two places of the list swapped one in eight, and otherwise one hand traded with a
// place of the list holding an item the member can hold there, or, one case in four, an empty place. A trade picks
// the list item or the hand first one in two; one in eight takes the place holding the hand's own item, where one
// does; and one in sixteen fills the list first, so the old record finds no place in either order. Nothing when the
// step offers no trade the row asks for.
std::optional<ItemMenuWrite> changeTheHands(std::mt19937& rng, battle::BattleState& state, battle::BattlerSlot slot,
                                            std::string_view aimed) {
    using Form = ItemMenuWrite::Form;
    const auto at = [&](ChangeRow row) { return aimed == kChangeRows[row]; };
    const auto position = static_cast<std::size_t>(slot.position());
    auto& items = state.inventory.items;
    const auto form = static_cast<std::uint32_t>(rng() % 8);
    if (at(kUnchangedRow) || (aimed.empty() && form < 2)) {
        return ItemMenuWrite{.form = Form::TheFlagAlone};
    }
    if (at(kSwappedRow) || (aimed.empty() && form < 4)) {
        battle::swapTheHands(state, slot);
        return ItemMenuWrite{.form = Form::HandsSwapped};
    }
    if (at(kListPlacesSwappedRow) || (aimed.empty() && form == 4)) {
        battle::swapTwoListPlaces(state, rng() % items.size(), rng() % items.size());
        return ItemMenuWrite{.form = Form::ListPlacesSwapped};
    }
    const bool listItemFirst = at(kListItemFirstRow) || at(kListFullOverwrittenRow);
    const bool handFirst = at(kHandFirstRow) || at(kListFullDroppedRow);
    const battle::ChosenFirst chosenFirst = listItemFirst ? battle::ChosenFirst::TheListItem
                                            : handFirst   ? battle::ChosenFirst::TheHand
                                            : oneIn(rng, 2) ? battle::ChosenFirst::TheListItem
                                                            : battle::ChosenFirst::TheHand;
    const bool full = at(kListFullDroppedRow) || at(kListFullOverwrittenRow);
    const bool emptied = !full && (at(kEmptiedRow) || at(kNothingInTheShieldHandRow) || (aimed.empty() && oneIn(rng, 4)));
    const bool intoTheShieldHand = at(kSecondWeaponRow) || at(kShieldRow) || at(kNothingInTheShieldHandRow) || oneIn(rng, 2);
    const battle::HandSide side = intoTheShieldHand ? battle::HandSide::Shield : battle::HandSide::Weapon;
    const battle::BattleItem& hand = intoTheShieldHand ? state.inventory.shieldHands[position] : state.inventory.weaponHands[position];
    const battle::BattleItem& other = intoTheShieldHand ? state.inventory.weaponHands[position] : state.inventory.shieldHands[position];
    const bool sameItem = !emptied && !full && aimed.empty() && oneIn(rng, 8);
    const bool filled = full || (!emptied && !sameItem && aimed.empty() && oneIn(rng, 16));
    std::vector<std::size_t> places;
    if (sameItem && hand.item != ItemId::EMPTY) {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (items[i].item == hand.item) {
                places.push_back(i);
            }
        }
    }
    if (places.empty()) {
        places = placesFor(state, slot, other, emptied);
        if (at(kSecondWeaponRow) || at(kShieldRow)) {
            const bool weapon = at(kSecondWeaponRow);
            std::erase_if(places, [&](std::size_t place) {
                const battle::BattleItem& item = items[place];
                return weapon ? !item.isWeapon : !item.isShield;
            });
        }
    }
    if (places.empty()) {
        return std::nullopt;
    }
    const std::size_t place = pick(rng, places);
    if (filled) {
        fillTheList(state, hand.item, place);
    }
    // The old record finds no place: its item held nowhere (an empty hand's counts as held nowhere), no place empty,
    // and the place traded keeping one at least.
    const bool sameItemChosen = items[place].item == hand.item;
    const bool heldElsewhere = hand.item != ItemId::EMPTY &&
                               std::any_of(items.begin(), items.end(), [&](const battle::BattleItem& held) { return held.item == hand.item; });
    const bool anEmptyPlace = std::any_of(items.begin(), items.end(), [](const battle::BattleItem& held) { return held.item == ItemId::EMPTY; });
    const bool listFull = !sameItemChosen && !heldElsewhere && !anEmptyPlace && items[place].quantity >= 2;
    battle::tradeAHandForAListPlace(state, slot, side, place, chosenFirst);
    return ItemMenuWrite{.form = Form::HandTraded, .chosenFirst = chosenFirst, .sameItem = sameItemChosen, .listFull = listFull};
}

// The slot the refresh takes last: the lowest whose flag is set (UpdateCharProp :5597-5631).
std::optional<battle::BattlerSlot> refreshedLast(const battle::BattleState& state) {
    for (int position = 0; position < battle::kPartySlots; ++position) {
        if (state.equipmentChangeFlags[static_cast<std::size_t>(position)] != 0) {
            return battle::BattlerSlot::character(position);
        }
    }
    return std::nullopt;
}

// A member's hands against the ones its record names: as they are, swapped, holding an item the record does
// not name, or a hand empty that the record fills.
HandsChanged handsChangedFrom(const battle::BattleItem& weaponBefore, const battle::BattleItem& shieldBefore,
                              const battle::BattleItem& weaponAfter, const battle::BattleItem& shieldAfter) {
    const auto same = [](const battle::BattleItem& a, const battle::BattleItem& b) {
        return a.item == b.item && a.quantity == b.quantity;
    };
    if (same(weaponBefore, weaponAfter) && same(shieldBefore, shieldAfter)) {
        return HandsChanged::Unchanged;
    }
    if (same(weaponBefore, shieldAfter) && same(shieldBefore, weaponAfter)) {
        return HandsChanged::Swapped;
    }
    return weaponAfter.item == ItemId::EMPTY || shieldAfter.item == ItemId::EMPTY ? HandsChanged::Emptied
                                                                                  : HandsChanged::Traded;
}

// One equipment case, aimed at the row `aimed` (none when empty).
std::optional<EquipmentChangeCase> drawChangeOnce(std::mt19937& rng, const TextCorpus& text,
                                                  const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                                  const assets::HiRomImage& cartridge, std::string_view aimed) {
    const auto at = [&](ChangeRow row) { return aimed == kChangeRows[row]; };
    const bool laterStage = at(kEmptySlotRow) || at(kHandedRow) || (aimed.empty() && oneIn(rng, 8));
    std::optional<LoopStep> drawn = laterStage
                                        ? drawLaterFinalStageStep(rng, text, sprites, noDanceBackground, cartridge)
                                        : std::optional<LoopStep>{drawLoopStep(rng, text, sprites, noDanceBackground, cartridge)};
    if (!drawn) {
        return std::nullopt;
    }
    battle::BattleState& state = drawn->state;
    std::vector<battle::BattlerSlot> seated;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        state.equipmentChangeFlags[static_cast<std::size_t>(position)] = 0;
        if (!state.at(slot).actor) {
            if (laterStage) {
                state.equipmentChangeFlags[static_cast<std::size_t>(position)] = kStageStartFill;
            }
        } else if (state.at(slot).record) {
            seated.push_back(slot);
        }
    }
    std::vector<battle::BattlerSlot> standingMembers;
    std::copy_if(seated.begin(), seated.end(), std::back_inserter(standingMembers),
                 [&](battle::BattlerSlot slot) { return standing(state.at(slot)); });
    if (standingMembers.empty()) {
        return std::nullopt;
    }
    // The member the command is made by is flagged; the others each one case in two, or every one for the
    // row of two refreshed.
    const battle::BattlerSlot actor = pick(rng, standingMembers);
    const bool handRow = at(kUnchangedRow) || at(kSwappedRow) || at(kTradedRow) || at(kEmptiedRow) ||
                         at(kSecondWeaponRow) || at(kShieldRow) || at(kNothingInTheShieldHandRow) || at(kGenjiGloveRow) ||
                         at(kListItemFirstRow) || at(kHandFirstRow) || at(kListFullDroppedRow) ||
                         at(kListFullOverwrittenRow) || at(kListPlacesSwappedRow);
    std::array<std::optional<ItemMenuWrite>, battle::kPartySlots> menuWrites{};
    for (const battle::BattlerSlot slot : seated) {
        const bool flagged = slot == actor || at(kTwoRefreshedRow) || oneIn(rng, 2);
        if (!flagged) {
            continue;
        }
        // The member the hand rows aim at is the actor, the last refreshed of the members a hand row flags.
        if (handRow && slot != actor) {
            continue;
        }
        battle::Battler& member = state.at(slot);
        if (at(kImpRow) && slot == actor) {
            member.status.set(StatusId::IMP);
        }
        const bool twoChanges = (at(kFlagOfTwoRow) && slot == actor) || (aimed.empty() && oneIn(rng, 8));
        if (twoChanges) {
            state.equipmentChangeFlags[static_cast<std::size_t>(slot.position())] = kTwoStatusChanges;
            continue;
        }
        if ((at(kGenjiGloveRow) || at(kSecondWeaponRow)) && slot == actor) {
            wearAGenjiGlove(state, slot);
        } else if (aimed.empty() && oneIn(rng, 16)) {
            wearAGenjiGlove(state, slot);
        }
        const std::optional<ItemMenuWrite> written = changeTheHands(rng, state, slot, slot == actor ? aimed : std::string_view{});
        if (!written) {
            return std::nullopt;
        }
        menuWrites[static_cast<std::size_t>(slot.position())] = *written;
        state.equipmentChangeFlags[static_cast<std::size_t>(slot.position())] = kChangedInTheMenu;
    }
    // The hand rows want the actor refreshed last: no member below it flagged.
    if (handRow) {
        for (int position = 0; position < actor.position(); ++position) {
            state.equipmentChangeFlags[static_cast<std::size_t>(position)] = 0;
        }
    }
    const std::optional<Id> command = commandOfRow(aimed);
    const std::array<Id, 1> one{command.value_or(Id::FIGHT)};
    std::optional<CommandCase> made = drawMemberCommand(
        rng, std::move(*drawn), actor, command ? std::span<const Id>{one} : std::span<const Id>{kCommandsWithABody});
    if (!made) {
        return std::nullopt;
    }
    EquipmentChangeCase drawnCase{
        .step = std::move(made->step), .actor = made->actor, .command = made->command, .menuWrites = menuWrites};
    // A slot flagged whose record index reaches no record is refreshed from the record below the first: one case
    // in two the frame's work left its actor byte.
    const battle::BattleState& flagged = drawnCase.step.state;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::Battler& slot = flagged.at(battle::BattlerSlot::character(position));
        if (flagged.equipmentChangeFlags[static_cast<std::size_t>(position)] != 0 &&
            std::holds_alternative<battle::TheRecordBelowTheFirst>(slot.recordIndex.refreshRecordPlace())) {
            if (at(kHandedRow) || oneIn(rng, 2)) {
                drawnCase.actorLeftByTheFrame = byte(rng);
            }
            break;
        }
    }
    return drawnCase;
}

// The command rows the lists sweep aims at, and the commands they need in a menu.
constexpr std::array<std::string_view, 17> kListsRows{{
    "an Imp",
    "Mute",
    "Morph with the supply at 15 or less",
    "Morph with the supply at 16 or more",
    "Runic with a Runic weapon",
    "Runic with none",
    "Bushido with a Bushido weapon",
    "Bushido with none",
    "Magic, X-Magic or Lore while Mute",
    "Fight or Capture with an Offering",
    "a spell at exactly the MP",
    "a spell one past the MP",
    "MP of 255 or more",
    "the esper summoned",
    "the esper castable",
    "an Imp's own spell",
    "an empty command row",
}};

enum ListsRow : std::size_t {
    kListsImpRow,
    kMuteRow,
    kMorphGrayedRow,
    kMorphEnabledRow,
    kRunicWithRow,
    kRunicWithoutRow,
    kBushidoWithRow,
    kBushidoWithoutRow,
    kSpellsWhileMuteRow,
    kOfferingRow,
    kExactlyTheMpRow,
    kOnePastTheMpRow,
    kMpCappedRow,
    kEsperSummonedRow,
    kEsperCastableRow,
    kImpsOwnSpellRow,
    kEmptyRowRow,
};
static_assert(kEmptyRowRow + 1 == kListsRows.size(), "one enumerator per lists row");

std::optional<Id> listsRowCommand(std::mt19937& rng, std::string_view aimed) {
    const auto at = [&](ListsRow row) { return aimed == kListsRows[row]; };
    if (at(kMorphGrayedRow) || at(kMorphEnabledRow)) return Id::MORPH;
    if (at(kRunicWithRow) || at(kRunicWithoutRow)) return Id::RUNIC;
    if (at(kBushidoWithRow) || at(kBushidoWithoutRow)) return Id::BUSHIDO;
    if (at(kSpellsWhileMuteRow)) {
        constexpr std::array<Id, 3> spells{Id::MAGIC, Id::X_MAGIC, Id::LORE};
        return spells[rng() % spells.size()];
    }
    if (at(kOfferingRow)) return oneIn(rng, 2) ? Id::FIGHT : Id::CAPTURE;
    return std::nullopt;
}

// The weapons whose flags name `flag` that the member in `slot` can hold.
std::vector<ItemId> weaponsWith(const battle::BattleState& state, battle::BattlerSlot slot, WeaponFlags flag) {
    std::vector<ItemId> weapons;
    for (int id = 0; id < static_cast<int>(ItemId::EMPTY); ++id) {
        const auto item = static_cast<ItemId>(id);
        const ItemProperties& properties = getItemProperties(item);
        if (properties.typeAndUsage.type() == ItemType::WEAPON && properties.weaponFlags.has(flag) &&
            battle::battleItem(state, item, 1).equippableBy.has(static_cast<std::uint8_t>(slot.position()))) {
            weapons.push_back(item);
        }
    }
    return weapons;
}

// The member's record given `item` in one hand and the equipment worked out again from it, the battle's
// inventory holding the same in that hand.
void holdInAHand(std::mt19937& rng, battle::BattleState& state, battle::BattlerSlot slot, ItemId item) {
    battle::Battler& member = state.at(slot);
    game::CharacterRecord& record = state.party.characters[*member.record];
    const auto position = static_cast<std::size_t>(slot.position());
    if (oneIn(rng, 2)) {
        record.weapon = item;
        state.inventory.weaponHands[position] = battle::battleItem(state, item, 1);
    } else {
        record.shield = item;
        state.inventory.shieldHands[position] = battle::battleItem(state, item, 1);
    }
    battle::applyDerivedStats(state, slot, battle::deriveEquipment(record));
}

void wearAnOffering(battle::BattleState& state, battle::BattlerSlot slot) {
    battle::Battler& member = state.at(slot);
    game::CharacterRecord& record = state.party.characters[*member.record];
    record.relic2 = ItemId::OFFERING;
    member.relics[1] = ItemId::OFFERING;
    battle::applyDerivedStats(state, slot, battle::deriveEquipment(record));
}

// The costs of what a member's list holds: the esper's, each spell's and each lore's.
std::vector<std::uint8_t> listCosts(const battle::Battler& member) {
    std::vector<std::uint8_t> costs;
    if (member.spells.esper) {
        costs.push_back(member.spells.summon.mpCost);
    }
    for (const auto& entry : member.spells.magic) {
        if (entry) costs.push_back(entry->mpCost);
    }
    for (const auto& entry : member.spells.lores) {
        if (entry) costs.push_back(entry->mpCost);
    }
    return costs;
}

// One lists case, aimed at the row `aimed` (none when empty): the condition the row names given to one member
// seated, the others drawn as the unaimed case draws them.
std::optional<CommandListsCase> drawListsOnce(std::mt19937& rng, const TextCorpus& text,
                                              const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                              const assets::HiRomImage& cartridge, std::string_view aimed) {
    const auto at = [&](ListsRow row) { return aimed == kListsRows[row]; };
    CommandListsCase c{.step = drawLoopStep(rng, text, sprites, noDanceBackground, cartridge)};
    battle::BattleState& state = c.step.state;
    std::vector<battle::BattlerSlot> seated = listedMembers(c);
    std::erase_if(seated, [&](battle::BattlerSlot slot) { return !state.at(slot).record; });
    if (seated.empty()) {
        return std::nullopt;
    }
    const battle::BattlerSlot aimedMember = pick(rng, seated);
    if (at(kMorphGrayedRow) || at(kMorphEnabledRow) || oneIn(rng, 2)) {
        const bool grayed = at(kMorphGrayedRow) || (!at(kMorphEnabledRow) && oneIn(rng, 2));
        state.party.morphSupply = static_cast<std::uint8_t>(battle::kMorphSupplyToMorph - (grayed ? 1 : 0));
    } else {
        state.party.morphSupply = static_cast<std::uint8_t>(upTo(rng, kMorphSupplyMost));
    }
    for (const battle::BattlerSlot slot : seated) {
        const bool aimedAt = slot == aimedMember && !aimed.empty();
        const auto given = [&](std::initializer_list<ListsRow> rows) {
            if (aimedAt) {
                return std::any_of(rows.begin(), rows.end(), [&](ListsRow row) { return at(row); });
            }
            return aimed.empty() && oneIn(rng, 4);
        };
        battle::Battler& member = state.at(slot);
        if (aimedAt) {
            if (const std::optional<Id> command = listsRowCommand(rng, aimed)) {
                member.commands[static_cast<std::size_t>(upTo(rng, 3))] =
                    battle::MenuCommand{.command = *command,
                                        .usable = oneIn(rng, 2),
                                        .targeting = battleCommandProperties(*command).targeting};
            }
            if (at(kEmptyRowRow)) {
                member.commands[static_cast<std::size_t>(upTo(rng, 3))] = battle::kMenuRowRemoved;
            }
        }
        if (given({kListsImpRow, kImpsOwnSpellRow})) {
            member.status.set(StatusId::IMP);
        }
        if (given({kMuteRow, kSpellsWhileMuteRow})) {
            member.status.set(StatusId::SILENCE);
        }
        for (const auto& [row, flag] : {std::pair{kRunicWithRow, WeaponFlags::RUNIC}, std::pair{kBushidoWithRow, WeaponFlags::SWDTECH}}) {
            if (!given({row})) {
                continue;
            }
            const std::vector<ItemId> weapons = weaponsWith(state, slot, flag);
            if (weapons.empty()) {
                if (aimedAt) {
                    return std::nullopt;
                }
                continue;
            }
            holdInAHand(rng, state, slot, pick(rng, weapons));
        }
        if (aimedAt && (at(kRunicWithoutRow) || at(kBushidoWithoutRow))) {
            const WeaponFlags flag = at(kRunicWithoutRow) ? WeaponFlags::RUNIC : WeaponFlags::SWDTECH;
            if (member.weaponHand.weaponFlags.has(flag) || member.shieldHand.weaponFlags.has(flag)) {
                return std::nullopt;
            }
        }
        if (given({kOfferingRow})) {
            wearAnOffering(state, slot);
        }
        if (given({kExactlyTheMpRow, kOnePastTheMpRow, kImpsOwnSpellRow, kEsperCastableRow})) {
            const std::vector<std::uint8_t> costs = listCosts(member);
            if (!costs.empty()) {
                const int cost = at(kEsperCastableRow) && member.spells.esper ? member.spells.summon.mpCost : pick(rng, costs);
                const int offset = at(kExactlyTheMpRow) || at(kImpsOwnSpellRow) || at(kEsperCastableRow) ? 0
                                   : at(kOnePastTheMpRow)                                                ? -1
                                                                                                         : upTo(rng, 2) - 1;
                member.mp = static_cast<std::uint16_t>(std::max(0, cost + offset));
            }
        }
        if (given({kMpCappedRow})) {
            member.mp = static_cast<std::uint16_t>(kMpCapped + upTo(rng, kPartyMaxMp - kMpCapped));
        }
        if (member.spells.esper && given({kEsperSummonedRow})) {
            state.espersSummoned.add(slot);
        }
        if (aimedAt && at(kEsperCastableRow)) {
            state.espersSummoned.remove(slot);
        }
    }
    return c;
}

}  // namespace

ItemMenuWrite drawHandsAsTheItemMenuLeavesThem(std::mt19937& rng, battle::BattleState& state, battle::BattlerSlot slot) {
    if (oneIn(rng, 16)) {
        wearAGenjiGlove(state, slot);
    }
    return changeTheHands(rng, state, slot, {}).value_or(ItemMenuWrite{});
}

bool flagsTheMember(const ItemMenuWrite& written) {
    switch (written.form) {
        case ItemMenuWrite::Form::TheFlagAlone:
        case ItemMenuWrite::Form::HandsSwapped: return true;
        case ItemMenuWrite::Form::ListPlacesSwapped: return false;
        case ItemMenuWrite::Form::HandTraded: return !(written.sameItem && written.chosenFirst == battle::ChosenFirst::TheListItem);
    }
    return false;
}

EquipmentChangeCase drawEquipmentChangeCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                            BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    while (true) {
        if (std::optional<EquipmentChangeCase> c = drawChangeOnce(rng, text, sprites, noDanceBackground, cartridge, {})) {
            return std::move(*c);
        }
    }
}

AimedEquipmentChangeCase drawAimedEquipmentChangeCase(std::mt19937& rng, const TextCorpus& text,
                                                      const MonsterSprites& sprites,
                                                      BattleBackgroundId noDanceBackground,
                                                      const assets::HiRomImage& cartridge, std::string_view row) {
    AimedEquipmentChangeCase drawn;
    drawn.row = row;
    for (int tried = 0; tried < kAimTries; ++tried) {
        std::optional<EquipmentChangeCase> c = drawChangeOnce(rng, text, sprites, noDanceBackground, cartridge, row);
        if (!c) {
            continue;
        }
        drawn.c = std::move(*c);
        const std::vector<std::string_view> reached = equipmentChangeReached(drawn.c);
        if (std::find(reached.begin(), reached.end(), row) != reached.end()) {
            drawn.reached = true;
            return drawn;
        }
    }
    return drawn;
}

PortEquipmentChange portEquipmentChange(const EquipmentChangeCase& c) {
    battle::BattleHooks hooks;
    const MonsterSprites sprites{};
    battle::CommandExecutor executor{hooks, noText(), sprites};
    PortEquipmentChange port;
    port.refreshed = c.step.state;
    port.refreshed.actorLeftBelowTheRecords = c.actorLeftByTheFrame;
    battle::applyEquipmentChanges(port.refreshed, executor);
    const CommandCase after{.step = LoopStep{.state = port.refreshed,
                                             .byteAboveRngPosition = c.step.byteAboveRngPosition},
                            .actor = c.actor,
                            .command = c.command};
    port.command = portCommand(after);
    return port;
}

std::string describe(const EquipmentChangeCase& c) {
    const battle::BattleState& state = c.step.state;
    std::string text = "flags";
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const auto at = static_cast<std::size_t>(position);
        text += " " + std::to_string(state.equipmentChangeFlags[at]);
        if (state.equipmentChangeFlags[at] != 0 && state.at(battle::BattlerSlot::character(position)).actor) {
            text += " (hands " + std::to_string(static_cast<int>(state.inventory.weaponHands[at].item)) + " and " +
                    std::to_string(static_cast<int>(state.inventory.shieldHands[at].item)) + ")";
        }
    }
    if (state.finalBattleChain && state.formation != state.startingFormation) {
        text += ", a later final stage";
    }
    if (c.actorLeftByTheFrame) {
        text += ", " + std::to_string(*c.actorLeftByTheFrame) + " left below the first record";
    }
    const CommandCase after{.step = c.step, .actor = c.actor, .command = c.command};
    return text + "; then " + describe(after);
}

std::span<const std::string_view> equipmentChangeReachRows() { return allChangeRows(); }

std::vector<std::string_view> equipmentChangeReached(const EquipmentChangeCase& c) {
    const battle::BattleState& state = c.step.state;
    const PortEquipmentChange port = portEquipmentChange(c);
    std::vector<std::string_view> reached;
    int refreshed = 0;
    // The hands each member flagged 1 holds against the ones its record names: the menu changed them where
    // the two part.
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const auto at = static_cast<std::size_t>(position);
        const std::uint8_t flag = state.equipmentChangeFlags[at];
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        const battle::Battler& member = state.at(slot);
        if (flag == 0) {
            continue;
        }
        if (!member.actor) {
            reached.push_back(kChangeRows[kEmptySlotRow]);
            continue;
        }
        if (!member.record) {
            continue;
        }
        ++refreshed;
        if (member.status.has(StatusId::IMP)) {
            reached.push_back(kChangeRows[kImpRow]);
        }
        if (member.mayHoldTwoWeapons) {
            reached.push_back(kChangeRows[kGenjiGloveRow]);
        }
        if (flag == kTwoStatusChanges) {
            reached.push_back(kChangeRows[kFlagOfTwoRow]);
            continue;
        }
        if (const std::optional<ItemMenuWrite>& written = c.menuWrites[at]) {
            const bool listItemFirst = written->chosenFirst == battle::ChosenFirst::TheListItem;
            if (written->form == ItemMenuWrite::Form::ListPlacesSwapped) {
                reached.push_back(kChangeRows[kListPlacesSwappedRow]);
            } else if (written->form == ItemMenuWrite::Form::HandTraded && !written->sameItem) {
                reached.push_back(kChangeRows[listItemFirst ? kListItemFirstRow : kHandFirstRow]);
            }
            if (written->listFull) {
                reached.push_back(kChangeRows[listItemFirst ? kListFullOverwrittenRow : kListFullDroppedRow]);
            }
        }
        const game::CharacterRecord& record = state.party.characters[*member.record];
        const battle::BattleItem& weaponHand = state.inventory.weaponHands[at];
        const battle::BattleItem& shieldHand = state.inventory.shieldHands[at];
        const battle::BattleItem weaponBefore{.item = record.weapon, .quantity = 1};
        const battle::BattleItem shieldBefore{.item = record.shield, .quantity = 1};
        switch (handsChangedFrom(weaponBefore, shieldBefore, weaponHand, shieldHand)) {
            case HandsChanged::Unchanged: reached.push_back(kChangeRows[kUnchangedRow]); break;
            case HandsChanged::Swapped: reached.push_back(kChangeRows[kSwappedRow]); break;
            case HandsChanged::Traded: reached.push_back(kChangeRows[kTradedRow]); break;
            case HandsChanged::Emptied: reached.push_back(kChangeRows[kEmptiedRow]); break;
        }
    }
    if (refreshed >= 2) {
        reached.push_back(kChangeRows[kTwoRefreshedRow]);
    }
    if (c.actorLeftByTheFrame) {
        reached.push_back(kChangeRows[kHandedRow]);
    }
    if (const std::optional<battle::BattlerSlot> last = refreshedLast(state); last && state.at(*last).actor) {
        const battle::Hand& shield = port.refreshed.at(*last).shieldHand;
        if (shield.item == ItemId::EMPTY) {
            reached.push_back(kChangeRows[kNothingInTheShieldHandRow]);
        } else if (getItemProperties(shield.item).typeAndUsage.type() == ItemType::WEAPON) {
            reached.push_back(kChangeRows[kSecondWeaponRow]);
        } else if (getItemProperties(shield.item).typeAndUsage.type() == ItemType::SHIELD) {
            reached.push_back(kChangeRows[kShieldRow]);
        }
    }
    const auto id = static_cast<std::size_t>(c.command.command);
    if (id < afterRefreshNames().size()) {
        reached.emplace_back(afterRefreshNames()[id]);
    }
    return reached;
}

CommandListsCase drawCommandListsCase(std::mt19937& rng, const TextCorpus& text, const MonsterSprites& sprites,
                                      BattleBackgroundId noDanceBackground, const assets::HiRomImage& cartridge) {
    while (true) {
        if (std::optional<CommandListsCase> c = drawListsOnce(rng, text, sprites, noDanceBackground, cartridge, {})) {
            return std::move(*c);
        }
    }
}

AimedCommandListsCase drawAimedCommandListsCase(std::mt19937& rng, const TextCorpus& text,
                                                const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                                const assets::HiRomImage& cartridge, std::string_view row) {
    AimedCommandListsCase drawn;
    drawn.row = row;
    for (int tried = 0; tried < kAimTries; ++tried) {
        std::optional<CommandListsCase> c = drawListsOnce(rng, text, sprites, noDanceBackground, cartridge, row);
        if (!c) {
            continue;
        }
        drawn.c = std::move(*c);
        const std::vector<std::string_view> reached = commandListsReached(drawn.c);
        if (std::find(reached.begin(), reached.end(), row) != reached.end()) {
            drawn.reached = true;
            return drawn;
        }
    }
    return drawn;
}

std::vector<battle::BattlerSlot> listedMembers(const CommandListsCase& c) {
    std::vector<battle::BattlerSlot> members;
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        if (c.step.state.at(slot).actor) {
            members.push_back(slot);
        }
    }
    return members;
}

battle::BattleState portCommandList(const CommandListsCase& c, battle::BattlerSlot member) {
    battle::BattleState state = c.step.state;
    battle::refreshCommandMenu(state, member);
    return state;
}

battle::BattleState portEnabledMagic(const CommandListsCase& c, battle::BattlerSlot member) {
    battle::BattleState state = c.step.state;
    battle::refreshCastableSpells(state, member);
    return state;
}

std::string describe(const CommandListsCase& c) {
    const battle::BattleState& state = c.step.state;
    std::string text = "morph supply " + std::to_string(state.party.morphSupply) + ":";
    for (const battle::BattlerSlot slot : listedMembers(c)) {
        const battle::Battler& member = state.at(slot);
        text += " " + slotText(slot) + " mp " + std::to_string(member.mp) + " commands";
        for (const battle::MenuCommand& row : member.commands) {
            text += " " + std::to_string(static_cast<int>(row.command));
        }
        text += " statuses " + statusesText(member.status);
        if (state.espersSummoned.has(slot)) {
            text += " esper summoned";
        }
        text += ",";
    }
    return text;
}

std::span<const std::string_view> commandListsReachRows() { return kListsRows; }

std::vector<std::string_view> commandListsReached(const CommandListsCase& c) {
    const battle::BattleState& state = c.step.state;
    std::vector<std::string_view> reached;
    const auto reach = [&](ListsRow row) {
        if (std::find(reached.begin(), reached.end(), kListsRows[row]) == reached.end()) {
            reached.push_back(kListsRows[row]);
        }
    };
    for (const battle::BattlerSlot slot : listedMembers(c)) {
        const battle::Battler& member = state.at(slot);
        if (!member.record) {
            continue;
        }
        const bool imp = member.status.has(StatusId::IMP);
        const bool mute = member.status.has(StatusId::SILENCE);
        if (imp) reach(kListsImpRow);
        if (mute) reach(kMuteRow);
        const auto holds = [&](WeaponFlags flag) {
            return member.weaponHand.weaponFlags.has(flag) || member.shieldHand.weaponFlags.has(flag);
        };
        for (const battle::MenuCommand& row : member.commands) {
            if (row.command == Id::NONE) {
                reach(kEmptyRowRow);
                continue;
            }
            if (imp && !battleCommandProperties(row.command).flags.has(BattleCommandFlags::IMP)) {
                continue;
            }
            switch (row.command) {
                case Id::MORPH:
                    reach(state.party.morphSupply < battle::kMorphSupplyToMorph ? kMorphGrayedRow : kMorphEnabledRow);
                    break;
                case Id::RUNIC: reach(holds(WeaponFlags::RUNIC) ? kRunicWithRow : kRunicWithoutRow); break;
                case Id::BUSHIDO: reach(holds(WeaponFlags::SWDTECH) ? kBushidoWithRow : kBushidoWithoutRow); break;
                case Id::MAGIC:
                case Id::X_MAGIC:
                case Id::LORE:
                    if (mute) reach(kSpellsWhileMuteRow);
                    break;
                case Id::FIGHT:
                case Id::CAPTURE:
                    if (member.relicEffects4.has(RelicEffect4::FIGHT_TO_X_FIGHT)) reach(kOfferingRow);
                    break;
                default: break;
            }
        }
        if (member.mp >= kMpCapped) {
            reach(kMpCappedRow);
        }
        const int limit = std::min<int>(member.mp + 1, kMpCapped);
        const auto costs = [&](const battle::SpellListEntry& entry, bool isSpell) {
            if (imp && !(isSpell && entry.spell == AttackId::IMP)) {
                return;
            }
            if (imp && isSpell && entry.mpCost < limit) {
                reach(kImpsOwnSpellRow);
            }
            if (entry.mpCost + 1 == limit && member.mp < kMpCapped) {
                reach(kExactlyTheMpRow);
            }
            if (entry.mpCost == limit && member.mp < kMpCapped) {
                reach(kOnePastTheMpRow);
            }
        };
        for (const auto& entry : member.spells.magic) {
            if (entry) costs(*entry, true);
        }
        for (const auto& entry : member.spells.lores) {
            if (entry) costs(*entry, false);
        }
        if (member.spells.esper) {
            if (state.espersSummoned.has(slot)) {
                reach(kEsperSummonedRow);
            } else if (!imp && member.spells.summon.mpCost < limit) {
                reach(kEsperCastableRow);
            }
        }
    }
    return reached;
}

}  // namespace ostinato::trace
