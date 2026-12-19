#pragma once

#include "core/ascii/ascii.h"

namespace fpp {

struct VisualProfile {
    unsigned version{};
    GeometryProfile geometry;
    Camera camera;
    ShadingProfile shading;
    AsciiStyle ascii;
};

// Use the geometry and camera together. The bare structures retain the original calibration.
inline constexpr VisualProfile diagnosticProfile{
    .version = 1,
    .geometry = {.levelHeight = 1.5,
                 .slab = 1. / 16,
                 .doorThickness = 1. / 8,
                 .frame = 3. / 32,
                 .frameDepth = 1. / 2},
    .camera = {.horizontalFov = 85, .eyeHeight = .55},
    .shading = {},
    .ascii = {},
};

// Grayscale keeps the diagnostic light buffer for direct comparisons.
inline constexpr VisualProfile grayscaleProfile{
    .version = 2,
    .geometry = diagnosticProfile.geometry,
    .camera = diagnosticProfile.camera,
    .shading = diagnosticProfile.shading,
    .ascii = {.ramp = classicRamp, .contrast = 2, .edgeThreshold = .075},
};

// Switching off accents retains the exact same glyphs.
inline constexpr VisualProfile surfaceProfile = [] {
    auto profile = grayscaleProfile;
    profile.version = 3;
    profile.shading = {.halfDepth = 4, .mode = Lighting::surfaces, .texture = .8};
    profile.ascii.accents = true;
    return profile;
}();

// All three treatments share the same camera, geometry and ink densities.
// Only the lighting of the relief changes. Keep v3 for replaying earlier captures.
inline constexpr VisualProfile classicProfile = [] {
    auto profile = surfaceProfile;
    profile.version = 4;
    profile.shading.mode = Lighting::relief;
    profile.shading.contact = .66;
    profile.shading.below = .50;
    profile.shading.texture = 1;
    profile.ascii.hatching = true;
    profile.ascii.smoothEdges = true;
    return profile;
}();

} // namespace fpp
