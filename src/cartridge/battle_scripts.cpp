// What a script's animations write for the graphics program as they play: the rows the Row command and R. Polarity
// walk, and the background a dance changes.

#include "cartridge/battle.h"

#include <cstdint>
#include <span>
#include <variant>

#include "battle/battle_script.h"
#include "battle/battler_set.h"
#include "data/attack_animations.h"
#include "data/battle_gfx_tables.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/battle_command_id.h"

#include "cartridge/cells/battle/looks.h"
#include "cartridge/cells/battle/shown_party.h"

namespace ostinato::cartridge {

using namespace cells;

void Battle::toggleTheRowsTheScriptWalks(std::span<const ScriptCommandRead> script) {
    const auto toggleTheRow = [&](int position) {
        const std::uint32_t row = kPartyBlock + static_cast<std::uint32_t>(position) * kPartyBlockBytes + kPartyBlockRow;
        writeByte(row, static_cast<std::uint8_t>(readByte(row) ^ kPartyBlockBackRow));
    };
    for (const ScriptCommandRead& read : script) {
        const auto* animation = read.command ? std::get_if<battle::AttackAnimation>(&*read.command) : nullptr;
        if (animation == nullptr) {
            continue;
        }
        const auto* command = std::get_if<BattleCommandId>(&animation->what);
        const battle::AttackAnimationParams& params = animation->params;
        if (command == nullptr || *command == battle::kNothingShown) {
            continue;
        }
        // The Row command's animation walks its attacker; a monster attacker walks nowhere and writes nothing
        // (CmdAnim_14 :27184-27197).
        if (*command == BattleCommandId::ROW) {
            if (!params.attackerIsMonster && params.attacker.isCharacter()) {
                toggleTheRow(params.attacker.position());
            }
            continue;
        }
        // R. Polarity's animation runs a thread for each target in the aimed word, the reflect script for one it bounced
        // off and the shield script for a block of type 3 in its place (InitAnim :25747-25767); its script's $80/$54
        // toggles the row of the thread's target when that is a party member (:30661-30673).
        if (!animationWalksTheTargetsToTheOtherRow(animation->attack)) {
            continue;
        }
        for (int position = 0; position < battle::kPartySlots; ++position) {
            const battle::BattlerSlot member = battle::BattlerSlot::character(position);
            if (params.targets.has(member) && !params.reflectedOff.has(member) &&
                params.blocks[static_cast<std::size_t>(position)] != battle::BlockShown::Shield) {
                toggleTheRow(position);
            }
        }
    }
}

void Battle::layTheBackgroundTheScriptChanges(std::span<const ScriptCommandRead> script) {
    for (const ScriptCommandRead& read : script) {
        const auto* animation = read.command ? std::get_if<battle::AttackAnimation>(&*read.command) : nullptr;
        const auto* command = animation != nullptr ? std::get_if<BattleCommandId>(&animation->what) : nullptr;
        if (command == nullptr || *command != BattleCommandId::DANCE || !animation->newBackground) {
            continue;
        }
        // The dance's fourth byte, not $FF (the decode leaves newBackground empty for $FF), laid unless the
        // cartridge's run keeps the background shown as it stands, read at its byte past the table too (CmdAnim_13
        // :27730-27738).
        const auto shown = static_cast<BattleBackgroundId>(readByte(kBackgroundShown));
        if (!danceKeepsBackground(danceKeptRun_, shown)) {
            writeByte(kBackgroundShown, static_cast<std::uint8_t>(*animation->newBackground));
        }
    }
}

}  // namespace ostinato::cartridge
