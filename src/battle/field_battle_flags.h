// The field's battle flags: the byte the field writes as it asks for a battle, saying where the battle is
// fought and what the story allows.
//
// Three of its bits are read: Gau may turn up when the battle is won (bit 0), the battle is on the Veldt
// (bit 1: Leap is offered and no monster gives experience), and the field's music plays on through the
// battle (bit 3: a won battle plays no victory fanfare). No program reads the other five. The byte is kept whole, every bit of it, because a battle can write it whole: a spell
// order of 6 or 7 places some spells past the battle's spell list, and the battle writes a spell's number
// over this byte (battle/spell_lists.h).
//
// A battle starts from BattleStart::fieldFlags, keeps it in BattleState::fieldFlags while it runs (the
// start clears bit 0 where Gau cannot turn up now, and Gau turning up clears it), and hands it back in
// BattleResult::fieldFlags:
//
//     BattleStart start;
//     start.fieldFlags = FieldBattleFlags::of(/*gauMayAppear=*/true, /*onTheVeldt=*/true,
//                                             /*keepFieldMusic=*/false);
//     ...
//     if (state.fieldFlags.onTheVeldt()) { ... }   // Leap is offered
#pragma once

#include <cstddef>
#include <cstdint>

namespace ostinato::battle {

// The bytes after the field's battle flags that a spell order of 6 or 7 can write over: seven bytes no
// program reads and no program clears (BattleStart::bytesAfterTheFieldFlags).
inline constexpr std::size_t kBytesAfterTheFieldFlags = 7;

struct FieldBattleFlags {
    std::uint8_t bits = 0;

    static constexpr std::uint8_t kGauMayAppearBit = 0x01;
    static constexpr std::uint8_t kOnTheVeldtBit = 0x02;
    static constexpr std::uint8_t kKeepFieldMusicBit = 0x08;

    // A byte with the three read bits set as given and the other five clear.
    static constexpr FieldBattleFlags of(bool gauMayAppear, bool onTheVeldt, bool keepFieldMusic) {
        return FieldBattleFlags{.bits = static_cast<std::uint8_t>((gauMayAppear ? kGauMayAppearBit : 0) |
                                                                  (onTheVeldt ? kOnTheVeldtBit : 0) |
                                                                  (keepFieldMusic ? kKeepFieldMusicBit : 0))};
    }

    // Gau may turn up when the battle is won.
    constexpr bool gauMayAppear() const { return (bits & kGauMayAppearBit) != 0; }
    // The battle is on the Veldt: Leap is offered, and no monster gives experience.
    constexpr bool onTheVeldt() const { return (bits & kOnTheVeldtBit) != 0; }
    // The field's music plays on through the battle: no victory fanfare.
    constexpr bool keepFieldMusic() const { return (bits & kKeepFieldMusicBit) != 0; }

    // Gau cannot turn up after this battle; the other seven bits are left as they are.
    constexpr void clearGauMayAppear() { bits = static_cast<std::uint8_t>(bits & ~kGauMayAppearBit); }

    constexpr bool operator==(const FieldBattleFlags&) const = default;
};

}  // namespace ostinato::battle
