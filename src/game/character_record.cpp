#include "game/character_record.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>

#include "data/character.h"

namespace ostinato::game {

namespace {

// The sprite a new character is drawn with: its own. The fourteen playable characters' graphics
// slots are numbered as the characters are; Banon's and Leo's are named after them.
std::optional<CharacterGfxId> defaultGraphics(CharacterPropId actor) {
    static_assert(static_cast<std::uint8_t>(CharacterGfxId::TERRA) == static_cast<std::uint8_t>(CharacterPropId::TERRA));
    static_assert(static_cast<std::uint8_t>(CharacterGfxId::UMARO) == static_cast<std::uint8_t>(CharacterPropId::UMARO));
    if (actor <= CharacterPropId::UMARO) {
        return static_cast<CharacterGfxId>(actor);
    }
    if (actor == CharacterPropId::BANON) {
        return CharacterGfxId::BANON;
    }
    if (actor == CharacterPropId::LEO) {
        return CharacterGfxId::LEO;
    }
    return std::nullopt;
}

// --- a record's bytes ------------------------------------------------------------------------------

constexpr std::size_t at(RecordByte field) { return static_cast<std::size_t>(field); }

// The two bits a record keeps for each boost, as CalcMaxHPMP reads them through MaxHPMPTbl
// (battle/battle_main.asm:6669-6712) and CheckHPBoost writes them (:2456-2472).
constexpr std::uint8_t kNoBoostBits = 0;
constexpr std::uint8_t kPlus25PercentBits = 1;
constexpr std::uint8_t kPlus50PercentBits = 2;
constexpr std::uint8_t kPlus12Point5PercentBits = 3;
constexpr std::uint8_t kBoostBitsMask = 0x03;

// A maximum's word: fourteen bits of maximum under the two bits of its boost.
constexpr int kBoostShift = 14;
constexpr std::uint16_t kMaximumBits = 0x3FFF;

std::uint16_t maximumWord(std::uint16_t maximum, MaxBoost boost) {
    return static_cast<std::uint16_t>((maximum & kMaximumBits) | topBitsOfARecordsMaximum(boost) << kBoostShift);
}

MaxBoost boostIn(std::uint16_t maximumWord) {
    return boostInARecordsMaximum(static_cast<std::uint8_t>(maximumWord >> kBoostShift));
}

// The experience takes three bytes, and of a record's four status bytes the bytes keep the first and the
// fourth.
constexpr std::size_t kExperienceBytes = 3;
constexpr std::size_t kFirstStatusByte = 0;
constexpr std::size_t kFourthStatusByte = 3;

}  // namespace

CharacterRecord startingRecord(CharacterPropId actor) {
    const CharacterBaseStats& base = getCharacterBaseStats(actor);
    CharacterRecord record;
    record.actor = actor;
    if (const std::optional<CharacterGfxId> graphics = defaultGraphics(actor)) {
        record.graphics = *graphics;
    }
    record.level = 1;
    record.hp = base.hp;
    record.maxHp = base.hp;
    record.mp = base.mp;
    record.maxMp = base.mp;
    record.commands = base.commands;
    record.vigor = base.strength;
    record.speed = base.agility;
    record.stamina = base.stamina;
    record.magicPower = base.magicPower;
    record.weapon = base.weapon;
    record.shield = base.shield;
    record.helmet = base.helmet;
    record.armor = base.armor;
    record.relic1 = base.relic1;
    record.relic2 = base.relic2;
    return record;
}

MaxBoost boostInARecordsMaximum(std::uint8_t topBits) {
    switch (topBits & kBoostBitsMask) {
        case kPlus25PercentBits: return MaxBoost::Plus25Percent;
        case kPlus50PercentBits: return MaxBoost::Plus50Percent;
        case kPlus12Point5PercentBits: return MaxBoost::Plus12Point5Percent;
        default: return MaxBoost::None;
    }
}

std::uint8_t topBitsOfARecordsMaximum(MaxBoost boost) {
    switch (boost) {
        case MaxBoost::None: return kNoBoostBits;
        case MaxBoost::Plus25Percent: return kPlus25PercentBits;
        case MaxBoost::Plus50Percent: return kPlus50PercentBits;
        case MaxBoost::Plus12Point5Percent: return kPlus12Point5PercentBits;
    }
    return kNoBoostBits;
}

std::array<std::uint8_t, kRecordBytes> recordBytes(const CharacterRecord& record) {
    std::array<std::uint8_t, kRecordBytes> bytes{};
    const auto putWord = [&](RecordByte field, std::uint16_t word) {
        bytes[at(field)] = static_cast<std::uint8_t>(word & 0xFF);
        bytes[at(field) + 1] = static_cast<std::uint8_t>(word >> 8);
    };
    bytes[at(RecordByte::Actor)] = static_cast<std::uint8_t>(record.actor);
    bytes[at(RecordByte::Graphics)] = static_cast<std::uint8_t>(record.graphics);
    std::copy(record.name.begin(), record.name.end(), bytes.begin() + at(RecordByte::Name));
    bytes[at(RecordByte::Level)] = record.level;
    putWord(RecordByte::Hp, record.hp);
    putWord(RecordByte::MaxHp, maximumWord(record.maxHp, record.maxHpBoost));
    putWord(RecordByte::Mp, record.mp);
    putWord(RecordByte::MaxMp, maximumWord(record.maxMp, record.maxMpBoost));
    for (std::size_t byte = 0; byte < kExperienceBytes; ++byte) {
        bytes[at(RecordByte::Experience) + byte] = static_cast<std::uint8_t>(record.experience >> (8 * byte) & 0xFF);
    }
    bytes[at(RecordByte::FirstStatus)] = record.status.bytes[kFirstStatusByte];
    bytes[at(RecordByte::FourthStatus)] = record.status.bytes[kFourthStatusByte];
    for (std::size_t row = 0; row < record.commands.size(); ++row) {
        bytes[at(RecordByte::Commands) + row] = static_cast<std::uint8_t>(record.commands[row]);
    }
    bytes[at(RecordByte::Vigor)] = record.vigor;
    bytes[at(RecordByte::Speed)] = record.speed;
    bytes[at(RecordByte::Stamina)] = record.stamina;
    bytes[at(RecordByte::MagicPower)] = record.magicPower;
    bytes[at(RecordByte::Esper)] = record.esper.byte();
    const std::array<ItemId, 6> equipment = record.equipment();
    for (std::size_t piece = 0; piece < equipment.size(); ++piece) {
        bytes[at(RecordByte::Weapon) + piece] = static_cast<std::uint8_t>(equipment[piece]);
    }
    return bytes;
}

CharacterRecord recordFromBytes(std::span<const std::uint8_t> bytes) {
    assert(bytes.size() == kRecordBytes && "a record is kRecordBytes bytes");
    const auto word = [&](RecordByte field) {
        return static_cast<std::uint16_t>(bytes[at(field)] | bytes[at(field) + 1] << 8);
    };
    CharacterRecord record;
    record.actor = static_cast<CharacterPropId>(bytes[at(RecordByte::Actor)]);
    record.graphics = static_cast<CharacterGfxId>(bytes[at(RecordByte::Graphics)]);
    std::copy_n(bytes.begin() + static_cast<std::ptrdiff_t>(at(RecordByte::Name)), record.name.size(),
                record.name.begin());
    record.level = bytes[at(RecordByte::Level)];
    record.hp = word(RecordByte::Hp);
    record.maxHp = static_cast<std::uint16_t>(word(RecordByte::MaxHp) & kMaximumBits);
    record.maxHpBoost = boostIn(word(RecordByte::MaxHp));
    record.mp = word(RecordByte::Mp);
    record.maxMp = static_cast<std::uint16_t>(word(RecordByte::MaxMp) & kMaximumBits);
    record.maxMpBoost = boostIn(word(RecordByte::MaxMp));
    record.experience = 0;
    for (std::size_t byte = 0; byte < kExperienceBytes; ++byte) {
        record.experience |= static_cast<std::uint32_t>(bytes[at(RecordByte::Experience) + byte]) << (8 * byte);
    }
    record.status.bytes[kFirstStatusByte] = bytes[at(RecordByte::FirstStatus)];
    record.status.bytes[kFourthStatusByte] = bytes[at(RecordByte::FourthStatus)];
    for (std::size_t row = 0; row < record.commands.size(); ++row) {
        record.commands[row] = static_cast<BattleCommandId>(bytes[at(RecordByte::Commands) + row]);
    }
    record.vigor = bytes[at(RecordByte::Vigor)];
    record.speed = bytes[at(RecordByte::Speed)];
    record.stamina = bytes[at(RecordByte::Stamina)];
    record.magicPower = bytes[at(RecordByte::MagicPower)];
    record.esper = EquippedEsper::fromByte(bytes[at(RecordByte::Esper)]);
    ItemId* const equipment[] = {&record.weapon, &record.shield, &record.helmet,
                                 &record.armor,  &record.relic1, &record.relic2};
    for (std::size_t piece = 0; piece < std::size(equipment); ++piece) {
        *equipment[piece] = static_cast<ItemId>(bytes[at(RecordByte::Weapon) + piece]);
    }
    return record;
}

}  // namespace ostinato::game
