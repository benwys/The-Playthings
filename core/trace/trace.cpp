#include "trace.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

namespace fpp {
namespace {

constexpr double inf = std::numeric_limits<double>::infinity();

bool sameTime(double a, double b) {
    return a == b || (std::isfinite(a) && std::isfinite(b) &&
                      std::abs(a - b) <= 32 * std::numeric_limits<double>::epsilon() *
                                             std::max(std::abs(a), std::abs(b)));
}

struct Surface {
    double depth;
    Vec3 normal;
};

// Slab test. At a corner the first tied axis (X, Y, Z) owns the normal.
std::optional<Surface> intersect(const Box& box, Ray grid, double start, double end) {
    double near = -inf, far = inf;
    int face = -1;
    for (int i = 0; i < 3; ++i) {
        const double o = grid.eye[i], d = grid.direction[i];
        if (d == 0) {
            if (o < box.low[i] || o > box.high[i]) return {};
            continue;
        }
        double a = (box.low[i] - o) / d, b = (box.high[i] - o) / d;
        if (a > b) std::swap(a, b);
        if (a > near && !sameTime(a, near)) face = i;
        near = std::max(near, a);
        far = std::min(far, b);
    }
    if (face < 0 || (near > far && !sameTime(near, far)) ||
        (near < start && !sameTime(near, start)) || (near > end && !sameTime(near, end)))
        return {};
    const double sign = grid.direction[face] > 0 ? -1 : 1;
    return Surface{near, {face == 0 ? sign : 0, face == 1 ? sign : 0, face == 2 ? sign : 0}};
}

// nullopt means the segment is clear. A present but unknown hit stops traversal.
std::optional<Hit> visit(const RenderScene& scene, Coord cell, Ray grid, double length,
                         double start, double end) {
    if (!scene.known(cell)) return Hit{};
    std::optional<Hit> best;
    for (const auto& box : scene.boxes(cell)) {
        const auto& o = grid.eye;
        if (start == 0 && o.x > box.low.x && o.x < box.high.x && o.y > box.low.y &&
            o.y < box.high.y && o.z > box.low.z && o.z < box.high.z)
            return Hit{};
        auto surface = intersect(box, grid, start, end);
        if (!surface || (best && surface->depth >= best->viewDepth)) continue;
        const auto [t, n] = *surface;
        const Vec3 point = o + grid.direction * t;
        best = Hit{HitKind::surface,
                   cell,
                   t,
                   t * length,
                   n,
                   box.part,
                   box.material,
                   n.x ? point.y - cell.y : point.x - cell.x,
                   n.z ? point.y - cell.y : point.z - cell.z};
    }
    return best;
}

} // namespace

Hit trace(const RenderScene& scene, Ray ray) {
    const auto d = ray.direction;
    const double length = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (!(length > 0 && std::isfinite(length))) return {};
    const double limit = maxDistance / length;
    ray.eye.z /= scene.geometry.levelHeight;
    ray.direction.z /= scene.geometry.levelHeight;
    const auto o = ray.eye;
    if (!(o.x >= 0 && o.x < scene.extent.x && o.y >= 0 && o.y < scene.extent.y && o.z >= 0 &&
          o.z < scene.extent.z && std::isfinite(ray.direction.z)))
        return {};

    std::array<int, 3> cell{int(o.x), int(o.y), int(o.z)}, step{};
    std::array<double, 3> next{}, delta{};
    for (int i = 0; i < 3; ++i) {
        const double v = ray.direction[i];
        if (v == 0) {
            next[i] = delta[i] = inf;
        } else {
            step[i] = v > 0 ? 1 : -1;
            next[i] = (cell[i] + (v > 0) - o[i]) / v;
            delta[i] = std::abs(1 / v);
        }
    }

    double start = 0;
    for (int transitions = 0; transitions <= maxTransitions; ++transitions) {
        const double end = std::min({next[0], next[1], next[2]});
        const Coord current{cell[0], cell[1], cell[2]};
        if (auto hit = visit(scene, current, ray, length, start, std::min(end, limit))) return *hit;
        if (end > limit || transitions == maxTransitions) break;

        unsigned mask = 0;
        for (int i = 0; i < 3; ++i)
            if (sameTime(next[i], end)) mask |= 1u << i;
        // A ray touching an edge or vertex also touches the cells beside it.
        // Test all proper, nonempty subsets of the crossed axes at that instant.
        if ((mask & (mask - 1)) != 0) {
            for (unsigned side = 1; side < mask; ++side) {
                if ((side & mask) != side) continue;
                Coord adjacent{cell[0] + ((side & 1) ? step[0] : 0),
                               cell[1] + ((side & 2) ? step[1] : 0),
                               cell[2] + ((side & 4) ? step[2] : 0)};
                if (auto hit = visit(scene, adjacent, ray, length, end, end)) return *hit;
            }
        }
        for (int i = 0; i < 3; ++i) {
            if (mask & (1u << i)) {
                cell[i] += step[i];
                next[i] += delta[i];
            }
        }
        start = end;
    }
    return {};
}

HitBuffer traceFrame(const RenderScene& scene, const View& view) {
    if (view.info().key != scene.key) throw std::invalid_argument("view made for another scene");
    HitBuffer hits(view.info());
    for (int row = 0; row < view.info().rows; ++row)
        for (int col = 0; col < view.info().cols; ++col)
            hits.at(col, row) = trace(scene, view.ray(col, row));
    return hits;
}

} // namespace fpp
