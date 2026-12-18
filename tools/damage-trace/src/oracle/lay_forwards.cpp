// The oracle's writers of a battle into the cells, each the port's cartridge::StateLayer laying through this
// oracle's cells.

#include "oracle/damage_oracle.h"

#include <array>

#include "battle/battle_inventory.h"
#include "battle/battle_state.h"
#include "battle/items_obtained.h"
#include "battle/past_the_records.h"
#include "game/character_record.h"

namespace ostinato::trace {

void DamageOracle::writeBattleState(const battle::BattleState& state) { layer_.writeBattleState(state); }
void DamageOracle::writeStartScenario(const StartScenario& scenario) { layer_.writeStartScenario(scenario); }
void DamageOracle::writePastTheRecords(const battle::PastTheRecords& past) { layer_.writePastTheRecords(past); }
void DamageOracle::writeAttackCells(const DamageScenario& scenario) { layer_.writeAttackCells(scenario); }
void DamageOracle::writeScenario(const DamageScenario& scenario) { layer_.writeScenario(scenario); }
void DamageOracle::writeTargetCells(const DamageScenario& scenario) { layer_.writeTargetCells(scenario); }
void DamageOracle::writeApplyCells(const DamageScenario& scenario) { layer_.writeApplyCells(scenario); }
void DamageOracle::writeAimCells(const DamageScenario& scenario) { layer_.writeAimCells(scenario); }
void DamageOracle::writeStatusCells(const DamageScenario& scenario) { layer_.writeStatusCells(scenario); }
void DamageOracle::writeEffectCells(const DamageScenario& scenario) { layer_.writeEffectCells(scenario); }
void DamageOracle::writeTargetEffectCells(const DamageScenario& scenario) { layer_.writeTargetEffectCells(scenario); }
void DamageOracle::writeAiCells(const AiScenario& scenario) { layer_.writeAiCells(scenario); }
void DamageOracle::writeAiScriptCells(const battle::BattleState& state) { layer_.writeAiScriptCells(state); }
void DamageOracle::writePartyMembership(const game::Party& party) { layer_.writePartyMembership(party); }
void DamageOracle::writeEndingScenario(const EndingScenario& scenario) { layer_.writeEndingScenario(scenario); }
void DamageOracle::writeParty(const PartyCells& cells) { layer_.writeParty(cells); }
void DamageOracle::writeItemsObtained(const battle::ItemsObtained& list) { layer_.writeItemsObtained(list); }
void DamageOracle::writeItemsObtainedTail(const battle::ItemsObtainedTail& tail) { layer_.writeItemsObtainedTail(tail); }
void DamageOracle::writeInventory(const std::array<battle::BattleItem, game::kInventorySlots>& inventory) {
    layer_.writeInventory(inventory);
}

}  // namespace ostinato::trace
