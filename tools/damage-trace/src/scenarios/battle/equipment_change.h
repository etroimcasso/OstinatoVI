// The equipment refresh the loop's head makes for every party slot whose flag is set, with a command by a
// refreshed party member after it; and a party member's command rows and spells enabled or grayed. Each is
// run alone on a loop step of a drawn battle: the cases, the port's side of each, and the rows of their
// sweeps' reach tables.
//
//     std::mt19937 rng{seed};
//     const EquipmentChangeCase change = drawEquipmentChangeCase(rng, text, sprites, noDanceBackground, cartridge);
//     const std::string parted = oracle.checkEquipmentChange(change);   // against portEquipmentChange()
//
//     const CommandListsCase lists = drawCommandListsCase(rng, text, sprites, noDanceBackground, cartridge);
//     const std::string grayed = oracle.checkCommandLists(lists);      // against portCommandLists()
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets/rom_reader.h"
#include "battle/actions.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/item_menu_writes.h"
#include "data/monster_sprites.h"
#include "data/text_corpus.h"
#include "ostinato/battle_background_id.h"

#include "scenarios/battle/battle_draw.h"
#include "scenarios/battle/commands.h"

namespace ostinato::trace {

// What the battle's Item menu wrote for one party member (battle/item_menu_writes.h): nothing but the flag, the two
// hands swapped, two places of the list swapped, or a hand traded with a place in the order the player chose them —
// the same item the hand holds, or with the list full so the old record found no place.
struct ItemMenuWrite {
    enum class Form : std::uint8_t { TheFlagAlone, HandsSwapped, ListPlacesSwapped, HandTraded };
    Form form = Form::TheFlagAlone;
    battle::ChosenFirst chosenFirst = battle::ChosenFirst::TheListItem;
    bool sameItem = false;
    bool listFull = false;
};

// Whether the write sets the member's equipment-change flag: all but a list swap and the same item chosen with the
// list item first, which write nothing.
[[nodiscard]] bool flagsTheMember(const ItemMenuWrite& written);

// A loop step whose party slots' equipment-change flags (BattleState::equipmentChangeFlags) are set, and a
// command made after the refresh by a party member it refreshed, with the command's attack, targets and
// cost (CommandCase's). A slot whose record index is none is refreshed from the record below the first, whose
// actor is the byte the frame's work left there when `actorLeftByTheFrame` holds one and the frame interrupt's
// otherwise (battle::BattleInput::actorLeftBelowTheRecords).
struct EquipmentChangeCase {
    LoopStep step;
    battle::BattlerSlot actor = battle::BattlerSlot::character(0);
    battle::CommandAction command;
    std::optional<std::uint8_t> actorLeftByTheFrame;
    // What the Item menu wrote for each member flagged 1, by party slot.
    std::array<std::optional<ItemMenuWrite>, battle::kPartySlots> menuWrites{};
};

// One case drawn over drawLoopStep()'s state:
// - each party member seated, its flag 1 as the Item menu leaves it, one member in eight 2 as two status
//   changes leave it, and 0 otherwise, with one member at least flagged and standing;
// - a member flagged 1 has its records as the menu leaves them, written through the menu's own writes: as they
//   were one case in four (the menu sets the flag before anything is chosen), the two hands swapped one in four,
//   two places of the list swapped one in eight, and otherwise one hand traded with a place of the inventory
//   holding an item the member can hold there, or, one case in four, with an empty place — the list item or the
//   hand chosen first one in two, the place holding the hand's own item one in eight, the list filled first one in
//   sixteen so the old record finds no place; one such member in sixteen wears a Genji Glove first, so two weapons
//   may be held;
// - one case in eight drawn instead at the final battle's second stage or later (drawLaterFinalStageStep())
//   with every empty party slot's flag at $FF, as each stage's start leaves it;
// - then a command of any of the 31 ids made by a member flagged and standing, drawn as drawCommandCase()
//   draws a party member's command;
// - and where a slot whose record index is none is flagged, one case in two a byte the frame's work left below
//   the first record.
[[nodiscard]] EquipmentChangeCase drawEquipmentChangeCase(std::mt19937& rng, const TextCorpus& text,
                                                          const MonsterSprites& sprites,
                                                          BattleBackgroundId noDanceBackground,
                                                          const assets::HiRomImage& cartridge);

// The records of the party member in `slot`, who holds a record, as the battle's Item menu leaves them, drawn as
// drawEquipmentChangeCase() draws a flagged member's: a Genji Glove worn first one member in sixteen, then the
// form and the write. Returns what was written; a member the list offers no trade is left as they were, the flag
// alone.
ItemMenuWrite drawHandsAsTheItemMenuLeavesThem(std::mt19937& rng, battle::BattleState& state, battle::BattlerSlot slot);

// A case drawn for a row of the equipment sweep's table, and whether it reached the row.
struct AimedEquipmentChangeCase {
    EquipmentChangeCase c;
    std::string_view row;
    bool reached = false;
};

// One case drawn as drawEquipmentChangeCase() draws one, aimed at `row` (one of equipmentChangeReachRows()):
// the hands traded, swapped, left or emptied for their rows, a trade in the order its row names and with the list
// full for the two full rows, two places of the list swapped for theirs, a flag of 2, two members flagged, a step at a
// later final stage for an empty slot's row and, with a byte left below the first record, for the handed row,
// the shield hand's item a second weapon, a shield or none for theirs, and the command after it the row's for a
// command's row. Then drawn again whole — every draw from
// `rng`, in order — until equipmentChangeReached() names the row, at most kAimTries times; when none does, the
// last drawn is the case, with `reached` false.
[[nodiscard]] AimedEquipmentChangeCase drawAimedEquipmentChangeCase(std::mt19937& rng, const TextCorpus& text,
                                                                    const MonsterSprites& sprites,
                                                                    BattleBackgroundId noDanceBackground,
                                                                    const assets::HiRomImage& cartridge,
                                                                    std::string_view row);

// The port's refresh over the case (battle::applyEquipmentChanges()), and the case's command over the state
// it left (portCommand()'s).
struct PortEquipmentChange {
    battle::BattleState refreshed;
    PortCommand command;
};
[[nodiscard]] PortEquipmentChange portEquipmentChange(const EquipmentChangeCase& c);

[[nodiscard]] std::string describe(const EquipmentChangeCase& c);

// The rows of the equipment sweep's reach table, and the rows a case reaches.
[[nodiscard]] std::span<const std::string_view> equipmentChangeReachRows();
[[nodiscard]] std::vector<std::string_view> equipmentChangeReached(const EquipmentChangeCase& c);

// A loop step whose party members' command rows and spells are worked out again, each seated member's in
// turn.
struct CommandListsCase {
    LoopStep step;
};

// One case drawn over drawLoopStep()'s state, each party member seated given, each one case in four: Imp;
// Mute; a Runic weapon and a Bushido weapon, each one it can hold, in either hand of its record and its
// equipment worked out again; an Offering worn; the MP at the cost of a spell, the esper or a lore it holds,
// one more or one less; MP of 255 or more; the esper summoned. The Morph supply is drawn once for the step,
// one case in two 15 or 16 (the line Morph is grayed below), otherwise anything.
[[nodiscard]] CommandListsCase drawCommandListsCase(std::mt19937& rng, const TextCorpus& text,
                                                    const MonsterSprites& sprites, BattleBackgroundId noDanceBackground,
                                                    const assets::HiRomImage& cartridge);

// A case drawn for a row of the lists sweep's table, and whether it reached the row.
struct AimedCommandListsCase {
    CommandListsCase c;
    std::string_view row;
    bool reached = false;
};

// One case drawn as drawCommandListsCase() draws one, aimed at `row` (one of commandListsReachRows()): the
// condition the row names given to a member seated, and for a command's row the command in that member's
// menu. Then drawn again whole until commandListsReached() names the row, at most kAimTries times; when none
// does, the last drawn is the case, with `reached` false.
[[nodiscard]] AimedCommandListsCase drawAimedCommandListsCase(std::mt19937& rng, const TextCorpus& text,
                                                              const MonsterSprites& sprites,
                                                              BattleBackgroundId noDanceBackground,
                                                              const assets::HiRomImage& cartridge,
                                                              std::string_view row);

// The party members seated in the case's step, first to last: each is worked out alone.
[[nodiscard]] std::vector<battle::BattlerSlot> listedMembers(const CommandListsCase& c);

// The port's command rows (battle::refreshCommandMenu()) and spells (battle::refreshCastableSpells()) for
// `member` over the case's step: the state after each.
[[nodiscard]] battle::BattleState portCommandList(const CommandListsCase& c, battle::BattlerSlot member);
[[nodiscard]] battle::BattleState portEnabledMagic(const CommandListsCase& c, battle::BattlerSlot member);

[[nodiscard]] std::string describe(const CommandListsCase& c);

// The rows of the lists sweep's reach table, and the rows a case reaches.
[[nodiscard]] std::span<const std::string_view> commandListsReachRows();
[[nodiscard]] std::vector<std::string_view> commandListsReached(const CommandListsCase& c);

}  // namespace ostinato::trace
