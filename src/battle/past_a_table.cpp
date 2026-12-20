#include "battle/past_a_table.h"

#include <algorithm>

#include "battle/battle_state.h"
#include "data/esper_properties.h"

namespace ostinato::battle {

namespace {

// An esper byte that names no esper and no bonus row the cartridge holds: 27 to 127.
bool namesAnEsperPastTheEspers(const EquippedEsper& esper) {
    return esper.isEquipped() && esper.number() >= kEsperProperties.size();
}

bool reachesAJump(const game::CharacterRecord& record) {
    return namesAnEsperPastTheEspers(record.esper) ||
           std::any_of(record.commands.begin(), record.commands.end(), jumpsPastTheCommandTable);
}

}  // namespace

bool jumpsArePossible(const BattleState& state) {
    for (int position = 0; position < kPartySlots; ++position) {
        const Battler& member = state.at(BattlerSlot::character(position));
        if (member.actor && !member.record) {
            return true;
        }
    }
    return std::any_of(state.party.characters.begin(), state.party.characters.end(), reachesAJump);
}

}  // namespace ostinato::battle
