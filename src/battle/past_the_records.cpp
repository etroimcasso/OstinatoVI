#include "battle/past_the_records.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>

#include "data/rom_regions.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/esper_id.h"
#include "ostinato/game_version.h"
#include "ostinato/item_id.h"
#include "ostinato/rom_asset.h"

namespace ostinato::battle {

namespace {

// The return a call leaves on the stack, the address of the call's last byte: its low byte and its high byte,
// the low byte lower in memory, and a long call's bank above them.
struct CallReturn {
    std::uint8_t low = 0;
    std::uint8_t high = 0;
    std::uint8_t bank = 0;
};

CallReturn returnOfTheCallAt(RomAsset call, Language language) {
    const auto place = romRegion(call, language);
    if (!place) {
        throw std::runtime_error("the battle's call sites have no known place on this cartridge");
    }
    const std::uint32_t lastByte = place->at + place->size - 1;
    return CallReturn{.low = static_cast<std::uint8_t>(lastByte & 0xFF),
                      .high = static_cast<std::uint8_t>(lastByte >> 8 & 0xFF),
                      .bank = static_cast<std::uint8_t>(lastByte >> 16 & 0xFF)};
}

// LEGACY VERBATIM (docs/Bugs.md): the status the field's call of the battle runs with, which ExecBattle and
// BattleMain each push. The field leaves the carry set, the accumulator eight bits wide and interrupts off
// (PushCharFlags field/obj.asm:3664-3668, DisableInterrupts field/reset.asm:503), and ExecBattle's load of
// the party's z-level (field/battle.asm:75) sets the zero bit at 0 and the negative bit from 128: $27, $25
// or $A5.
std::uint8_t statusOfTheFieldsCall(std::uint8_t partyZLevel) {
    constexpr std::uint8_t kCarryBit = 0x01;
    constexpr std::uint8_t kZeroBit = 0x02;
    constexpr std::uint8_t kInterruptsOffBit = 0x04;
    constexpr std::uint8_t kNarrowAccumulatorBit = 0x20;
    constexpr std::uint8_t kNegativeBit = 0x80;
    constexpr std::uint8_t kNegativeLevels = 0x80;
    std::uint8_t status = kCarryBit | kInterruptsOffBit | kNarrowAccumulatorBit;
    if (partyZLevel == 0) {
        status |= kZeroBit;
    }
    if (partyZLevel >= kNegativeLevels) {
        status |= kNegativeBit;
    }
    return status;
}

// The field's data bank and direct page, which its call of the battle pushes: both 0 from its reset
// (field/reset.asm:19-24).
constexpr std::uint8_t kFieldDataBank = 0;
constexpr std::uint8_t kFieldDirectPageHighByte = 0;

// The actor a loop step's refresh reads at $15DB: the high byte of the direct page the frame interrupt saves
// (BattleNMI btlgfx_main.asm:1636) while it interrupts the graphics program's frame wait (WaitVblank :3566-3570).
// The loop reaches that wait (battle_main.asm:72-73) at a stack pointer of $15E7, so the interrupt's push of the
// direct page lands at $15DA-$15DB. It is 0 because the battle runs on direct page 0. A wait whose own work pushes
// fifteen bytes or more writes the cell after the interrupt (RecordBelowTheFirst::actor).
constexpr std::uint8_t kActorTheInterruptLeaves = 0;

// The actor the interrupt leaves at $15DB at the wrap-up's frame waits after a win or a loss
// (battle_main.asm:12076-12080), which WinBattle's and LoseBattle's calls of the wrap-up reach at a stack pointer
// of $15E0: the high byte of the accumulator it saves (BattleNMI btlgfx_main.asm:1632). The accumulator there is
// the frame flag the wait loads (WaitVblank :3567-3568) under the high byte the graphics program's entry clears
// (ExecBtlGfx_ext :78).
constexpr std::uint8_t kActorTheInterruptLeavesAtAWinOrLoss = 0;

// The actor the interrupt leaves there at a special ending's wrap-up, whose waits are reached at a stack pointer
// of $15E3: the low byte of the index register it saves (:1633), the graphics program's command-table index for
// the frame wait (ExecBtlGfx_ext :80-81).
constexpr std::uint8_t kActorTheInterruptLeavesAtASpecialEnding = 2;

}  // namespace

game::CharacterRecord zeroedRecord() {
    constexpr std::uint8_t kZero = 0;
    game::CharacterRecord record;
    record.actor = static_cast<CharacterPropId>(kZero);
    record.graphics = static_cast<CharacterGfxId>(kZero);
    record.level = kZero;
    record.commands.fill(static_cast<BattleCommandId>(kZero));
    record.esper = EquippedEsper::fromByte(kZero);
    for (ItemId* item : {&record.weapon, &record.shield, &record.helmet, &record.armor, &record.relic1, &record.relic2}) {
        *item = static_cast<ItemId>(kZero);
    }
    return record;
}

// What lies below the first record when InitChars refreshes a seat through it, from the top of the field's
// stack down: FieldMain's `jsr ExecBattle` return at $15FE-$15FF; ExecBattle's status at $15FD, data bank at
// $15FC and direct page at $15FA-$15FB; its `jsl Battle_ext` return at $15F7-$15F9; BattleMain's status at
// $15F6; BattleMain's `jsr InitBattle` return at $15F4-$15F5; and InitChars's `jsl UpdateEquip` return at
// $15EE-$15F0. The actor at $15DB lies below everything the start pushes.
RecordBelowTheFirst recordBelowTheFirstAtTheStart(std::uint8_t actorBelowTheRecords, std::uint8_t partyZLevel,
                                                  GameVersion version) {
    const Language spoken = language(version);
    const CallReturn fieldCall = returnOfTheCallAt(RomAsset::FIELD_MAIN_EXEC_BATTLE_CALL, spoken);
    const CallReturn battleCall = returnOfTheCallAt(RomAsset::EXEC_BATTLE_BATTLE_CALL, spoken);
    const CallReturn startCall = returnOfTheCallAt(RomAsset::BATTLE_MAIN_INIT_BATTLE_CALL, spoken);
    const CallReturn refreshCall = returnOfTheCallAt(RomAsset::INIT_CHARS_UPDATE_EQUIP_CALL, spoken);
    const std::uint8_t status = statusOfTheFieldsCall(partyZLevel);
    return RecordBelowTheFirst{
        .actor = actorBelowTheRecords,
        .vigor = startCall.high,
        .speed = status,
        .stamina = battleCall.low,
        .magicPower = battleCall.high,
        .status1 = refreshCall.high,
        .shield = static_cast<ItemId>(kFieldDirectPageHighByte),
        .helmet = static_cast<ItemId>(kFieldDataBank),
        .armor = static_cast<ItemId>(status),
        .relic1 = static_cast<ItemId>(fieldCall.low),
        .relic2 = static_cast<ItemId>(fieldCall.high),
    };
}

// What lies below the first record when UpdateCharProp refreshes a slot through it at a loop step: the field's
// frame, its call into the battle program and BattleMain's status as at the start; the loop's `jsr
// UpdateCharProp` return at $15F4-$15F5; UpdateCharProp's two saved index bytes at $15F2-$15F3; and its `jsl
// UpdateEquip` return at $15EF-$15F1.
RecordBelowTheFirst recordBelowTheFirstAtALoopStep(std::optional<std::uint8_t> actorLeftByTheFrame,
                                                   std::uint8_t partyZLevel, GameVersion version) {
    const Language spoken = language(version);
    const CallReturn fieldCall = returnOfTheCallAt(RomAsset::FIELD_MAIN_EXEC_BATTLE_CALL, spoken);
    const CallReturn battleCall = returnOfTheCallAt(RomAsset::EXEC_BATTLE_BATTLE_CALL, spoken);
    const CallReturn loopCall = returnOfTheCallAt(RomAsset::BATTLE_LOOP_UPDATE_CHAR_PROP_CALL, spoken);
    const CallReturn refreshCall = returnOfTheCallAt(RomAsset::UPDATE_CHAR_PROP_UPDATE_EQUIP_CALL, spoken);
    const std::uint8_t status = statusOfTheFieldsCall(partyZLevel);
    return RecordBelowTheFirst{
        .actor = actorLeftByTheFrame.value_or(kActorTheInterruptLeaves),
        .vigor = loopCall.high,
        .speed = status,
        .stamina = battleCall.low,
        .magicPower = battleCall.high,
        .status1 = refreshCall.low,
        .shield = static_cast<ItemId>(kFieldDirectPageHighByte),
        .helmet = static_cast<ItemId>(kFieldDataBank),
        .armor = static_cast<ItemId>(status),
        .relic1 = static_cast<ItemId>(fieldCall.low),
        .relic2 = static_cast<ItemId>(fieldCall.high),
    };
}

// What lies below the first record when the wrap-up's UpdateCharProp refreshes a slot through it: the field's
// frame, its call into the battle program and BattleMain's status as at a loop step; the loop's `jsr
// CheckBattleEnd` return at $15F4-$15F5 (:113). After a win, the end check's `jsr WinBattle` return at
// $15F2-$15F3 (:11960), WinBattle's status at $15F1 and its `jsr _c24903` return at $15EF-$15F0 (:15296); after
// a loss, the end check's `jsr LoseBattle` return (:11921), LoseBattle's saved message at $15F1 and its `jsr
// _c24903` return (:15592) in the same places. At a special ending, which the end check reaches with no call (by
// its jump table, :11897, or a branch), the wrap-up's call return at $15F2-$15F3 (:11984 or :12206),
// UpdateCharProp's two saved index bytes at $15F0-$15F1 and its `jsl UpdateEquip` return at $15ED-$15EF, its
// bank at $15EF. The wrap-up reaches UpdateCharProp by a jump (:12086).
RecordBelowTheFirst recordBelowTheFirstAtTheWrapUp(WrapUpCaller caller, std::optional<std::uint8_t> actorLeftByTheFrame,
                                                   std::uint8_t partyZLevel, GameVersion version) {
    const Language spoken = language(version);
    const CallReturn fieldCall = returnOfTheCallAt(RomAsset::FIELD_MAIN_EXEC_BATTLE_CALL, spoken);
    const CallReturn battleCall = returnOfTheCallAt(RomAsset::EXEC_BATTLE_BATTLE_CALL, spoken);
    const CallReturn endCheckCall = returnOfTheCallAt(RomAsset::BATTLE_LOOP_CHECK_BATTLE_END_CALL, spoken);
    const std::uint8_t status = statusOfTheFieldsCall(partyZLevel);
    std::uint8_t status1 = 0;
    std::uint8_t actor = 0;
    switch (caller) {
        case WrapUpCaller::TheWin:
            status1 = returnOfTheCallAt(RomAsset::WIN_BATTLE_WRAP_UP_CALL, spoken).low;
            actor = kActorTheInterruptLeavesAtAWinOrLoss;
            break;
        case WrapUpCaller::TheLoss:
            status1 = returnOfTheCallAt(RomAsset::LOSE_BATTLE_WRAP_UP_CALL, spoken).low;
            actor = kActorTheInterruptLeavesAtAWinOrLoss;
            break;
        case WrapUpCaller::ASpecialEnding:
            status1 = returnOfTheCallAt(RomAsset::UPDATE_CHAR_PROP_UPDATE_EQUIP_CALL, spoken).bank;
            actor = kActorTheInterruptLeavesAtASpecialEnding;
            break;
    }
    return RecordBelowTheFirst{
        .actor = actorLeftByTheFrame.value_or(actor),
        .vigor = endCheckCall.high,
        .speed = status,
        .stamina = battleCall.low,
        .magicPower = battleCall.high,
        .status1 = status1,
        .shield = static_cast<ItemId>(kFieldDirectPageHighByte),
        .helmet = static_cast<ItemId>(kFieldDataBank),
        .armor = static_cast<ItemId>(status),
        .relic1 = static_cast<ItemId>(fieldCall.low),
        .relic2 = static_cast<ItemId>(fieldCall.high),
    };
}

std::uint8_t actorTheIntakeLeaves(BattleCommandId chosen, bool mimicking) {
    const bool spellCost = std::find(kCommandsWithASpellCost.begin(), kCommandsWithASpellCost.end(), chosen) !=
                           kCommandsWithASpellCost.end();
    // The last action taken in is the one priced last: X-Magic's second spell, priced after the first took the mark.
    const bool lastPricedUnderMimic = mimicking && chosen != BattleCommandId::X_MAGIC;
    if (spellCost && !lastPricedUnderMimic) {
        return kActorASpellCostCommandLeaves;
    }
    return static_cast<std::uint8_t>(chosen);
}

std::uint8_t actorTheRunRollLeaves(GameVersion version) {
    return returnOfTheCallAt(RomAsset::RAND_A_MULT_AB_CALL, language(version)).low;
}

std::uint8_t actorADamageOverTimeActionLeaves(BattlerSlot slot) {
    return static_cast<std::uint8_t>(kBytesPerBattlerInTheTables * slot.index());
}

std::uint8_t actorAMenuOpeningLeaves(GameVersion version) {
    return returnOfTheCallAt(RomAsset::MENU_QUEUE_UPDATE_SLOT_CALL, language(version)).high;
}

std::uint8_t actorASheetLoadLeaves(CharacterGfxId graphics) { return static_cast<std::uint8_t>(graphics); }

}  // namespace ostinato::battle
