// The party as the game keeps it between battles: the sixteen character records, who is in which
// party and where they stand, the spells each character has learned, the party's other learned
// abilities and its inventory.
//
// This is in-memory game state, read and written by the battle (src/battle/) and by the field and
// menu code. It is plain data with no behavior beyond a few lookups.
//
//     game::Party party;
//     game::CharacterRecord& terra = party.characters[0];
//     terra.actor = CharacterPropId::TERRA;
//     terra.weapon = ItemId::MITHRILKNIFE;
//     party.membership[0] = {.party = 1, .slot = 0, .backRow = false, .enabled = true, .visible = true};
//     party.currentParty = 1;
#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

#include "game/configuration.h"
#include "ostinato/ability_learned_set.h"
#include "ostinato/attack_id.h"
#include "ostinato/battle_command_id.h"
#include "ostinato/character_gfx_id.h"
#include "ostinato/character_prop_id.h"
#include "ostinato/equipped_esper.h"
#include "ostinato/esper_id.h"
#include "ostinato/item_id.h"
#include "ostinato/max_boost.h"
#include "ostinato/status_set.h"

namespace ostinato::game {

inline constexpr std::size_t kCharacterRecords = 16;
inline constexpr std::size_t kInventorySlots = 256;

// The characters who learn spells from espers: the first twelve characters, Terra to Gau.
inline constexpr std::size_t kSpellLearners = 12;
// The spells an esper can teach: AttackId Fire ($00) to Life 3 ($35).
inline constexpr std::size_t kLearnableSpells = 54;
// Strago's lores, Condemned to Exploder.
inline constexpr std::size_t kLores = 24;
// Cyan's SwdTechs, Dispatch to Cleave.
inline constexpr std::size_t kSwdTechCount = 8;

// A character's name, and a SwdTech's name, in the game's text encoding.
inline constexpr std::size_t kNameBytes = 6;

// A character's maximum HP and MP never pass these, with or without equipment that raises them.
inline constexpr int kMaxHp = 9999;
inline constexpr int kMaxMp = 999;

// One character the party can field: who they are, their progress and what they wear.
//
// `maxHp` and `maxMp` are the character's own maximums. Beside them the record keeps `maxHpBoost` and
// `maxMpBoost`, the boost the character's equipment gave at the last equipment refresh made through the
// record (a Muscle Belt, a Crystal Orb): every refresh writes the two, a battle's start, its refreshes
// during the battle and the field's, and a battle raises the maxima by them as it loads the character.
struct CharacterRecord {
    CharacterPropId actor = CharacterPropId::TERRA;  // whose battle properties the character uses
    CharacterGfxId graphics{};
    std::array<std::uint8_t, kNameBytes> name{};  // in the game's text encoding
    std::uint8_t level = 1;
    std::uint16_t hp = 0;
    std::uint16_t maxHp = 0;
    std::uint16_t mp = 0;
    std::uint16_t maxMp = 0;
    MaxBoost maxHpBoost = MaxBoost::None;
    MaxBoost maxMpBoost = MaxBoost::None;
    std::uint32_t experience = 0;

    // The statuses that last between battles: Blind through Dead, plus Interceptor and Float.
    StatusSet status;

    // The four battle commands, in menu order. NONE leaves a row empty.
    std::array<BattleCommandId, 4> commands{BattleCommandId::NONE, BattleCommandId::NONE,
                                            BattleCommandId::NONE, BattleCommandId::NONE};

    std::uint8_t vigor = 0;
    std::uint8_t speed = 0;
    std::uint8_t stamina = 0;
    std::uint8_t magicPower = 0;

    EquippedEsper esper;  // none() by default

    // What the character has equipped. EMPTY is an empty slot; an empty weapon or shield slot is
    // a bare hand.
    ItemId weapon = ItemId::EMPTY;
    ItemId shield = ItemId::EMPTY;
    ItemId helmet = ItemId::EMPTY;
    ItemId armor = ItemId::EMPTY;
    ItemId relic1 = ItemId::EMPTY;
    ItemId relic2 = ItemId::EMPTY;

    // The six equipment slots in order: weapon, shield, helmet, armor, relic 1, relic 2.
    constexpr std::array<ItemId, 6> equipment() const {
        return {weapon, shield, helmet, armor, relic1, relic2};
    }

