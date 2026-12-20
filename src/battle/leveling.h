// A character's level-up: one level more, the maximum HP and MP it gains, and the equipped esper's
// level-up bonus.
//
// A won battle adds its experience to each party member's record and then, for as long as a
// record's experience reaches the total for its next level, levels it up once more. Each level-up
// raises the level first and reads the HP and MP gained on reaching the new level
// (levelUpHp()/levelUpMp() in data/level_up.h). The equipped esper's bonus (EsperProperties::bonus,
// read from the esper properties of the record's esper number) then raises the HP or MP gained, or
// raises one stat. The new maximums stop at game::kMaxHp and game::kMaxMp.
//
//     game::CharacterRecord& record = party.characters[0];
//     if (record.level < kMaxLevel) {
//         battle::levelUp(record, GameVersion::US_1_1, state.esperProperties);
//     }
//
// The percentage bonuses are 256ths of the gain: "+10%" adds 26/256 of it (10.16 %), "+30%" 78/256
// (30.47 %) and "+50%" half, each at least 1; "+100%" doubles the HP gain. A stat bonus adds 1 or 2
// within the stat's byte and stops at 128, so a stat of 254 or 255 comes round to 0 or 1. LV_30 and
// LV_50 change nothing here.
//
// A level the story gives a character is not a level-up: it sums the curves with no esper bonus.
//
// The behavior, and the line in the original each rule comes from, is specified in
// docs/contracts/battle_espers.md.
#pragma once

#include <span>

#include "battle/past_a_table.h"
#include "data/esper_properties.h"
#include "game/character_record.h"
#include "ostinato/esper_bonus.h"
#include "ostinato/game_version.h"

namespace ostinato::battle {

// The maximum HP and MP one level-up adds.
struct LevelUpGains {
    int hp = 0;
    int mp = 0;
};

// The four stat bytes a level-up's stat bonuses raise: vigor, speed, stamina and magic power. For a record
// the party holds they are its own (ownStatBonusTargets()). For the record past the party's records, which a
// seated character no record holds levels up through (battle/past_the_records.h), only vigor is its own: each
// stat past vigor lies one byte further on, and from there that comes round to the party's first record, so
// its speed, stamina and magic power bonuses raise the first record's vigor, speed and stamina
// (statBonusTargetsPastTheRecords()).
//
//     game::CharacterRecord& past = state.pastTheRecords.recordForNoRecord;
//     battle::levelUp(past, state.version, state.esperProperties,
//                     battle::statBonusTargetsPastTheRecords(past, state.party.characters[0]));
struct StatBonusTargets {
    std::uint8_t* vigor = nullptr;
    std::uint8_t* speed = nullptr;
    std::uint8_t* stamina = nullptr;
    std::uint8_t* magicPower = nullptr;
};

[[nodiscard]] StatBonusTargets ownStatBonusTargets(game::CharacterRecord& record);
[[nodiscard]] StatBonusTargets statBonusTargetsPastTheRecords(game::CharacterRecord& pastTheRecords,
                                                              game::CharacterRecord& firstRecord);

// Whether a level-up with this bonus jumps past the seventeen bonuses (battle/past_a_table.h): a byte from 17 to
// 127. A byte of 128 or more, NONE among them, is no bonus.
[[nodiscard]] constexpr bool jumpsPastTheBonusTable(EsperBonus bonus) {
    const auto byte = static_cast<std::uint8_t>(bonus);
    return (byte & kPastATableNoneBit) == 0 && byte >= kLevelUpBonuses;
}

// One esper bonus applied to a level-up: a percentage bonus raises `gains`, a stat bonus raises
// that stat of `stats` (or of `record`'s own). LV_30 and LV_50 change nothing, and neither does a
// byte of 128 or more. A bonus past the table throws std::logic_error: the battle hands the battle to
// the cartridge before such a level-up (reachEarnedLevels() in battle/battle_end.h).
void applyEsperBonus(EsperBonus bonus, LevelUpGains& gains, const StatBonusTargets& stats);
void applyEsperBonus(EsperBonus bonus, LevelUpGains& gains, game::CharacterRecord& record);

// One level-up of `record`, with the bonus of its equipped esper's properties in `espers` (indexed by
// esper number; a battle's BattleState::esperProperties), its stat bonus raising `stats` (the record's
// own when not given). The MP gained comes from `version`'s curve. The level must be below kMaxLevel
// (data/level_up.h); the game never levels up a character at 99. A level of 0, which only the record for
// no record can hold (battle/past_the_records.h), becomes 1 and gains the curves' level-1 rows: 70 HP and
// 88 MP before the esper's bonus.
void levelUp(game::CharacterRecord& record, GameVersion version,
             std::span<const EsperProperties, kEsperNumbers> espers = compiledEsperProperties());
void levelUp(game::CharacterRecord& record, GameVersion version, std::span<const EsperProperties, kEsperNumbers> espers,
             const StatBonusTargets& stats);

}  // namespace ostinato::battle
