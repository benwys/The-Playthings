#pragma once

#include "core/trace/trace.h"

#include <cstdint>

namespace fpp {

enum class Tint : std::uint8_t { neutral, amber, bronze, brass, cool };

enum class Hatch : std::uint8_t { plain, cut, grain, horizontal, vertical };

struct ShadedSample {
    HitKind kind = HitKind::unknown;
    double viewDepth{};
    Vec3 normal{};
    double luminance{}; // 0 black, 1 the brightest tone of the style
    Tint tint = Tint::neutral;
    Hatch hatch = Hatch::plain;
    bool operator==(const ShadedSample&) const = default;
};

using ShadedFrame = Frame<ShadedSample>;

enum class Lighting { diagnostic, surfaces, etching, firelight, relief };

struct ShadingProfile {
    double halfDepth = 2; // diagnostic: axial depth, surfaces: distance along the ray
    Lighting mode = Lighting::diagnostic;
    double light = 1; // controlled illumination, independent of visibility
    double ambient = .38;
    Vec3 sun{.45, .55, .71}; // world direction towards the light
    double texture = 1;
    double fill = .14;  // weak diffuse light on confirmed surfaces
    double below = .65; // remaining direct light per level below the viewer
    double contact{};   // darkening near confirmed foreground surfaces
    bool operator==(const ShadingProfile&) const = default;
};

struct ShadingContext {
    Coord origin{}; // map location of the capture's local (0,0,0)
    int level{};    // local Z of the viewer
    Vec3 eye{};     // local position in world units
    double levelHeight = 1;
    double frameWidth = 3. / 32;
};

ShadedFrame shade(const HitBuffer& hits, const ShadingProfile& profile,
                  ShadingContext context = {});

} // namespace fpp