    bool operator==(const CharacterRecord&) const = default;
};

// Which party a character record belongs to, the place it takes in that party's line-up, its row,
// and whether the character is enabled and visible. Party 0 is no party; the game's parties are 1
// to 3.
//
// A member taken out of the party loses all five: a default PartyMembership. Gau joining the
// party in battle enables him and keeps his row and his visibility as they were.
struct PartyMembership {
    std::uint8_t party = 0;
    std::uint8_t slot = 0;  // 0-3
    bool backRow = false;
    bool enabled = false;
    bool visible = false;

    // The one byte the game keeps it in: the party in bits 0-2, the slot in bits 3-4, the back row in bit 5,
    // enabled in bit 6 and visible in bit 7. A battle writes a membership as this byte where a removal or
    // Gau's join reaches past the party's records (battle/record_index.h).
    static constexpr std::uint8_t kPartyBits = 0x07;
    static constexpr int kSlotPlace = 3;
    static constexpr std::uint8_t kSlotBits = 0x03;
    static constexpr std::uint8_t kBackRowBit = 0x20;
    static constexpr std::uint8_t kEnabledBit = 0x40;
    static constexpr std::uint8_t kVisibleBit = 0x80;

    constexpr std::uint8_t byte() const {
        return static_cast<std::uint8_t>((party & kPartyBits) | (slot & kSlotBits) << kSlotPlace |
                                         (backRow ? kBackRowBit : 0) | (enabled ? kEnabledBit : 0) |
                                         (visible ? kVisibleBit : 0));
    }
    static constexpr PartyMembership fromByte(std::uint8_t byte) {
        return PartyMembership{.party = static_cast<std::uint8_t>(byte & kPartyBits),
                               .slot = static_cast<std::uint8_t>(byte >> kSlotPlace & kSlotBits),
                               .backRow = (byte & kBackRowBit) != 0,
                               .enabled = (byte & kEnabledBit) != 0,
                               .visible = (byte & kVisibleBit) != 0};
    }

    bool operator==(const PartyMembership&) const = default;
};

// How far a character has learned each spell: a percentage (0-99), kSpellJustLearned, or
// kSpellLearned.
//
// A spell reaches 100 % at the end of a won battle and is then kSpellJustLearned: learned, with the
// battle's "learned" message for it still to show. Showing the message makes it kSpellLearned.
// knows() is true for kSpellLearned only.
struct SpellProgress {
    static constexpr std::uint8_t kSpellLearned = 255;
    static constexpr std::uint8_t kSpellJustLearned = 128;

    std::array<std::uint8_t, kLearnableSpells> progress{};

    // `spell` is one of the 54 learnable spells.
    constexpr bool knows(AttackId spell) const {
        return progress[static_cast<std::size_t>(spell)] == kSpellLearned;
    }
};

// One inventory slot. An empty slot holds EMPTY.
struct InventorySlot {
    ItemId item = ItemId::EMPTY;
    std::uint8_t quantity = 0;
};

// A play time: hours, minutes and seconds. The game shows the hours and minutes.
struct PlayTime {
    std::uint8_t hours = 0;
    std::uint8_t minutes = 0;
    std::uint8_t seconds = 0;
};

struct Party {
    std::array<CharacterRecord, kCharacterRecords> characters{};
    std::array<PartyMembership, kCharacterRecords> membership{};  // one per character record
    std::uint8_t currentParty = 1;                                // the party the player controls

    // The spells learned by each of the first twelve characters, indexed by their actor.
    std::array<SpellProgress, kSpellLearners> spells{};

    std::bitset<kLores> loresKnown;   // bit n: the n-th lore, Condemned first
    AbilityLearnedSet swdtechsKnown;
    // The SwdTechs' names, as a new game copies them from the cartridge's text. The battle's SwdTech menu
    // reads them on the Japanese cartridge; the English one reads its own names from the cartridge.
    std::array<std::array<std::uint8_t, kNameBytes>, kSwdTechCount> swdTechNames{};
    AbilityLearnedSet blitzesKnown;
    std::bitset<8> dancesKnown;       // bit n: DanceId n
    std::bitset<256> ragesKnown;      // bit n: the rage of MonsterId n

    // The party's gil and the steps it has walked, at most kMaxGil and kMaxSteps
    // (ostinato/game_limits.h).
    std::uint32_t gil = 0;
    std::uint32_t steps = 0;

