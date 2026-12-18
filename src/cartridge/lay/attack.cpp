// The cells the attack frame reads, laid from a battle and the attack being worked out: every routine's cells of the
// attack, the frame's own flags and scratch, the lores and each battler's hands.

#include "cartridge/lay/state_layer.h"

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "retropp/memory_region.h"

#include "battle/attack.h"
#include "battle/battle_inventory.h"
#include "battle/battle_script.h"
#include "battle/battle_state.h"
#include "battle/battler_set.h"
#include "battle/items_obtained.h"
#include "data/ai_scripts.h"
#include "game/character_record.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/monster_id.h"

#include "cartridge/cells/damage/frame.h"
#include "cartridge/cells/damage/per_target.h"
#include "cartridge/cells/status/effects.h"
#include "cartridge/cells/status/status.h"
#include "cartridge/routines.h"
#include "cartridge/lay/bytes.h"

namespace ostinato::cartridge {

using namespace cells;
using namespace routines;
using namespace detail;

namespace {

// The frame's own cells (ExecAttack, battle/battle_main.asm:8015-8139, and the routines it calls):
// the targeting byte and the command's extra steps in direct page; the targets of the attack being
// made, the MP it costs, the name it is shown under, the command whose hands each attack loads, the
// attack re-aimed at random (negative: it is not), the battler Interceptor guards, and the attack as
// it was chosen; the battlers facing right (party members in the low byte, monsters in the high);
// Strago's slot times two; the lores the party knows and the lores seen this battle, three bytes each.
constexpr std::uint32_t kTargetingByte = kWorkRam + 0x00BB;
constexpr std::uint32_t kExtraMultiplier = kWorkRam + 0x00BD;
constexpr std::uint32_t kCurrentTargets = kWorkRam + 0x3A30;
constexpr std::uint32_t kMpCost = kWorkRam + 0x3A4C;
constexpr std::uint32_t kNameKind = kWorkRam + 0x3412;
constexpr std::uint32_t kFightCommand = kWorkRam + 0x3413;
constexpr std::uint32_t kStragoSlot = kWorkRam + 0x3007;
// The run difficulty, the byte after the monsters fallen (kMonstersFallen): read with it as a word.
constexpr std::uint32_t kRunDifficulty = kWorkRam + 0x3A3B;
constexpr std::uint32_t kHandHitRate = kWorkRam + 0x3B7C;
constexpr std::uint32_t kHandElement = kWorkRam + 0x3B90;
constexpr std::uint32_t kHandWeaponFlags = kWorkRam + 0x3BA4;
constexpr std::uint32_t kHandSpellCast = kWorkRam + 0x3D34;
constexpr std::uint32_t kHandBlockEffect = kWorkRam + 0x3CBC;
// The battle's lore list, one entry per lore: a known lore's number plus kLoreListFirstEntry, and
// 0xFF for a lore not known.
constexpr std::uint32_t kLoreList = kWorkRam + 0x310F;
constexpr std::uint8_t kLoreListFirstEntry = 0x37;

// The name kinds by the number ShowAttackNameTbl (battle_main.asm:8778-8787) gives them; the entry at
// 3 is a bare return that no command's start writes.
std::uint8_t nameKindByte(const std::optional<battle::AttackNameKind>& kind) {
    if (!kind) {
        return kNoOne;
    }
    switch (*kind) {
    case battle::AttackNameKind::Attack:
        return 0;
    case battle::AttackNameKind::Item:
        return 1;
    case battle::AttackNameKind::Esper:
        return 2;
    case battle::AttackNameKind::Bushido:
        return 4;
    case battle::AttackNameKind::Command:
        return 5;
    case battle::AttackNameKind::MonsterSpecialAttack:
        return 6;
    case battle::AttackNameKind::JokerDoom:
        return 7;
    case battle::AttackNameKind::Blitz:
        return 8;
    }
    return kNoOne;
}

std::optional<battle::BattlerSlot> stragoInParty(const battle::BattleState& state) {
    for (int position = 0; position < battle::kPartySlots; ++position) {
        const battle::BattlerSlot slot = battle::BattlerSlot::character(position);
        if (state.at(slot).actor == CharacterPropId::STRAGO) {
            return slot;
        }
    }
    return std::nullopt;
}

}  // namespace

void StateLayer::writeAttackCells(const DamageScenario& scenario) {
    writeScenario(scenario);
    writeTargetCells(scenario);
    writeApplyCells(scenario);
    writeStatusCells(scenario);
    writeAimCells(scenario);
    writeEffectCells(scenario);
    // writeApplyCells() writes the to-work-out word whole; the Air Anchor byte in its high byte is
    // written after it.
    writeTargetEffectCells(scenario);

    const battle::BattleState& state = scenario.state;
    const battle::AttackInFlight& attack = scenario.attack;
    writeInFlightByte(kTargetingByte, attack.targeting.bits);
    writeInFlightByte(kExtraMultiplier, static_cast<std::uint8_t>(attack.extraMultiplier));
    writeInFlightByte(kFirstAttackFlags, firstFlagsByte(attack));
    writeInFlightByte(kAttackFlags, secondFlagsByte(attack));
    writeInFlightWord(kCurrentTargets, maskOf(attack.scratch.currentTargets));
    // The frame loads, subtracts and clears the MP cost as a word; only that clear writes its high byte.
    writeInFlightWord(kMpCost, attack.scratch.mpCost);
    writeByte(kRunDifficulty, state.runDifficulty);
    writeInFlightByte(kNameKind, nameKindByte(attack.scratch.nameKind));
    writeInFlightByte(kFightCommand, attack.scratch.fightCommand ? static_cast<std::uint8_t>(*attack.scratch.fightCommand) : kNoOne);
    writeInFlightByte(kRandomizeTargets, attack.scratch.randomizeTargets ? 0 : kNoOne);
    writeByte(kInterceptorGuard, slotByte(state.scratch.interceptorGuarding));
    writeInFlightByte(kQueuedAttack, static_cast<std::uint8_t>(attack.queuedAttack));
    writeWord(kFacingRight, maskOf(state.facingRight));
    writeByte(kStragoSlot, slotByte(stragoInParty(state)));
    writeBytes(retropp::MemoryRegion{.at = kLoresKnown, .size = kLoreBytes}, loreBytes(state.party.loresKnown));
    writeBytes(retropp::MemoryRegion{.at = kLoresLearned, .size = kLoreBytes}, loreBytes(state.loresLearned));
    for (std::size_t lore = 0; lore < game::kLores; ++lore) {
        writeByte(kLoreList + static_cast<std::uint32_t>(lore),
                  state.party.loresKnown.test(lore) ? static_cast<std::uint8_t>(kLoreListFirstEntry + lore) : kNoOne);
    }
    // The sketch cell holds the sketcher while it makes the attack its sketch caught.
    std::optional<battle::BattlerSlot> sketched = attack.scratch.sketcher;
    if (!sketched && attack.scratch.sketch) {
        sketched = attack.scratch.sketch->monster;
    }
    writeInFlightByte(kSketched, slotByte(sketched));
    // The script starts empty: the frame writes every command and params block of its own.
    writeInFlightByte(kQueueEnd, 0);
    writeInFlightByte(kAnimationPlace, 0);
    writeInFlightByte(kNextParamsBlock, 0);

    for (std::size_t i = 0; i < state.battlers.size(); ++i) {
        const battle::Battler& battler = state.battlers[i];
        const auto at = static_cast<std::uint32_t>(i * 2);
        std::uint8_t triggers = battler.triggers.retort ? kRetortBit : 0;
        triggers |= battler.triggers.monsterRunic ? kMonsterRunicBit : 0;
        triggers |= battler.triggers.runic ? kRunicBit : 0;
        writeByte(kTriggers + at, triggers);
        writeByte(kSpecialAttack + at, battler.specialAttack.packed);
        writeByte(kSpecialAttackAnimation + at, static_cast<std::uint8_t>(battler.specialAttackAnimation));
        // The monster a special attack is named for, both bytes (ShowAttackName_06 :8742-8748): the
        // monster the battler fights as (Battler::fightsAs), the fill for one that fights as none.
        writeWord(kNamedMonster + at,
                  battler.fightsAs ? static_cast<std::uint16_t>(*battler.fightsAs) : kNoMonsterNamed);
        writeByte(kVigor + at, battler.vigor);
        writeByte(kMagicPower + at, battler.magicPower);
        for (const auto& [hand, place] : {std::pair{&battler.weaponHand, at}, std::pair{&battler.shieldHand, at + 1}}) {
            writeByte(kHandPower + place, hand->battlePower);
            writeByte(kHandItems + place, static_cast<std::uint8_t>(hand->item));
            writeByte(kHandHitRate + place, hand->hitRate);
            writeByte(kHandElement + place, hand->element.bits);
            writeByte(kHandWeaponFlags + place, hand->weaponFlags.bits);
            writeByte(kHandSpellCast + place, hand->spellCast.raw);
            writeByte(kHandBlockEffect + place, hand->blockEffect.packed);
        }
    }
}

}  // namespace ostinato::cartridge
