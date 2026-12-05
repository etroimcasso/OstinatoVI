// The battle engine's formula-support and mapping tables: the probability
// ladders behind dance steps and Umaro's attacks, the evade boost equipment
// grants, the final-battle chain, the dance/background pairing, the AI script
// command sizes, the thrown-tool conversions, and the slot reel outcomes. The
// row data is generated (src/data/generated/battle_formula_tables_data.inc);
// this header owns the entry types and the accessors.
//
// These are the data half of formulas whose arithmetic lives in the runtime
// battle engine — this layer answers "what are the numbers", not "how are they
// applied".
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "ostinato/ai_script_command.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_background_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/battle_command_set.h"
#include "ostinato/battle_slot_mask.h"
#include "ostinato/character_id.h"
#include "ostinato/dance_id.h"
#include "ostinato/formation_id.h"
#include "ostinato/item_id.h"
#include "ostinato/item_type.h"
#include "ostinato/item_type_battle_flags.h"
#include "ostinato/random_threshold.h"

namespace ostinato {

// One rung of the dance-step probability ladder (DanceRateTbl).
struct DanceStepThresholdEntry {
    std::uint8_t index;
    RandomThreshold threshold;
};

// The evade / magic-block boost for one evade rating (EquipEvadeTbl). The boost
// is signed: the upper half of the range subtracts.
struct EquipEvadeBoostEntry {
    std::uint8_t index;
    std::int16_t boost;
};

// One row of cumulative weights over four choices (RandBitRateTbl).
struct RandomBitRateEntry {
    std::uint8_t index;
    std::array<RandomThreshold, 4> weights;
};

// The background scroll position for one step of the final-battle chain.
struct FinalBattleScrollEntry {
    std::uint8_t index;
    std::uint8_t scroll;
};

// A thrown tool and the offset that converts its item id to the attack it
// performs (ThrowToolsItemTbl/ThrowToolsOffsetTbl).
struct ThrowToolsConversion {
    ItemId item;
    std::uint8_t attackOffset;
};

// The attack one slot reel outcome performs (SlotAttackTbl).
struct SlotOutcomeEntry {
    std::uint8_t index;
    AttackId attack;
};

// The battle slots a joker-doom outcome targets (JokerTargetTbl).
struct JokerDoomTargetEntry {
    std::uint8_t index;
    BattleSlotMask targets;
};

// The background a dance switches the battle to (DanceBG).
struct DanceBackgroundEntry {
    DanceId dance;
    BattleBackgroundId background;
};

// The dance that matches a battle background (BattleBGDance).
struct BackgroundDanceEntry {
    BattleBackgroundId background;
    DanceId dance;
};

// How many bytes an AI script command occupies (AICmdSizeTbl).
struct AiCommandSizeEntry {
    AiScriptCommand command;
    std::uint8_t size;
};

// The command an AI-chosen attack belongs to (AttackForAITbl/CmdForAITbl).
struct AiCommandForAttack {
    AttackId attack;
    BattleCommandId command;
};

// The battle-usability bits an item type contributes (ItemTypeMaskTbl).
struct ItemTypeFlagsEntry {
    ItemType type;
    ItemTypeBattleFlags flags;
};

// Where a magic band lands in the spell list under one spell-order setting.
struct MagicOrderOffsetEntry {
    std::uint8_t setting;
    std::int8_t offset;
};

// A character's desperation attack (unused upstream; carried as contract).
struct DesperationAttackEntry {
    CharacterId character;
    AttackId attack;
};

// The tables themselves. Public constants; consumed by the battle engine and
// verified in full by the tests.
#include "data/generated/battle_formula_tables_data.inc"

// --- accessors ---------------------------------------------------------------

// The background a dance switches to.
BattleBackgroundId danceBackground(DanceId dance);

// The dance that matches a background — dancing it keeps the background.
DanceId backgroundDance(BattleBackgroundId background);

// The evade / magic-block boost for an evade rating (0-10).
std::int16_t equipEvadeBoost(std::uint8_t rating);

// How many bytes an AI script command occupies, including the command byte.
std::uint8_t aiCommandSize(AiScriptCommand command);

// The battle-usability bits an item type contributes.
ItemTypeBattleFlags itemTypeBattleFlags(ItemType type);

// A character's desperation attack.
AttackId desperationAttack(CharacterId character);

// --- the spell-order run ---------------------------------------------------------

// The spell-order setting is three bits, so a battle reads each of the three
// spell-order tables (kBlackMagicOrder, kEffectMagicOrder, kWhiteMagicOrder) at
// any of eight settings: a setting of 6 or 7 reads the bytes after the table.
// The run is the three six-byte tables, one after another as the cartridge
// keeps them, and the two bytes the cartridge keeps after the last.
inline constexpr std::size_t kMagicOrderSettings = 8;
inline constexpr std::size_t kMagicOrderBands = 3;
inline constexpr std::size_t kMagicOrderRunBytes =
    kMagicOrderBands * kBlackMagicOrder.size() + (kMagicOrderSettings - kBlackMagicOrder.size());
using MagicOrderRun = std::span<const std::uint8_t, kMagicOrderRunBytes>;

// The run with no cartridge to read: the three tables' bytes and two zeros. A
// battle started from the cartridge reads the cartridge's own twenty
// (assets::IngestedContent::magicOrderRun).
MagicOrderRun compiledMagicOrderRun();

// --- the random pick's run -------------------------------------------------------

// A party member picking one of its own commands at random skips a row whose
// byte has bit 7 (kRemovedCommandBit) and tests the rest against the confused
// table (kConfusedAllowedCommands) and, under the berserk rules, the berserk
// table (kBerserkAllowedCommands): command n is bit n % 8 of the table's byte
// n / 8. A command of 32 to 127 reads past a table's four bytes, so each test
// reaches sixteen bytes from its table's start. The run is the two tables, one
// after the other as the cartridge keeps them, and the twelve bytes the
// cartridge keeps after them.
inline constexpr std::size_t kRandomPickTestedBytes = 16;
inline constexpr std::size_t kRandomPickRunBytes = sizeof(BattleCommandSet) + kRandomPickTestedBytes;
using RandomPickRun = std::span<const std::uint8_t, kRandomPickRunBytes>;

// The run with no cartridge to read: the two tables' eight bytes and twelve
// zeros. The confused test reads the berserk table for a command of 32 to 63,
// as on the cartridge, and zeros from 64 on; the berserk test reads zeros from
// 32 on. A battle started from the cartridge reads the cartridge's own twenty
// (assets::IngestedContent::randomPickRun).
RandomPickRun compiledRandomPickRun();

// Whether the confused test lets `command` through: bit n % 8 of the run's
// byte n / 8. `command` is a byte under 128; the pick skips a byte with bit 7
// before it tests.
bool confusedPickAllows(RandomPickRun run, BattleCommandId command);

// Whether the berserk test lets `command` through: bit n % 8 of the byte n / 8
// past the run's fifth, where the berserk table begins. `command` is a byte
// under 128.
bool berserkPickAllows(RandomPickRun run, BattleCommandId command);

}  // namespace ostinato
