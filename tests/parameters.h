#pragma once

#include "core/profile.h"

#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace fpp::test {

inline double number(std::string_view text) {
    double value{};
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(value))
        throw std::invalid_argument("invalid numeric parameter");
    return value;
}

// Sets one camera or geometry field given as name=value. Other names return false.
inline bool setParameter(VisualProfile& profile, std::string_view arg) {
    auto& g = profile.geometry;
    auto& c = profile.camera;
    const std::pair<std::string_view, double*> fields[]{{"hFov=", &c.horizontalFov},
                                                        {"eyeHeight=", &c.eyeHeight},
                                                        {"H=", &g.levelHeight},
                                                        {"slab=", &g.slab},
                                                        {"doorThickness=", &g.doorThickness},
                                                        {"frame=", &g.frame},
                                                        {"frameDepth=", &g.frameDepth}};
    for (const auto& [name, field] : fields) {
        if (arg.starts_with(name)) {
            *field = number(arg.substr(name.size()));
            return true;
        }
    }
    return false;
}

} // namespace fpp::test