    // How much longer Terra can stay morphed, as the Morph meter shows it.
    std::uint8_t morphSupply = 0;

    // The play time the game was last saved at.
    PlayTime playTimeAtLastSave;

    std::array<InventorySlot, kInventorySlots> inventory{};

    // The player's settings, button mapping, font color and window palettes.
    Configuration config;
};

// The party's bytes as the game keeps them: the sixteen character records of kRecordBytes each, one after
// another, then each record's party byte (PartyMembership), the gil (three bytes), the play time at the last
// save (hours, minutes, seconds), the steps walked (three bytes) and the inventory's 256 item ids. The battle
// reaches some of these by place rather than by field: a party slot whose record index names a place past
// the sixteen records reads and writes the bytes found there (battle/record_index.h).
inline constexpr std::size_t kRecordBytes = 37;
inline constexpr std::size_t kMembershipBytes = kCharacterRecords;
inline constexpr std::size_t kGilBytes = 3;
inline constexpr std::size_t kPlayTimeBytes = 3;
inline constexpr std::size_t kStepBytes = 3;

// How far past the first record's first byte each run begins.
inline constexpr std::size_t kMembershipPastTheRecords = kCharacterRecords * kRecordBytes;
inline constexpr std::size_t kGilPastTheRecords = kMembershipPastTheRecords + kMembershipBytes;
inline constexpr std::size_t kPlayTimePastTheRecords = kGilPastTheRecords + kGilBytes;
inline constexpr std::size_t kStepsPastTheRecords = kPlayTimePastTheRecords + kPlayTimeBytes;
inline constexpr std::size_t kInventoryItemIdsPastTheRecords = kStepsPastTheRecords + kStepBytes;
static_assert(kInventoryItemIdsPastTheRecords == 617);

// Where each field lies among a record's kRecordBytes bytes. A field of more than one byte is named at its
// first, low byte first; the name takes kNameBytes, the experience three and the commands four. The maxima
// keep their boost in the top two bits of their high byte, and of the record's statuses the bytes hold the
// first and the fourth, the ones that last between battles.
enum class RecordByte : std::uint8_t {
    Actor = 0,
    Graphics = 1,
    Name = 2,
    Level = 8,
    Hp = 9,
    MaxHp = 11,
    MaxHpHighByte = 12,
    Mp = 13,
    MaxMp = 15,
    MaxMpHighByte = 16,
    Experience = 17,
    FirstStatus = 20,
    FourthStatus = 21,
    Commands = 22,
    Vigor = 26,
    Speed = 27,
    Stamina = 28,
    MagicPower = 29,
    Esper = 30,
    Weapon = 31,
    Shield = 32,
    Helmet = 33,
    Armor = 34,
    Relic1 = 35,
    Relic2 = 36,
};

// The boost a record keeps in the top two bits of its maximum HP and maximum MP: the two bits as a number,
// 0 none, 1 25%, 2 50%, 3 12.5%. Bits above the two are ignored.
MaxBoost boostInARecordsMaximum(std::uint8_t topBits);

// The two bits a record keeps for `boost`, the other way round.
std::uint8_t topBitsOfARecordsMaximum(MaxBoost boost);

// A record as the kRecordBytes bytes the game keeps it in, and the record such bytes hold.
//
//     const std::array<std::uint8_t, game::kRecordBytes> bytes = game::recordBytes(party.characters[0]);
//     party.characters[0] = game::recordFromBytes(bytes);
//
// Every byte has a field, so bytes read into a record and written back are the same bytes. A record's
// second and third status bytes, and any bit of a maximum above its fourteenth, have no place in the bytes.
std::array<std::uint8_t, kRecordBytes> recordBytes(const CharacterRecord& record);
// PRECONDITION (asserted): `bytes` holds kRecordBytes bytes.
CharacterRecord recordFromBytes(std::span<const std::uint8_t> bytes);

// A character's record as a new game creates it: level 1 with the character's starting HP, MP,
// commands, stats and equipment (data/character.h), and the character's own sprite. The
// characters past Leo are given their sprites by the events that bring them in, so their records
// keep the default.
//
//     party.characters[0] = game::startingRecord(CharacterPropId::TERRA);
CharacterRecord startingRecord(CharacterPropId actor);

}  // namespace ostinato::game
