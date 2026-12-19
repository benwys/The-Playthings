#include "check.h"
#include "core/profile.h"
#include "core/render/render.h"
#include "tests/replay/views.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>

using namespace fpp;
using namespace fpp::test;

namespace {

constexpr Viewport sizes[]{{108, 43}, {130, 45}};

double tone(Glyph g) {
    return brightness({char(g.code), g.fg}, classicFont, classicPalette);
}

ToneTable table(bool accents) {
    auto style = classicProfile.ascii;
    style.accents = accents;
    return ToneTable(style, classicFont, classicPalette);
}

void ink() {
    // Measured coverage, independent of the order of the characters in a family.
    auto ramp = wedge({{}, 4, 1, 256, 1});
    const auto mono = table(false);
    for (auto hatch :
         {Hatch::plain, Hatch::cut, Hatch::grain, Hatch::horizontal, Hatch::vertical}) {
        for (int col = 0; col < ramp.info().cols; ++col) ramp.at(col, 0).hatch = hatch;
        const auto cells = encode(ramp, mono);
        CHECK(cells.at(0, 0) == Glyph{} && tone(cells.at(255, 0)) == 1);
        for (int x = 1; x < ramp.info().cols; ++x)
            CHECK(tone(cells.at(x, 0)) >= tone(cells.at(x - 1, 0)));
    }

    // Only the east ray sees the far plane on the cross. Its lower diagonal
    // continues the step, then the upper one replaces it. Unknown rays carry
    // poisoned values to check that only confirmed evidence can tilt a stroke.
    ShadedFrame image({{}, 4, 1, 5, 5});
    const ShadedSample nearFace{HitKind::surface, 1, {0, 1, 0}, .5};
    const ShadedSample farFace{HitKind::surface, 5, {0, 1, 0}, .5};
    image.at(2, 2) = nearFace;
    image.at(3, 3) = farFace;
    auto center = [&] { return encode(image, mono).at(2, 2).code; };
    CHECK(center() == mono(.5).code);
    image.at(3, 2) = farFace;
    CHECK(center() == '/');
    image.at(3, 3).kind = HitKind::unknown;
    CHECK(center() == '|');
    image.at(3, 1) = farFace;
    CHECK(center() == '\\');
    std::cout << "5 non-decreasing tone ramps, axial evidence and both diagonals checked\n";
}

void contact() {
    HitBuffer hits({{}, 4, 1, 108, 1});
    const Hit back{HitKind::surface, {0, 0, 0}, 3, 3, {0, 1, 0}, Part::wall, Material::none};
    const Hit front{HitKind::surface, {0, 1, 0}, 2, 2, {0, 1, 0}, Part::wall, Material::none};
    auto p = classicProfile.shading;
    p.texture = 0;
    hits.at(50, 0) = back;
    const auto isolated = shade(hits, p);
    hits.at(52, 0) = front;
    hits.at(51, 0).viewDepth = std::numeric_limits<double>::quiet_NaN();
    hits.at(51, 0).material = Material::wood;
    const auto separated = shade(hits, p);
    CHECK(separated.at(50, 0) == isolated.at(50, 0));
    CHECK(separated.at(51, 0) == ShadedSample{});
    hits.at(51, 0) = back;
    const auto joined = shade(hits, p);
    CHECK(joined.at(51, 0).luminance < joined.at(50, 0).luminance);
    CHECK(joined.at(50, 0).luminance < isolated.at(50, 0).luminance);
    CHECK(joined.at(52, 0).luminance > separated.at(52, 0).luminance);
    p.contact = 0;
    CHECK(shade(hits, p).at(50, 0) == isolated.at(50, 0));
    p.contact = 1.01;
    rejects<std::invalid_argument>([&] { shade(hits, p); });
    std::cout << "Rim and contact on both sides of a step, no shading through unknowns\n";
}

void masks() {
    const auto color = table(true), mono = table(false);
    const auto& p = classicProfile;
    int pairs = 0;
    for (const auto size : sizes)
        for (const auto& shot : replayViews(p.camera, FPP_FIXTURES)) {
            const RenderScene scene(shot.source, p.geometry);
            const View view(scene, shot.camera, size);
            const auto v3 = render(scene, view, surfaceProfile.shading,
                                   ToneTable(surfaceProfile.ascii, classicFont, classicPalette));
            for (double light : {1., .6}) {
                auto settings = p.shading;
                settings.light = light;
                const auto f = render(scene, view, settings, color);
                CHECK(f.hits == v3.hits);
                const auto gray = encode(f.shaded, mono);
                CHECK(presentable(gray, view.info()) && presentable(f.glyphs, view.info()));
                double above = 0, below = 0;
                int top = 0, bottom = 0;
                for (std::size_t k = 0; k < f.hits.samples().size(); ++k) {
                    const auto& h = f.hits.samples()[k];
                    const auto g = f.glyphs.samples()[k], m = gray.samples()[k];
                    CHECK(g.bg == 0 && m.bg == 0 && g.code == m.code);
                    if (h.kind == HitKind::unknown) {
                        CHECK(g == Glyph{} && m == Glyph{} &&
                              f.shaded.samples()[k] == ShadedSample{});
                        continue;
                    }
                    CHECK(g.code != ' ' && (m.fg == 7 || m.fg == 8 || m.fg == 15));
                    CHECK(g == m || g.fg == 3 || g.fg == 6 || g.fg == 14);
                    if (g.fg == 14) CHECK(h.part == Part::door || h.part == Part::frame);
                    if (h.normal.z != 1 || h.part != Part::slab) continue;
                    if (h.cell.z < scene.player.z) {
                        below += tone(m);
                        ++bottom;
                    } else {
                        above += tone(m);
                        ++top;
                    }
                }
                if (std::string_view(shot.name).starts_with("opening")) {
                    CHECK(top && bottom);
                    std::cout << size.cols << " " << shot.name << " light " << light << " Z/Z-1 "
                              << above / top << " / " << below / bottom << '\n';
                    CHECK(above / top - below / bottom > .08);
                }
                ++pairs;
            }
        }
    CHECK(pairs == 44);
    std::cout << pairs << " pairs with and without accents, unchanged hit buffers\n";
}

// Compare the same surfaces in the actual north-facing views without relying on colour.
struct Patch {
    int count{};
    double sum{};
    double mean() const { return count ? sum / count : 0; }
};

struct Measures {
    Patch left, right, floor, jamb, leaf;
    int path{}, width{}; // floor in the centre column, leaf in the middle row
};

Measures measure(const Frames& f) {
    Measures result;
    const auto& info = f.hits.info();
    for (int y = 0; y < info.rows; ++y)
        for (int x = 0; x < info.cols; ++x) {
            const auto& h = f.hits.at(x, y);
            const auto g = f.glyphs.at(x, y);
            if (h.kind == HitKind::unknown) {
                CHECK(g == Glyph{});
                continue;
            }
            CHECK(g.code != ' ' && (g.fg == 7 || g.fg == 8 || g.fg == 15));
            if (h.part == Part::slab && h.normal.z != 1) continue;
            auto& patch = h.part == Part::wall    ? (x < info.cols / 2 ? result.left : result.right)
                          : h.part == Part::frame ? result.jamb
                          : h.part == Part::door  ? result.leaf
                                                  : result.floor;
            ++patch.count;
            patch.sum += tone(g);
            if (x == info.cols / 2 && h.part == Part::slab) ++result.path;
            if (y == info.rows / 2 && h.part == Part::door) ++result.width;
        }
    return result;
}

void routes() {
    const auto& p = classicProfile;
    const auto mono = table(false);
    auto v3Style = surfaceProfile.ascii;
    v3Style.accents = false;
    const ToneTable v3(v3Style, classicFont, classicPalette);
    for (const auto size : sizes) {
        int previousWidth = 0;
        for (std::string_view name :
             {"hall", "gate", "door-closed", "door-opened", "field", "corridor"}) {
            std::string base = std::string(FPP_GAME_SHOTS) + "/" + std::string(name);
            if (size.cols == 130) base += "-wide";
            auto source = loadScene(base + ".scene");
            // FPP1 scenes are local. Use the same world coordinates as the plugin.
            std::ifstream frame(base + ".frame");
            std::string tag;
            int version, cols, rows;
            auto& o = source.origin;
            auto& key = source.key;
            Revisions rev;
            CHECK(frame >> tag >> version >> cols >> rows >> key.mapEpoch >> key.captureSeq >>
                  rev.view >> rev.layout >> o.x >> o.y >> o.z);
            CHECK(tag == "FPPF" && version == 2 && cols == size.cols && rows == size.rows);
            const RenderScene scene(source, p.geometry);
            const View view(scene, p.camera, size, rev);
            const auto ref = render(scene, view, surfaceProfile.shading, v3);
            auto compare = [&](std::string_view style, const Frames& f) {
                CHECK(f.hits == ref.hits);
                const auto m = measure(f);
                std::cout << cols << 'x' << rows << ' ' << name << ' ' << style
                          << " path=" << m.path << " width=" << m.width << " leaf=" << m.leaf.count
                          << " frame=" << m.jamb.count << " tone L/R/floor=" << m.left.mean() << '/'
                          << m.right.mean() << '/' << m.floor.mean() << '\n';
                return m;
            };
            compare("surfaces", ref);
            auto trial = p.shading;
            trial.mode = Lighting::etching;
            compare("etching", render(scene, view, trial, mono));
            trial.mode = Lighting::firelight;
            compare("firelight", render(scene, view, trial, mono));
            const auto chosen = render(scene, view, p.shading, mono);
            const auto m = compare("relief", chosen);
            const bool closed = name == "hall" || name == "gate" || name == "door-closed";
            CHECK((m.leaf.count > 0) == closed);
            if (closed) {
                CHECK(chosen.hits.at(cols / 2, rows / 2).part == Part::door);
                CHECK(m.jamb.count && m.leaf.mean() > .25);
                CHECK(m.width > previousWidth);
                previousWidth = m.width;
            } else {
                CHECK(m.path > rows / 3 && m.floor.mean() > .28);
                if (name == "field") {
                    CHECK(m.left.count && !m.right.count && m.left.mean() > .18);
                    CHECK(m.floor.mean() - m.left.mean() > .07);
                } else if (name == "corridor") {
                    CHECK(m.left.count && m.right.count && m.left.mean() - m.right.mean() > .09);
                    CHECK(m.floor.mean() - m.right.mean() > .08);
                } else {
                    CHECK(m.jamb.count && m.jamb.mean() > .25);
                }
            }
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::string_view group = argv[1];
    if (group == "relief_ink")
        ink();
    else if (group == "relief_contact")
        contact();
    else if (group == "relief_masks")
        masks();
    else if (group == "relief_routes")
        routes();
    else
        return 2;
}
