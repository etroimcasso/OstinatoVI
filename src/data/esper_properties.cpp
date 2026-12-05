#include "data/esper_properties.h"

#include <cassert>
#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace ostinato {

const EsperProperties& getEsperProperties(EsperId id) {
    const auto raw = static_cast<std::size_t>(id);
    constexpr auto base = static_cast<std::size_t>(EsperId::RAMUH);
    assert(raw >= base && raw - base < kEsperProperties.size() &&
           "esper id out of range ($36..$50)");
    return kEsperProperties[raw - base].record;
}

std::span<const EsperProperties, kEsperNumbers> compiledEsperProperties() {
    static const EsperPropertiesByNumber properties = [] {
        EsperPropertiesByNumber all{};
        constexpr auto base = static_cast<std::size_t>(EsperId::RAMUH);
        for (const EsperPropertiesEntry& entry : kEsperProperties) {
            all[static_cast<std::size_t>(entry.id) - base] = entry.record;
        }
        return all;
    }();
    return properties;
}

EsperPropertiesByNumber esperPropertiesFrom(std::span<const std::uint8_t> fromTheTable) {
    static_assert(std::is_trivially_copyable_v<EsperProperties>);
    if (fromTheTable.size() < kEsperNumbers * sizeof(EsperProperties)) {
        throw std::invalid_argument("the esper properties of every esper number need 128 records' bytes");
    }
    EsperPropertiesByNumber all{};
    for (std::size_t number = 0; number < kEsperNumbers; ++number) {
        std::memcpy(&all[number], fromTheTable.data() + number * sizeof(EsperProperties), sizeof(EsperProperties));
    }
    return all;
}

}  // namespace ostinato
