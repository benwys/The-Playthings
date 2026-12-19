#include "geometry.h"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace fpp {
namespace {

void appendDoor(std::vector<Box>& boxes, Vec3 base, const Door& door, const GeometryProfile& g) {
    // Local X spans the passage. Both faces have the same recess, also for X-normal doors.
    auto panel = [&](double x0, double x1, double z0, double z1, double depth, Part part) {
        Vec3 lo{x0, .5 - depth / 2, z0}, hi{x1, .5 + depth / 2, z1};
        if (door.axis == DoorAxis::x) {
            std::swap(lo.x, lo.y);
            std::swap(hi.x, hi.y);
        }
        boxes.push_back({base + lo, base + hi, part, Material::wood});
    };
    const double inset = g.frame, top = 1 - inset;
    panel(0, inset, g.slab, 1, g.frameDepth, Part::frame);
    panel(1 - inset, 1, g.slab, 1, g.frameDepth, Part::frame);
    panel(inset, 1 - inset, top, 1, g.frameDepth, Part::frame);
    if (door.closed) panel(inset, 1 - inset, g.slab, top, g.doorThickness, Part::door);
}

} // namespace

RenderScene::RenderScene(const VisibleScene& source, GeometryProfile profile)
    : key(source.key), player(source.player), extent(source.extent()), origin(source.origin),
      geometry(profile) {
    const auto [height, slab, thickness, frame, frameDepth] = geometry;
    if (!(std::isfinite(height) && height > 0 && slab > 0 && slab < 1 && thickness > 0 &&
          thickness <= 1 && frame > 0 && frame < 0.5 && frame + slab < 1 && frameDepth > 0 &&
          frameDepth <= 1))
        throw std::invalid_argument("invalid geometry profile");

    const auto [w, h, d] = extent;
    grid_.resize(source.cellCount());
    std::vector<const Door*> doors(grid_.size());
    for (const auto& door : source.doors) {
        if (door.axis != DoorAxis::x && door.axis != DoorAxis::y)
            throw std::invalid_argument("invalid door axis");
        auto& entry = doors[source.index(door.cell)];
        if (entry || source.at(door.cell).shape != Shape::floor)
            throw std::invalid_argument("door without a unique floor");
        entry = &door;
    }
    for (int z = 0; z < d; ++z)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const Coord p{x, y, z};
                const auto cell = source.at(p);
                const auto index = source.index(p);
                auto& range = grid_[index];
                range.start = boxes_.size();
                const Vec3 base{double(x), double(y), double(z)};
                switch (cell.shape) {
                case Shape::empty:
                    break;
                case Shape::wall:
                    boxes_.push_back({base, base + Vec3{1, 1, 1}, Part::wall, cell.material});
                    break;
                case Shape::floor:
                    boxes_.push_back({base, base + Vec3{1, 1, slab}, Part::slab, cell.material});
                    if (const auto* door = doors[index]) appendDoor(boxes_, base, *door, geometry);
                    break;
                case Shape::unknown:
                default:
                    continue;
                }
                range.count = static_cast<int>(boxes_.size() - range.start);
            }
}

const RenderScene::Range* RenderScene::lookup(Coord p) const {
    if (p.x < 0 || p.y < 0 || p.z < 0 || p.x >= extent.x || p.y >= extent.y || p.z >= extent.z)
        return nullptr;
    return &grid_[(std::size_t(p.z) * extent.y + p.y) * extent.x + p.x];
}

bool RenderScene::known(Coord p) const {
    const auto* range = lookup(p);
    return range && range->count >= 0;
}

std::span<const Box> RenderScene::boxes(Coord p) const {
    const auto* range = lookup(p);
    if (!range || range->count <= 0) return {};
    return std::span(boxes_).subspan(range->start, range->count);
}

} // namespace fpp
