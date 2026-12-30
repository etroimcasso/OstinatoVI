#include "battle/max_boost.h"

namespace ostinato::battle {

int boostedMaximum(int maximum, MaxBoost boost) {
    switch (boost) {
        case MaxBoost::None: return maximum;
        case MaxBoost::Plus12Point5Percent: return maximum + maximum / 8;
        case MaxBoost::Plus25Percent: return maximum + maximum / 4;
        case MaxBoost::Plus50Percent: return maximum + maximum / 2;
    }
    return maximum;
}

}  // namespace ostinato::battle
