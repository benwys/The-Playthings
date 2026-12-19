#include "ascii.h"

#include <cmath>
#include <stdexcept>
#include <vector>

namespace fpp {
namespace {

// Rec. 709 weights on the stored values. Greys give exactly value / 255.
double luma(Rgb c) {
    return (2126. * c.r + 7152. * c.g + 722. * c.b) / 2550000.;
}

std::size_t level(double luminance) {
    if (!(luminance > 0)) return 0; // also NaN
    if (luminance >= 1) return 255;
    return std::size_t(std::lround(luminance * 255));
}

// An S curve fixing black, mid-grey and white. Compute it only when building the table.
double contrast(double x, double slope) {
    if (slope == 1 || x == 0 || x == 1) return x;
    const double v = 2 * x - 1;
    return .5 + .5 * slope * v / (1 + (slope - 1) * std::abs(v));
}

constexpr char strokes[]{'|', '-', '/', '\\'};

// Only the nearer sample can own a line. No depth, normal or tint from an
// unconfirmed sample may influence its neighbour.
int stroke(const ShadedFrame& frame, int x, int y, double threshold, bool smooth) {
    const auto& a = frame.at(x, y);
    const auto& info = frame.info();
    auto edge = [&](int dx, int dy) {
        const int col = x + dx, row = y + dy;
        if (col < 0 || row < 0 || col >= info.cols || row >= info.rows) return false;
        const auto& b = frame.at(col, row);
        if (b.kind != HitKind::surface || !(b.viewDepth > a.viewDepth)) return false;
        if (a.normal != b.normal) return true;
        if (b.viewDepth <= a.viewDepth * (1 + threshold)) return false;

        // On a receding plane inverse depth is affine in screen coordinates.
        // A steep floor or ceiling is not a series of steps.
        auto continuous = [&](int u, int v, double center, double other) {
            if (u < 0 || v < 0 || u >= info.cols || v >= info.rows) return false;
            const auto& c = frame.at(u, v);
            return c.kind == HitKind::surface && c.normal == a.normal && c.viewDepth > 0 &&
                   std::abs(2 - center / c.viewDepth - center / other) < 1e-8;
        };
        return !continuous(x - dx, y - dy, a.viewDepth, b.viewDepth) &&
               !continuous(col + dx, row + dy, b.viewDepth, a.viewDepth);
    };
    const int dx = edge(1, 0) ? 1 : edge(-1, 0) ? -1 : 0;
    const int dy = edge(0, 1) ? 1 : edge(0, -1) ? -1 : 0;
    if (smooth && (dx || dy)) {
        // Follow a slanted boundary across its staircase. A diagonal neighbour
        // alone cannot create a stroke. We still require an axial edge witness.
        int gx = dx * 2, gy = dy * 2;
        for (int u : {-1, 1})
            for (int v : {-1, 1})
                if (edge(u, v)) {
                    gx += u;
                    gy += v;
                }
        if (gx && gy && std::abs(gx) <= 3 * std::abs(gy) && std::abs(gy) <= 3 * std::abs(gx))
            return (gx > 0) == (gy > 0) ? 2 : 3;
    }
    if (dx && dy) return dx == dy ? 2 : 3;
    return dx ? 0 : dy ? 1 : -1;
}

} // namespace

double brightness(Tone tone, const FontProfile& font, const Palette& palette) {
    const auto code = static_cast<unsigned char>(tone.glyph);
    if (code < 32 || code > 126 || tone.fg >= palette.size())
        throw std::invalid_argument("tone outside printable ASCII or the palette");
    const int most = font.maxCoverage();
    if (font.cellWidth <= 0 || font.cellHeight <= 0 || most <= 0 ||
        most > font.cellWidth * font.cellHeight)
        throw std::invalid_argument("invalid font profile");
    return double(font.coverage[code - 32]) / most * luma(palette[tone.fg]);
}

ToneTable::ToneTable(const AsciiStyle& style, const FontProfile& font, const Palette& palette)
    : edgeThreshold_(style.edgeThreshold), accents_(style.accents), hatching_(style.hatching),
      smoothEdges_(style.smoothEdges) {
    if (!(style.contrast > 0 && std::isfinite(style.contrast) && edgeThreshold_ >= 0 &&
          std::isfinite(edgeThreshold_)))
        throw std::invalid_argument("invalid ASCII profile");
    auto fill = [&](auto& table, std::span<const Tone> ramp) {
        if (ramp.empty()) throw std::invalid_argument("empty tone ramp");
        std::vector<double> value;
        for (const auto& tone : ramp) value.push_back(brightness(tone, font, palette));
        for (std::size_t i = 0; i < table.size(); ++i) {
            const double target = contrast(double(i) / (table.size() - 1), style.contrast);
            std::size_t best = 0;
            for (std::size_t j = 1; j < value.size(); ++j)
                if (std::abs(value[j] - target) < std::abs(value[best] - target)) best = j;
            const auto& tone = ramp[best];
            table[i] = {static_cast<std::uint8_t>(tone.glyph), tone.fg, 0};
        }
    };
    fill(levels_, style.ramp);
    if (hatching_) {
        // Use the measured ink of the current font, but restrict the shapes
        // competing at a given density to the family suggested by the surface.
        constexpr std::string_view shapes[]{".,:+xX%W#M", ".,:+*oxO@#M", ".,:=~+x*%XW#M",
                                            ".'!:HWM"};
        for (std::size_t k = 0; k < fills_.size(); ++k) {
            std::vector<Tone> ink;
            for (std::uint8_t fg : {8, 7, 15})
                for (char ch : shapes[k]) ink.push_back({ch, fg});
            fill(fills_[k], ink);
        }
    }
    if (edgeThreshold_ > 0) {
        for (std::size_t i = 0; i < std::size(strokes); ++i) {
            const Tone line[]{{strokes[i], 8}, {strokes[i], 7}, {strokes[i], 15}};
            fill(strokes_[i], line);
        }
    }
}

Glyph ToneTable::operator()(double luminance) const {
    return levels_[level(luminance)];
}

GlyphFrame encode(const ShadedFrame& shaded, const ToneTable& tones) {
    GlyphFrame glyphs(shaded.info());
    for (int row = 0; row < shaded.info().rows; ++row)
        for (int col = 0; col < shaded.info().cols; ++col) {
            const auto& sample = shaded.at(col, row);
            if (sample.kind != HitKind::surface) continue;
            const auto i = level(sample.luminance);
            auto& g = glyphs.at(col, row);
            g = tones.levels_[i];
            if (tones.hatching_ && i && sample.hatch != Hatch::plain)
                g = tones.fills_.at(static_cast<unsigned>(sample.hatch) - 1)[i];
            if (tones.edgeThreshold_ > 0 && g.code != ' ' && sample.viewDepth > 0) {
                const int line = stroke(shaded, col, row, tones.edgeThreshold_, tones.smoothEdges_);
                if (line >= 0) g = tones.strokes_[line][i];
            }
            // The palette never changes the glyph or silhouette.
            if (!tones.accents_ || g.code == ' ') continue;
            if (sample.tint == Tint::cool && g.fg != 15) {
                g.fg = 3;
            } else if (sample.tint == Tint::brass) {
                g.fg = g.fg == 8 ? 6 : 14;
            } else if (sample.tint == Tint::bronze) {
                if (g.fg != 15) g.fg = 6;
            } else if (sample.tint == Tint::amber) {
                if (g.fg == 8)
                    g.fg = 6;
                else if (g.fg == 7)
                    g.fg = 14;
            }
        }
    return glyphs;
}

} // namespace fpp
