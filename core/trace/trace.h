#pragma once

#include "core/camera/camera.h"

namespace fpp {

enum class HitKind { unknown, surface };

struct Hit {
    HitKind kind = HitKind::unknown;
    Coord cell{};
    double viewDepth{}, distance{};
    Vec3 normal{};
    Part part{};
    Material material{};
    double u{}, v{}; // coordinates on the face, relative to the owning cell
    bool operator==(const Hit&) const = default;
};

inline constexpr double maxDistance = 24;
inline constexpr int maxTransitions = 128;

using HitBuffer = Frame<Hit>;

Hit trace(const RenderScene& scene, Ray ray);

// One ray per cell. The view must belong to a scene with the same key.
HitBuffer traceFrame(const RenderScene& scene, const View& view);

} // namespace fpp
