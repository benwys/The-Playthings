#pragma once

#include "core/scene/scene.h"

#include <span>

namespace fpp {

struct Vec3 {
    double x{}, y{}, z{};
    double operator[](int axis) const { return axis == 0 ? x : axis == 1 ? y : z; }
    Vec3 operator+(Vec3 b) const { return {x + b.x, y + b.y, z + b.z}; }
    Vec3 operator*(double k) const { return {x * k, y * k, z * k}; }
    bool operator==(const Vec3&) const = default;
};

struct GeometryProfile {
    double levelHeight = 1;
    double slab = 1.0 / 16;
    double doorThickness = 1.0 / 8;
    double frame = 1.0 / 16;           // jamb width in tiles, lintel height as a fraction of H
    double frameDepth = doorThickness; // along the door normal, centred on the same plane
};

enum class Part { wall, slab, door, frame };
struct Box {
    Vec3 low, high; // absolute scene coordinates in grid units (one level per Z)
    Part part;
    Material material;
};

class RenderScene {
  public:
    explicit RenderScene(const VisibleScene& source, GeometryProfile profile = {});
    const SceneKey key;
    const Coord player, extent, origin;
    const GeometryProfile geometry;
    bool known(Coord p) const;
    std::span<const Box> boxes(Coord p) const;

  private:
    struct Range {
        std::size_t start{};
        int count = -1; // -1 unknown, 0 known empty
    };
    std::vector<Range> grid_;
    std::vector<Box> boxes_;
    const Range* lookup(Coord p) const;
};

} // namespace fpp
