#include "battle/shown_battle.h"

#include <cstddef>
#include <string>

#include "battle/presentation.h"

namespace ostinato::battle {

ShownBattle shownBattleOf(const BattleState& battle) {
    ShownBattle shown{
        .version = battle.version,
        .formation = battle.formation,
        .colosseum = battle.colosseum,
        .battleType = battle.battleType,
        .backgroundShown = battle.backgroundShown,
        .messageSpeed = battle.party.config.messageSpeed,
        .gaugeShown = battle.config.gaugeShown,
        .monstersStanding = battle.monstersStanding,
        .monstersFallen = battle.monstersFallen,
        .countedInBattle = battle.countedInBattle,
        .awayFromTheField = battle.awayFromTheField,
        .hudLines = hudLineOrder(battle),
        .statusesForThePresentation = battle.statusesForThePresentation,
        .pastTheRecords = battle.pastTheRecords,
        .endingPlayed = battle.ending ? battle.outcome : std::nullopt,
    };
    for (std::size_t i = 0; i < shown.battlers.size(); ++i) {
        const Battler& battler = battle.battlers[i];
        shown.battlers[i] = ShownBattler{
            .present = battler.present,
            .record = battler.record,
            .graphics = battler.graphics,
            .monster = battler.monster,
            .nameGroup = battler.nameGroup,
            .nameHidden = battler.nameHidden,
            .status = battler.status,
            .hp = battler.hp,
            .maxHp = battler.maxHp,
            .gauge = battler.gauge,
            .morphGauge = battler.morphGauge,
            .backRowShown = battler.backRowShown,
            .actsAsEnemy = battler.actsAsEnemy,
        };
    }
    for (std::size_t i = 0; i < shown.records.size(); ++i) {
        const game::CharacterRecord& record = battle.party.characters[i];
        shown.records[i] = ShownRecord{.actor = record.actor, .name = record.name};
    }
    return shown;
}

std::string shownBattleDifferences(const ShownBattle& a, const ShownBattle& b) {
    std::string out;
    const auto note = [&](bool same, const std::string& field) {
        if (!same) {
            out += " " + field;
        }
    };
    note(a.version == b.version, "version");
    note(a.formation == b.formation, "formation");
    note(a.colosseum == b.colosseum, "colosseum");
    note(a.battleType == b.battleType, "battleType");
    note(a.backgroundShown == b.backgroundShown, "backgroundShown");
    note(a.records == b.records, "records");
    note(a.messageSpeed == b.messageSpeed, "messageSpeed");
    note(a.gaugeShown == b.gaugeShown, "gaugeShown");
    note(a.monstersStanding == b.monstersStanding, "monstersStanding");
    note(a.monstersFallen == b.monstersFallen, "monstersFallen");
    note(a.countedInBattle == b.countedInBattle, "countedInBattle");
    note(a.awayFromTheField == b.awayFromTheField, "awayFromTheField");
    note(a.hudLines == b.hudLines, "hudLines");
    note(a.statusesForThePresentation == b.statusesForThePresentation, "statusesForThePresentation");
    note(a.pastTheRecords == b.pastTheRecords, "pastTheRecords");
    note(a.endingPlayed == b.endingPlayed, "endingPlayed");
    for (std::size_t i = 0; i < a.battlers.size(); ++i) {
        const ShownBattler& x = a.battlers[i];
        const ShownBattler& y = b.battlers[i];
        const std::string slot = "battlers[" + std::to_string(i) + "].";
        note(x.present == y.present, slot + "present");
        note(x.record == y.record, slot + "record");
        note(x.graphics == y.graphics, slot + "graphics");
        note(x.monster == y.monster, slot + "monster");
        note(x.nameGroup == y.nameGroup, slot + "nameGroup");
        note(x.nameHidden == y.nameHidden, slot + "nameHidden");
        note(x.status == y.status, slot + "status");
        note(x.hp == y.hp, slot + "hp");
        note(x.maxHp == y.maxHp, slot + "maxHp");
        note(x.gauge == y.gauge, slot + "gauge");
        note(x.morphGauge == y.morphGauge, slot + "morphGauge");
        note(x.backRowShown == y.backRowShown, slot + "backRowShown");
        note(x.actsAsEnemy == y.actsAsEnemy, slot + "actsAsEnemy");
    }
    return out;
}

}  // namespace ostinato::battle
