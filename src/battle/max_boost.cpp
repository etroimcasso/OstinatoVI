#include "battle/max_boost.h"

#include <cstdint>

namespace ostinato::battle {

namespace {

// The two bits a record keeps for each boost, as CalcMaxHPMP reads them through MaxHPMPTbl
// (battle/battle_main.asm:6669-6712) and CheckHPBoost writes them (:2456-2472).
constexpr std::uint8_t kNoBoostBits = 0;
constexpr std::uint8_t kPlus25PercentBits = 1;
constexpr std::uint8_t kPlus50PercentBits = 2;
constexpr std::uint8_t kPlus12Point5PercentBits = 3;
constexpr std::uint8_t kBoostBitsMask = 0x03;

}  // namespace

int boostedMaximum(int maximum, MaxBoost boost) {
    switch (boost) {
        case MaxBoost::None: return maximum;
        case MaxBoost::Plus12Point5Percent: return maximum + maximum / 8;
        case MaxBoost::Plus25Percent: return maximum + maximum / 4;
        case MaxBoost::Plus50Percent: return maximum + maximum / 2;
    }
    return maximum;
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

}  // namespace ostinato::battle
