#include "cartridge/read/shown_battle.h"

#include <cstddef>
#include <cstdint>
#include <vector>

#include "cartridge/cells/ai/ai.h"
#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/shown_party.h"
#include "cartridge/cells/battle/state.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/ending/ending.h"
#include "cartridge/cells/ending/party.h"
#include "cartridge/cells/ending/records.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/lay/bytes.h"
#include "cartridge/read/past_the_records.h"
#include "cartridge/read/reads.h"
#include "cartridge/read/shown_party.h"
#include "game/character_record.h"
#include "game/configuration.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/monster_id.h"

namespace ostinato::cartridge {

using namespace cells;

namespace {

// A battler set from a word holding the party members' bits in its low byte and the monsters' in its high byte,
// the bits past the slots left out.
battle::BattlerSet slotsIn(std::uint16_t word) {
    const auto party = static_cast<std::uint16_t>(word & kPartySlotBits);
    const auto monsters = static_cast<std::uint16_t>(word & (kMonsterSlotBits << 8));
    return detail::setOf(static_cast<std::uint16_t>(party | monsters));
}

battle::BattlerSet monstersIn(std::uint8_t byte) {
    return detail::setOf(static_cast<std::uint16_t>((byte & kMonsterSlotBits) << 8));
}

StatusSet statusesAt(retropp::Vm& vm, std::uint32_t firstTwo, std::uint32_t lastTwo) {
    StatusSet statuses;
    statuses.bytes[0] = byteAt(vm, firstTwo);
    statuses.bytes[1] = byteAt(vm, firstTwo + 1);
    statuses.bytes[2] = byteAt(vm, lastTwo);
    statuses.bytes[3] = byteAt(vm, lastTwo + 1);
    return statuses;
}

// The record a record offset names: one of the sixteen, at its start.
std::optional<std::size_t> recordAt(std::uint16_t offset) {
    if (offset == kNoRecordOffset || offset % game::kRecordBytes != 0 ||
        offset / game::kRecordBytes >= game::kCharacterRecords) {
        return std::nullopt;
    }
    return offset / game::kRecordBytes;
}

}  // namespace

battle::ShownBattle shownBattleFrom(Machine& machine, GameVersion version,
                                    const std::optional<battle::BattleOutcome>& endingPlayed) {
    retropp::Vm& vm = machine.vm();
    const ShownPartyCells shownParty = shownPartyOn(vm);

    game::Configuration config;
    for (std::uint32_t at = 0; at < kConfigurationSettingsBytes; ++at) {
        game::setByte(config, static_cast<game::ConfigurationByte>(at), byteAt(vm, kConfiguration + at));
    }

    battle::ShownBattle shown{
        .version = version,
        .formation = static_cast<FormationId>(wordAt(vm, kFormation)),
        .colosseum = byteAt(vm, kColosseumCell) == kInTheColosseum,
        .battleType = static_cast<battle::BattleType>(byteAt(vm, kBattleType)),
        .backgroundShown = static_cast<BattleBackgroundId>(shownParty.backgroundShown),
        .messageSpeed = config.messageSpeed,
        .gaugeShown = byteAt(vm, kGaugeShown) == kGaugeShownByte,
        .monstersStanding = monstersIn(byteAt(vm, kMonstersStanding)),
        .monstersFallen = monstersIn(byteAt(vm, kMonstersFallen)),
        .countedInBattle = slotsIn(wordAt(vm, kReachSecond)),
        .awayFromTheField = slotsIn(wordAt(vm, kAwayFromTheField)),
        .pastTheRecords = pastTheRecordsOn(vm),
        .endingPlayed = endingPlayed,
    };
    for (const std::uint8_t line : shownParty.hudLineOrder) {
        if (line != kNoHudLine) {
            shown.hudLines.push_back(line);
        }
    }

    const battle::BattlerSet enemies = slotsIn(wordAt(vm, kEnemyCharacters));
    for (std::size_t i = 0; i < shown.battlers.size(); ++i) {
        const battle::BattlerSlot slot = battle::BattlerSlot::fromIndex(static_cast<int>(i));
        const auto at = static_cast<std::uint32_t>(i * 2);
        battle::ShownBattler& battler = shown.battlers[i];
        battler.present = (byteAt(vm, kOnTheField + at) & kPresentBit) != 0;
        battler.status = statusesAt(vm, kStatus12 + at, kStatus34 + at);
        battler.hp = wordAt(vm, kHp + at);
        battler.maxHp = wordAt(vm, kMaxHp + at);
        battler.gauge = battle::AtbGauge{.counter = wordAt(vm, kGauge + at)};
        battler.morphGauge = byteAt(vm, kMorphGauge + at);
        battler.nameHidden = (byteAt(vm, kMonsterFlags + at) & kNameHiddenBit) != 0;
        if (const std::uint16_t name = wordAt(vm, kNameShownAs + at); name != kNoNameShownAs) {
            battler.nameGroup = static_cast<MonsterId>(name);
        }
        if (slot.isMonster()) {
            if (const std::uint16_t monster = wordAt(vm, kMonsterIndex + at); monster != battle::kNoMonsterIndex) {
                battler.monster = static_cast<MonsterId>(monster);
            }
            continue;
        }
        const std::uint32_t block = kPartyBlock + static_cast<std::uint32_t>(slot.position()) * kPartyBlockBytes;
        battler.record = recordAt(wordAt(vm, kRecordOffset + at));
        if (const std::uint8_t graphics = byteAt(vm, block); graphics != kPartyBlockFill) {
            battler.graphics = static_cast<CharacterGfxId>(graphics);
        }
        battler.backRowShown = byteAt(vm, block + kPartyBlockRow) == kPartyBlockBackRow;
        battler.actsAsEnemy = enemies.has(slot);
        shown.statusesForThePresentation[static_cast<std::size_t>(slot.position())] =
            statusesAt(vm, kStatusesForTheGraphics12 + at, kStatusesForTheGraphics34 + at);
    }

    for (std::size_t i = 0; i < shown.records.size(); ++i) {
        const game::CharacterRecord record = game::recordFromBytes(
            bytesAt(vm, kCharacterRecords + static_cast<std::uint32_t>(i * game::kRecordBytes),
                    static_cast<std::uint32_t>(game::kRecordBytes)));
        shown.records[i] = battle::ShownRecord{.actor = record.actor, .name = record.name};
    }
    return shown;
}

}  // namespace ostinato::cartridge
