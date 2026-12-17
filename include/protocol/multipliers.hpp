#pragma once

#include "runtime.hpp"

#include <cstring>

namespace pmw3_trainer::protocol {

constexpr std::uint32_t DefaultMultiplierBits(FeatureId feature) {
    return IsMultiplierFeature(feature) ? kDefaultMultiplierBits : kIdentityMultiplierBits;  // 1.5
}

// Used by control clients/tests only. Runtime validation/maintenance stays integer-only.
inline float MultiplierFloat(std::uint32_t bits) {
    float value = 0;
    static_assert(sizeof(value) == sizeof(bits));
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

inline std::uint32_t MultiplierBits(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

}  // namespace pmw3_trainer::protocol
