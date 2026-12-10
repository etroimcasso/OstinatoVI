#include "battle/past_the_records.h"

#include <cstdint>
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
// the low byte lower in memory. A long call's bank lies above them, in no field the refresh reads.
struct CallReturn {
    std::uint8_t low = 0;
    std::uint8_t high = 0;
};

CallReturn returnOfTheCallAt(RomAsset call, Language language) {
    const auto place = romRegion(call, language);
    if (!place) {
        throw std::runtime_error("the battle's call sites have no known place on this cartridge");
    }
    const std::uint32_t lastByte = place->at + place->size - 1;
    return CallReturn{.low = static_cast<std::uint8_t>(lastByte & 0xFF),
                      .high = static_cast<std::uint8_t>(lastByte >> 8 & 0xFF)};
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
// direct page lands at $15DA-$15DB. It is 0 because the battle runs on direct page 0.
constexpr std::uint8_t kActorTheInterruptLeaves = 0;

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
RecordBelowTheFirst recordBelowTheFirstAtALoopStep(std::uint8_t partyZLevel, GameVersion version) {
    const Language spoken = language(version);
    const CallReturn fieldCall = returnOfTheCallAt(RomAsset::FIELD_MAIN_EXEC_BATTLE_CALL, spoken);
    const CallReturn battleCall = returnOfTheCallAt(RomAsset::EXEC_BATTLE_BATTLE_CALL, spoken);
    const CallReturn loopCall = returnOfTheCallAt(RomAsset::BATTLE_LOOP_UPDATE_CHAR_PROP_CALL, spoken);
    const CallReturn refreshCall = returnOfTheCallAt(RomAsset::UPDATE_CHAR_PROP_UPDATE_EQUIP_CALL, spoken);
    const std::uint8_t status = statusOfTheFieldsCall(partyZLevel);
    return RecordBelowTheFirst{
        .actor = kActorTheInterruptLeaves,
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

}  // namespace ostinato::battle
