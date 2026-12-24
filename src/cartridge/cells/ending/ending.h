// The cells and bits a battle's end reads and writes: the battle menus, the inventory's records,
// the formation's bytes, the colosseum's wager and prize, the Veldt and the field's music.
//
// The addresses are $7E:xxxx cells in namespace cells: a file that names them says
// `using namespace cells;` inside ostinato::cartridge.
#pragma once

#include <cstddef>
#include <cstdint>

#include "battle/items_obtained.h"

#include "cartridge/cells/damage/per_target.h"

namespace ostinato::cartridge::cells {

inline constexpr std::uint8_t kMenusClosedBit = 0x80;
inline constexpr std::uint32_t kInventoryRecords = kWorkRam + 0x2686;
// An item record's flags, its second byte: bits 3-7 are what LoadItemProp sets (:13987-14019); bits 0-2 it never
// sets, and they reach an inventory slot only from a place of the items obtained no record filled, which the merge
// copies whole (_c14445 btlgfx_main.asm:9469-9479).
inline constexpr std::uint32_t kItemRecordFlagsByte = 1;
inline constexpr std::uint8_t kItemFlagsBelowTheShieldBits = 0x07;
inline constexpr std::uint32_t kRecordOffset = kWorkRam + 0x3010;
// The record offset of a party slot no record holds, empty or seated: the start's fill, which InitParty leaves
// (:7848-7850 skips an empty slot; no `sta $3010,x` for a seat no record holds, :7910). Every read through it
// reaches the record past the records, in bank $7F.
inline constexpr std::uint16_t kNoRecordOffset = 0xFFFF;
// The battle's: the formation (a word); the colosseum (nonzero), the wager and the prize; the battle's number (a word); the
// field's flags (a byte: bit 0 Gau may come back after the battle, bit 1 the Veldt, bit 3 the field's music
// playing on) and the background (a word); the formation's four bytes; Doom Gaze's battler; the battles Gau
// can find on the Veldt, a bit each; the message variables.
inline constexpr std::uint32_t kFormationCell = kWorkRam + 0x11E0;
inline constexpr std::uint32_t kWagerCell = kWorkRam + 0x0205;
inline constexpr std::uint32_t kPrizeCell = kWorkRam + 0x0207;
// The final battle's line of fighters, in the colosseum match's cells: up to twelve record numbers,
// $FF after the last and in each place a stage has taken a fighter from (InitParty :7723-7747).
inline constexpr std::uint32_t kFinalBattleLine = kWorkRam + 0x0205;
inline constexpr std::uint32_t kFinalBattleLineSize = 12;
inline constexpr std::uint8_t kEndOfLine = 0xFF;
inline constexpr std::uint32_t kFieldFlags = kWorkRam + 0x11E4;
inline constexpr std::uint8_t kGauMayAppearBit = 0x01;
inline constexpr std::uint8_t kOnTheVeldtBit = 0x02;
// The cells a spell order of 6 or 7 writes spell numbers over past the spell list (InitSpellList
// :14101-14121): the byte after the background (the background word's high byte), the seven bytes after the
// field's flags, which no program reads, and the field's direct page as ExecBattle saves it while the battle
// runs (field/battle.asm:69, :85), of which the battle writes $24-$2C and $8B-$9F.
inline constexpr std::uint32_t kByteAfterTheBackgroundCell = kWorkRam + 0x11E3;
inline constexpr std::uint32_t kBytesAfterTheFieldFlagsCell = kWorkRam + 0x11E5;
// The field's equipment effects, which every equipment refresh ORs each summed item's field effects into
// (CalcEquipEffect :2487-2488) and nothing in the battle clears or reads; the world map reads bits 0-1 after a
// battle (field/battle.asm:157 from world/move.asm:883).
inline constexpr std::uint32_t kFieldEquipmentEffectsCell = kWorkRam + 0x11DF;
inline constexpr std::uint32_t kFieldDirectPageCopy = kWorkRam + 0x1200;
inline constexpr std::uint32_t kFormationBytes = kWorkRam + 0x2F48;
// The formation's third byte's bit 7 turns the scripted setup the fourth byte names on (LoadBattleProp
// :7973-7977); Gau's coming back sets it over the fourth byte's GAU_VELDT (InitParty :7786-7792).
inline constexpr std::uint8_t kScriptedSetupOnBit = 0x80;
inline constexpr std::uint32_t kRecordBytes = battle::kItemRecordBytes;
// The record LoadItemProp makes, from which each record it makes is copied (battle_main.asm:13964-14037);
// its targeting byte is the last record made for an item's (BattleInventory::lastRecordTargeting), which
// a record made for no item leaves in place (:13992-13994).
inline constexpr std::uint32_t kItemHandedOver = kWorkRam + 0x2E72;
inline constexpr std::uint32_t kLastRecordTargeting = kItemHandedOver + 2;
// What the targeting holds before any record for an item is made: the start's fill (InitBattle
// :6063-6067).
inline constexpr std::uint8_t kNoRecordMadeYet = 0xFF;
// The items obtained, five-byte records from $7E:602D. The opening empties the first 64 bytes, every item
// byte of the first thirteen places (btlgfx_main.asm:2472-2480, which stops short of the list's 80 bytes).
inline constexpr std::uint32_t kItemsObtainedRecords = kWorkRam + 0x602D;
inline constexpr std::uint32_t kItemsObtainedEmptiedBytes = 0x40;
inline constexpr std::uint8_t kNoItemObtained = 0xFF;
// The list's two counts: the items added, and the items merged into the inventory. Each indexes the list by
// its low four bits; the graphics program's start zeroes both (btlgfx_main.asm:43456-43460).
inline constexpr std::uint32_t kItemsAdded = kWorkRam + 0x64DA;
inline constexpr std::uint32_t kItemsMerged = kWorkRam + 0x64DB;
inline constexpr std::uint8_t kFieldMusicPlaysOnBit = 0x08;


// The cells a battle's end reads and writes besides the morphed party member and Morph's meter
// (cells/battle/state.h): per party slot at twice the slot, the Morph meter shown and the party member's
// own bit, the word an item's equippable bits are tested against; the battle's flags (bit 7: no battle
// menu may open); the inventory, 256 records; and the graphics program's list of items obtained, sixteen
// records, with its two counts.
inline constexpr std::uint32_t kMorphMeterShown = kWorkRam + 0x3B04;
inline constexpr std::uint32_t kPartyMemberBit = kWorkRam + 0x3A20;
inline constexpr std::uint32_t kEndingFlags = kWorkRam + 0x00B1;
// The party slots' bits of the byte marking who holds an item.
inline constexpr std::uint8_t kHoldingItemBits = 0x0F;
// Per party slot at twice the slot: the party member's actor and record (a byte each, none
// negative) and its record's offset from $7E:1600 (a word). Per monster slot at twice the slot, the
// monster's experience and gold (words). Per battler at twice its index, the battlers alive (a word,
// the party's byte first) and each actor's battler, one byte per actor (none negative).
inline constexpr std::uint32_t kPartyActor = kWorkRam + 0x3ED8;
inline constexpr std::uint32_t kPartyRecord = kWorkRam + 0x3ED9;
inline constexpr std::uint32_t kMonsterExperience = kWorkRam + 0x3D8C;
inline constexpr std::uint32_t kMonsterGold = kWorkRam + 0x3DA0;
inline constexpr std::uint32_t kBattlersAlive = kWorkRam + 0x3A74;
inline constexpr std::uint32_t kEnemiesAlive = kWorkRam + 0x3A77;
inline constexpr std::uint32_t kActorsBattler = kWorkRam + 0x3000;
inline constexpr std::size_t kActorsWithABattler = 16;
inline constexpr std::uint32_t kColosseumCell = kWorkRam + 0x3A97;
inline constexpr std::uint8_t kInTheColosseum = 0xFF;
inline constexpr std::uint32_t kBattleNumber = kWorkRam + 0x3ED4;
inline constexpr std::uint32_t kBackgroundCell = kWorkRam + 0x11E2;
inline constexpr std::uint32_t kDoomGazeBattler = kWorkRam + 0x33FA;
inline constexpr std::uint32_t kVeldtBattles = kWorkRam + 0x1DDD;
inline constexpr std::uint32_t kVeldtBattleBytes = 64;
inline constexpr std::uint32_t kEndingMessageVariables = kWorkRam + 0x2F35;
inline constexpr std::uint32_t kMessageVariableBytes = 12;
// What the game keeps: the party's inventory, the items' numbers then their quantities, and the battle
// variables.
inline constexpr std::uint32_t kSavedItems = kWorkRam + 0x1869;
inline constexpr std::uint32_t kSavedQuantities = kWorkRam + 0x1969;
inline constexpr std::uint32_t kSavedVariables = kWorkRam + 0x1DC9;
// The list's last three places, where the title program leaves them.
inline constexpr std::uint32_t kItemsObtainedTailRecords =
    kItemsObtainedRecords + static_cast<std::uint32_t>(battle::kItemsObtainedEmptiedPlaces) * kRecordBytes;

}  // namespace ostinato::cartridge::cells
