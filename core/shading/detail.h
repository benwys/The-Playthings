#pragma once

#include "shading.h"

#include <cmath>

namespace fpp::detail {

inline double fract(double x) {
    return x - std::floor(x);
}

// Stable variation per block or fibre. Signed map coordinates are valid near the
// edge of a capture. Only unsigned arithmetic wraps, independent of the game RNG.
inline double grain(double u, double v) {
    auto index = [](double x) { return std::uint32_t(std::int64_t(std::floor(x))); };
    auto n = index(u) * 0x9e3779b9u + index(v) * 0x85ebca6bu;
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    n ^= n >> 16;
    return (n >> 8) / 16777216.;
}

ShadedFrame relief(const HitBuffer&, const ShadingProfile&, ShadingContext, Vec3 direction);

} // namespace fpp::detail
