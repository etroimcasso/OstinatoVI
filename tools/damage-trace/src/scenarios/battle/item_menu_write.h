// What the battle's Item menu wrote for one party member, as a drawn case or a played battle draws it through the
// menu's own writes (battle/item_menu_writes.h).
//
//     const ItemMenuWrite written = drawHandsAsTheItemMenuLeavesThem(rng, state, member);
//     if (written.form == ItemMenuWrite::Form::HandTraded && written.listFull) { /* the old record found no place */ }
#pragma once

#include <cstdint>

#include "battle/item_menu_writes.h"

namespace ostinato::trace {

// Nothing but the flag, the two hands swapped, two places of the list swapped, or a hand traded with a place in the
// order the player chose them — the same item the hand holds, or with the list full so the old record found no place.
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

}  // namespace ostinato::trace
