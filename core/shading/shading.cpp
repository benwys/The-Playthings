#include "detail.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fpp {
namespace {

using detail::fract;
using detail::grain;

// A recessed seam and a narrow highlight along the upper lip.
double joint(double x, double width) {
    const double s = fract(x);
    const double groove = std::max(0., 1 - std::min(s, 1 - s) / width);
    const double lip = std::max(0., 1 - std::abs(1 - s - width) / width);
    return 1 - .73 * groove + .19 * lip;
}

double stone(double u, double v, bool horizontal) {
    // Square paving on a horizontal face, staggered courses of masonry on walls.
    const double row = horizontal ? v * 1.5 : v * 5;
    const double col = u * 1.5 + (horizontal ? 0 : fract(std::floor(row) * .5));
    const double block = .82 + .32 * grain(col, row);
    return block * joint(col, .085) * joint(row, horizontal ? .085 : .16);
}

double wood(double u, double v, Part part) {
    // Long fibres along planks. The two cross rails belong to the leaf.
    const double z = fract(v);
    const bool rail = part == Part::door && std::abs(std::abs(z - .48) - .265) < .052;
    const double across = rail ? v : u, along = rail ? u : v;
    const double plank = across * 6;
    const double fibre = across * 34 + .45 * std::sin(12 * along + std::floor(plank));
    const double detail = .88 + .24 * grain(fibre, along * 3);
    if (part == Part::frame) return detail; // solid trim without plank seams
    const double board = .80 + .33 * grain(plank, 0);
    return rail ? 1.17 * detail : board * detail * joint(plank, .16);
}

double reflectance(const Hit& h, Coord origin, double texture) {
    // Hit.u/v are relative to the owning cell, with axes YZ, XZ or XY.
    const auto& n = h.normal;
    const auto p = h.cell;
    const double u = (n.x ? double(origin.y) + p.y : double(origin.x) + p.x) + h.u;
    const double v = (n.z ? double(origin.y) + p.y : double(origin.z) + p.z) + h.v;
    const double weight = texture * std::clamp((9 - h.distance) / 6, 0., 1.);
    auto mix = [weight](double base, double factor) { return base * (1 + weight * (factor - 1)); };
    switch (h.material) {
    case Material::stone:
        return mix(.97, stone(u, v, n.z != 0));
    case Material::wood:
        return mix(h.part == Part::frame ? 1.04 : .85, wood(u, v, h.part));
    case Material::soil:
        return mix(.82, .78 + .32 * grain(5 * u, 5 * v) + .12 * grain(13 * u, 13 * v));
    default:
        return .9; // known shape, unknown substrate
    }
}

} // namespace

ShadedFrame shade(const HitBuffer& hits, const ShadingProfile& profile, ShadingContext context) {
    const auto& [halfDepth, mode, light, ambient, sun, texture, fill, below, contact] = profile;
    const double length = std::hypot(sun.x, sun.y, sun.z);
    if (!(std::isfinite(halfDepth) && halfDepth > 0 && light >= 0 && light <= 1 && ambient >= 0 &&
          ambient <= 1 && texture >= 0 && texture <= 1 && fill >= 0 && fill <= 1 && below >= 0 &&
          below <= 1 && contact >= 0 && contact <= 1 && length > 0 && std::isfinite(length)))
        throw std::invalid_argument("invalid shading profile");
    const Vec3 direction{sun.x / length, sun.y / length, sun.z / length};
    if (mode != Lighting::diagnostic && mode != Lighting::surfaces)
        return detail::relief(hits, profile, context, direction);
    ShadedFrame frame(hits.info());
    for (int row = 0; row < hits.info().rows; ++row)
        for (int col = 0; col < hits.info().cols; ++col) {
            const Hit& hit = hits.at(col, row);
            if (hit.kind != HitKind::surface) continue;
            const auto& n = hit.normal;
            auto& out = frame.at(col, row);
            out = {hit.kind, hit.viewDepth, n};
            if (mode == Lighting::diagnostic) {
                out.luminance = 1 / (1 + hit.viewDepth / halfDepth);
                continue;
            }
            const double cosine = n.x * direction.x + n.y * direction.y + n.z * direction.z;
            const double diffuse = ambient + (1 - ambient) * std::max(0., cosine);
            const double fade = std::exp2(-hit.distance / halfDepth);
            const double levels = double(context.level) - hit.cell.z;
            const double depth = levels > 0 ? std::pow(below, levels) : 1;
            const double lit = diffuse * fade * depth * reflectance(hit, context.origin, texture);
            out.luminance = std::clamp(light * (fill + (1 - fill) * lit), 0., 1.);
            if (hit.material == Material::wood) out.tint = Tint::amber;
        }
    return frame;
}

} // namespace fpp
