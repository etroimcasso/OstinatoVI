#include "cartridge/read/records.h"

#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>

#include "battle/battler_set.h"
#include "battle/player_intake.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/battle_slot_mask.h"

namespace ostinato::cartridge {

namespace {

constexpr std::uint8_t kNoRecord = 0xFF;

battle::BattlerSet targetsIn(std::uint8_t characters, std::uint8_t monsters) {
    return battle::BattlerSet{BattleSlotMask(characters), BattleSlotMask(monsters)};
}

}  // namespace

std::optional<battle::PlayerAction> playerRecordOf(std::span<const std::uint8_t, cells::kPlayerRecordSize> bytes) {
    if (bytes[0] == kNoRecord) {
        return std::nullopt;
    }
    if (bytes[0] >= battle::kPartySlots) {
        throw std::invalid_argument("a player's record names party slot " + std::to_string(bytes[0]) +
                                    ", which no party member holds");
    }
    return battle::PlayerAction{.character = battle::BattlerSlot::character(bytes[0]),
                                .command = static_cast<BattleCommandId>(bytes[1]),
                                .attack = static_cast<AttackId>(bytes[2]),
                                .targets = targetsIn(bytes[3], bytes[4]),
                                .secondAttack = static_cast<AttackId>(bytes[5]),
                                .secondTargets = targetsIn(bytes[6], bytes[7])};
}

}  // namespace ostinato::cartridge
