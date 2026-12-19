#include "detail.h"

#include <algorithm>
#include <cmath>

namespace fpp::detail {
namespace {

double saturate(double x) {
    return std::clamp(x, 0., 1.);
}

double square(double x) {
    return x * x;
}

// Smooth fields for broad changes of plane. Discrete grain is reserved for tool marks.
double noise(double x, double y) {
    const double a = fract(x), b = fract(y);
    return std::lerp(std::lerp(grain(x, y), grain(x + 1, y), a),
                     std::lerp(grain(x, y + 1), grain(x + 1, y + 1), a), b);
}

struct Finish {
    double value;
    Hatch hatch;
    Tint tint = Tint::neutral;
};

// Each course has its own pitch, broken joints and a bright upper bevel. A known wall
// without a material gets broader, neutral facets rather than a mineral colour.
Finish blocks(double u, double v, bool paving, bool neutral) {
    const double chip = grain(u * 29, v * 31);
    const double cut = noise(9 * u, 15 * v);
    const double course = v * (paving    ? 1.65
                               : neutral ? 4
                                         : 5) +
                          .19 * (cut - .5) + .05 * (chip - .5);
    const double row = std::floor(course);
    const double stone =
        u * (1.12 + .67 * grain(row, 2)) + grain(row, 5) + .074 * (cut - .5) + .02 * (chip - .5);
    const double x = fract(stone), y = fract(course);
    const double broad = grain(stone, row);
    const double vx = std::min(x, 1 - x) * 2.4, vy = std::min(y, 1 - y);
    const double edge = std::min({vx, vy, vx + vy - .088});
    const double facet =
        .15 + .51 * broad + .21 * (1 - x) + .35 * y + .40 * (cut - .5) + .21 * (chip - .5);
    // A short split rising from the joint on a few blocks.
    if (broad < .37 && y < .64 - cut * .23 &&
        std::abs(x - .23 - .7 * broad - .12 * cut - .19 * y) < .016)
        return {.12, Hatch::cut};
    const double bevel = 1 - saturate((edge - .035) * 7);
    if (edge < .036 + .024 * chip) return {.13, Hatch::horizontal};
    const bool lit = y > .83 || x < .064;
    const double value = facet * (1 + bevel * (lit ? 2.45 : -.84));
    return {value, bevel > .4 || paving ? Hatch::horizontal : Hatch::cut,
            lit && bevel > .3 ? Tint::cool : Tint::neutral};
}

Finish earth(double u, double v, bool ground) {
    const double bend = noise(2 * u, 2 * v);
    const double cut = noise(7 * u, 9 * v);
    const double fleck = grain(23 * u, 27 * v);
    if (ground) {
        const double patch = .37 + .81 * bend + .31 * cut + .16 * (fleck - .5);
        return {patch, fleck > .79 ? Hatch::grain : Hatch::horizontal};
    }
    // Beds of earth on a cut slope. Break the ledges up with irregular fissures.
    const double bed = v * 6 + .83 * bend + .35 * cut;
    const double fault = u * 2 + grain(0, bed) + .22 * cut;
    const double lip = saturate((fract(bed) - .72) * 4);
    const double shadow = std::min(saturate(fract(bed) * 4), saturate(fract(fault) * 12));
    const double rough = .42 + .52 * grain(fault, bed) + .44 * cut + .32 * (fleck - .5);
    return {(rough + .55 * lip) * (.2 + .8 * shadow), lip > .3 ? Hatch::horizontal : Hatch::grain};
}

Finish timber(double u, double v, const Hit& h, double frame) {
    const double x = h.u, z = h.v;
    const bool lintel = h.part == Part::frame && (z >= 1 - frame || h.normal.z);
    const double along = lintel ? u : v, across = lintel ? v : u;
    const double fibre = across * 52 + .74 * noise(6 * across, 3 * along);
    const double streak = .65 + .57 * grain(fibre, 2 * along) + .13 * grain(fibre * 2, along * 7);
    const Hatch lines = lintel ? Hatch::horizontal : Hatch::vertical;
    if (h.part == Part::frame) {
        const double section = (lintel ? 1 - z : std::min(x, 1 - x)) / frame;
        // Recesses have their own narrow band. It continues around the soffit.
        if (section > 1 || h.normal.z) return {.51 * streak, lines, Tint::bronze};
        if (section < .15 || section > .84) return {1.52, lines, Tint::brass};
        const double channel = std::abs(section - .5);
        const double tooth = std::abs(fract((lintel ? x : z) * 9) - .5);
        if (channel < .24 && std::abs(channel - .52 * tooth) < .10)
            return {1.4 * streak, lines, Tint::bronze};
        return {.25 * streak, lines};
    }
    if (h.part != Part::door) return {streak, lines, Tint::bronze};

    // Forged straps and a compass rose, entirely within the leaf.
    const double dx = std::abs(x - .5), dz = std::abs(z - .49);
    const double diamond = dx + 1.06 * dz;
    if (diamond < .268) {
        const double point = std::max(dx, dz) + 2.28 * std::min(dx, dz);
        const double glint = (x < .5 ? .26 : 0) + (z > .49 ? .36 : 0);
        if (diamond > .232) return {.10, Hatch::cut};
        if (diamond > .199) return {1.13 + glint, Hatch::cut, Tint::brass};
        if (diamond < .054) return {1.85, Hatch::cut, Tint::brass};
        if (point < .193 && diamond > .087) return {.95 + glint, Hatch::cut, Tint::brass};
        return {.15 + .23 * glint, Hatch::grain, Tint::cool};
    }
    const double strap = std::abs(dz - .29);
    if (strap < .053 || dx > .37) {
        const double rivet = std::abs(fract((x - .5) * 6 + .5) - .5);
        if (rivet + 6 * strap < .16) return {1.7, Hatch::cut, Tint::brass};
        if (strap > .036 || dx > .39)
            return {strap < .05 && (z < .49) == (dz < .29) ? .99 : .13, Hatch::horizontal,
                    Tint::cool};
        return {.24 + .13 * streak, Hatch::horizontal, Tint::cool};
    }
    const double board = (x - .5) * 7;
    const double seam = fract(board);
    if (seam < .10) return {.12, lines};
    if (seam < .21) return {.94, lines, Tint::bronze};
    const double value = (.31 + .35 * grain(board, std::floor(v))) * streak;
    return {value, lines, value > .42 ? Tint::bronze : Tint::neutral};
}

// Two walls can face the same way and still be on different planes.
bool samePlane(const Hit& a, const Hit& b) {
    if (a.normal != b.normal || a.part != b.part) return false;
    return a.normal.x   ? a.cell.x == b.cell.x
           : a.normal.y ? a.cell.y == b.cell.y
                        : a.cell.z == b.cell.z;
}

struct Contact {
    double shadow{}, rim{};
};

// Stop at an unconfirmed ray or the first different plane in each direction.
// The darker side is always behind the lip. Use no geometry beyond the hit buffer.
Contact contact(const HitBuffer& hits, int x, int y, const Hit& center) {
    const auto& info = hits.info();
    Contact result;
    const int radius = std::clamp(int(info.cols / (14 + 6 * center.viewDepth)), 1, 16);
    for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        for (int step = 1; step <= radius; ++step) {
            const int col = x + dx * step, row = y + dy * step;
            if (col < 0 || col >= info.cols || row < 0 || row >= info.rows) break;
            const auto& other = hits.at(col, row);
            if (other.kind != HitKind::surface) break;
            if (samePlane(center, other)) continue;
            const double delta = center.viewDepth - other.viewDepth;
            if (delta > -.015 * center.viewDepth)
                result.shadow +=
                    (1. - double(step) / (radius + 1)) * (.54 + .46 * saturate(8 * delta));
            if (step <= 2 && -delta > .16 * center.viewDepth)
                result.rim = std::max(result.rim, step == 1 ? 1. : .6);
            break;
        }
    }
    result.shadow = saturate(result.shadow);
    return result;
}

ShadedSample engrave(const Hit& h, const ShadingProfile& p, ShadingContext context, Vec3 direction,
                     Contact edge) {
    const auto& n = h.normal;
    const auto cell = h.cell;
    const double u =
        (n.x ? double(context.origin.y) + cell.y : double(context.origin.x) + cell.x) + h.u;
    const double v =
        (n.z ? double(context.origin.y) + cell.y : double(context.origin.z) + cell.z) + h.v;
    const bool lower = cell.z < context.level;
    const double detail = p.texture * saturate((6.5 - h.distance) / 4.5) * (lower ? .32 : 1);
    const bool wood = h.material == Material::wood;
    Finish f{1, Hatch::plain};
    if (detail > 0) {
        if (wood)
            f = timber(u, v, h, context.frameWidth);
        else if (h.material == Material::soil)
            f = earth(u, v, n.z);
        else
            f = blocks(u, v, n.z, h.material == Material::none);
    }
    const double sun = std::max(0., n.x * direction.x + n.y * direction.y + n.z * direction.z);
    const double diffuse = p.ambient + (1 - p.ambient) * sun;
    const double fade = std::exp2(-h.distance / p.halfDepth);
    const double levels = double(context.level) - cell.z;
    const double depth = levels > 0 ? std::pow(p.below, levels) : 1;
    const double du = n.x ? cell.y + h.u - context.eye.y : cell.x + h.u - context.eye.x;
    const double dv =
        n.z ? cell.y + h.v - context.eye.y : (cell.z + h.v) * context.levelHeight - context.eye.z;
    // Dot product with the direction to the observer from the two tangential components.
    const double facing =
        h.distance > 0 ? std::sqrt(saturate(1 - (square(du) + square(dv)) / square(h.distance)))
                       : 0;
    const double pool = n.z ? facing : facing * (1 - .68 * saturate(std::abs(dv + .14)));
    const double plane = .40 + .60 * saturate(1 - std::abs(dv + .12) * 1.6);
    double key;
    Tint tint = f.tint;
    if (p.mode == Lighting::etching) {
        key = .23 + .8 * diffuse;
        if (!wood) tint = Tint::neutral;
    } else if (p.mode == Lighting::firelight) {
        key = (.38 * diffuse + 1.23 * pool) * fade;
        if (!wood) tint = h.distance < 2.6 ? Tint::bronze : Tint::neutral;
    } else {
        const double spot = square(facing);
        if (wood) {
            key = .51 * diffuse + .58 * pool;
        } else if (n.z) {
            const double shafts = .66 + .43 * noise(.68 * u + .19 * v, .54 * v);
            const double lobe = 1 / (1 + .82 * square(du + .18 * dv) + .09 * square(dv));
            key = (.38 * diffuse + .51 * pool + .49 * lobe * (1 - facing)) * shafts;
            if (h.distance > 4.5) tint = Tint::cool;
        } else {
            // Grazing light picks out one face. Narrow the pool where it hits
            // the front wall so the edges of a room fall into shadow.
            const double rake =
                1 / (1 + 4.6 * square(du + .92 * dv + .62) + 2.1 * square(dv + .07));
            key = (.19 * diffuse + .47 * sun + .18 * pool) * plane + (.41 + sun) * spot * rake;
            if (sun < .15 && f.value > .84) tint = Tint::cool;
            if (rake > .38 && sun > 0 && facing > .4 && f.value > .93) tint = Tint::bronze;
        }
    }
    if (n.z > 0) key *= 1.04 + .14 * facing;
    if (n.z < 0) key *= .55;
    // Keep silhouettes distinct from the ground even beyond the reach of the lamp.
    const double air = !n.z ? .22 * (1 - fade) : 0;
    const double reflectance = 1 + detail * (f.value - 1);
    const double rim = p.contact * edge.rim * (wood ? .10 : .46) * fade;
    const double light =
        (air + key * fade * reflectance + rim) * (1 - p.contact * edge.shadow) * depth;
    // Roll the brightest facets off gradually. Keep individual cuts in a light patch
    // instead of clipping the entire face to the densest character.
    const double shoulder = std::max(0., light - .56);
    const double mapped = std::min(light, .56) + shoulder / (1 + shoulder / .44);
    const double luminance = saturate(p.light * (p.fill + (1 - p.fill) * mapped));
    return {h.kind, h.viewDepth, n, luminance, tint, f.hatch};
}

} // namespace

ShadedFrame relief(const HitBuffer& hits, const ShadingProfile& p, ShadingContext context,
                   Vec3 direction) {
    ShadedFrame frame(hits.info());
    for (int row = 0; row < hits.info().rows; ++row)
        for (int col = 0; col < hits.info().cols; ++col) {
            const Hit& h = hits.at(col, row);
            if (h.kind != HitKind::surface) continue;
            const auto edge = p.contact > 0 ? contact(hits, col, row, h) : Contact{};
            frame.at(col, row) = engrave(h, p, context, direction, edge);
        }
    return frame;
}

} // namespace fpp::detail
