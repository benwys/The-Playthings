#include "check.h"
#include "core/profile.h"
#include "core/render/render.h"
#include "tests/replay/views.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string_view>
#include <utility>

using namespace fpp;
using namespace fpp::test;

namespace {

constexpr Viewport sizes[]{{120, 45}, {108, 43}};

Frames draw(const Shot& shot, Viewport size, const VisualProfile& profile) {
    const RenderScene scene(shot.source, profile.geometry);
    const View view(scene, shot.camera, size, {profile.version, 1});
    return render(scene, view, profile.shading,
                  ToneTable(profile.ascii, classicFont, classicPalette));
}

double tone(Glyph g) {
    return brightness({char(g.code), g.fg}, classicFont, classicPalette);
}

bool stroke(Glyph g) {
    return std::string_view("|-/\\").find(char(g.code)) != std::string_view::npos;
}

void grayWedge() {
    const auto style = grayscaleProfile.ascii;
    const ToneTable table(style, classicFont, classicPalette);
    auto shallow = style;
    shallow.contrast = 1e-20;
    const ToneTable low(shallow, classicFont, classicPalette);
    CHECK(tone(low(0)) == 0 && tone(low(1)) == 1);
    for (double bad : {0., -1., std::numeric_limits<double>::quiet_NaN(),
                       std::numeric_limits<double>::infinity()}) {
        auto wrong = style;
        wrong.contrast = bad;
        rejects<std::invalid_argument>(
            [&] { ToneTable invalid(wrong, classicFont, classicPalette); });
        if (bad == 0) continue;
        wrong = style;
        wrong.edgeThreshold = bad;
        rejects<std::invalid_argument>(
            [&] { ToneTable invalid(wrong, classicFont, classicPalette); });
    }
    for (int cols : {256, 120, 108}) {
        const FrameInfo info{{}, 2, 1, cols, cols == 108 ? 43 : 45};
        const auto image = encode(wedge(info), table);
        double previous = -1;
        int steps = 0;
        for (int x = 0; x < cols; ++x) {
            const auto g = image.at(x, 0);
            CHECK(!stroke(g) && tone(g) >= previous);
            steps += tone(g) > previous;
            previous = tone(g);
            for (int y = 1; y < info.rows; ++y) CHECK(image.at(x, y) == g);
        }
        CHECK(tone(image.at(0, 0)) == 0 && previous == 1);
        CHECK(steps == int(style.ramp.size()));
        std::cout << cols << " columns, " << steps << " distinct levels, no decrease\n";
    }
}

void contours() {
    const auto style = grayscaleProfile.ascii;
    const ToneTable table(style, classicFont, classicPalette);
    const auto fill = table(.5);
    const ShadedSample face{HitKind::surface, 2, {0, 1, 0}, .5};
    ShadedFrame image({{}, 2, 1, 3, 3});
    image.at(1, 1) = face;
    auto center = [&] { return encode(image, table).at(1, 1); };
    CHECK(center() == fill);
    auto& right = image.at(2, 1);
    right = face;
    right.viewDepth *= 1 + style.edgeThreshold;
    CHECK(center() == fill);
    right.viewDepth += .001;
    CHECK(center().code == '|' && encode(image, table).at(2, 1) == fill);
    image.at(1, 0) = right;
    CHECK(center().code == '\\');
    image.at(1, 0) = {};
    image.at(1, 2) = right;
    CHECK(center().code == '/');
    right = {};
    CHECK(center().code == '-');
    image.at(1, 2) = {};
    right = face;
    right.normal = {1, 0, 0};
    right.viewDepth += .001;
    CHECK(center().code == '|');
    right.kind = HitKind::unknown;
    right.luminance = 1;
    right.viewDepth = 100;
    CHECK(center() == fill && encode(image, table).at(2, 1) == Glyph{});

    // Even very steep perspective must not stripe a single plane, including the border.
    ShadedFrame plane({{}, 2, 1, 6, 1});
    for (int x = 0; x < 6; ++x) {
        plane.at(x, 0) = face;
        plane.at(x, 0).viewDepth = 12. / (6 - x);
    }
    const auto rendered = encode(plane, table);
    for (const auto& g : rendered.samples()) CHECK(g == fill);
    std::cout << "4 directions, threshold, crease, blank neighbour and receding plane checked\n";
}

// Compare both encoders on the very same shaded samples. Every stroke needs
// independent evidence of a farther visible neighbour along the appropriate axis.
void grayscale() {
    auto flat = grayscaleProfile.ascii;
    flat.edgeThreshold = 0;
    const ToneTable coverage(flat, classicFont, classicPalette);
    const ToneTable directed(grayscaleProfile.ascii, classicFont, classicPalette);
    for (const auto size : sizes) {
        int lines = 0, surfaces = 0;
        for (const auto& shot : replayViews(grayscaleProfile.camera, FPP_FIXTURES)) {
            const auto f = draw(shot, size, grayscaleProfile);
            CHECK(presentable(f.glyphs, f.hits.info()));
            CHECK(f.shaded == shade(f.hits, diagnosticProfile.shading));
            const auto base = encode(f.shaded, coverage);
            CHECK(encode(f.shaded, directed) == f.glyphs);
            int outline = 0;
            for (int y = 0; y < size.rows; ++y)
                for (int x = 0; x < size.cols; ++x) {
                    const auto& a = f.shaded.at(x, y);
                    const auto g = f.glyphs.at(x, y);
                    if (a.kind != HitKind::surface) {
                        CHECK(g == Glyph{} && base.at(x, y) == Glyph{});
                        continue;
                    }
                    ++surfaces;
                    CHECK(g.bg == 0 && (g.fg == 7 || g.fg == 8 || g.fg == 15));
                    if (!stroke(g)) {
                        CHECK(g == base.at(x, y));
                        continue;
                    }
                    auto farther = [&](int u, int v) {
                        if (u < 0 || v < 0 || u >= size.cols || v >= size.rows) return false;
                        const auto& b = f.shaded.at(u, v);
                        return b.kind == HitKind::surface && b.viewDepth > a.viewDepth;
                    };
                    if (g.code != '-') CHECK(farther(x - 1, y) || farther(x + 1, y));
                    if (g.code != '|') CHECK(farther(x, y - 1) || farther(x, y + 1));
                    ++lines;
                    const auto& hit = f.hits.at(x, y);
                    if (hit.cell == pillar || hit.part == Part::frame ||
                        (shot.source.player.z == 1 && hit.cell.z == 1))
                        ++outline;
                }
            const std::string_view name = shot.name;
            if (!name.starts_with("live-")) CHECK(outline > 20);
            if (name == "closed") {
                int leaf = 0, trim = 0;
                for (std::size_t i = 0; i < f.hits.samples().size(); ++i) {
                    const auto& h = f.hits.samples()[i];
                    const auto g = f.glyphs.samples()[i];
                    if (h.part == Part::door) {
                        CHECK(g == Glyph{'W', 8, 0});
                        ++leaf;
                    }
                    if (h.part == Part::frame && h.normal.y == 1 && !stroke(g)) {
                        CHECK(g == Glyph{'X', 7, 0});
                        ++trim;
                    }
                }
                CHECK(leaf > 0 && trim > 0);
                std::cout << leaf << " leaf cells W/8, " << trim << " front frame fills X/7\n";
            }
        }
        std::cout << size.cols << " x " << size.rows << ", " << surfaces << " visible cells, "
                  << lines << " strokes on the near side\n";
    }
}

void hidden(const VisualProfile& profile, std::span<const Viewport> layouts = sizes) {
    int pairs = 0;
    for (const auto size : layouts)
        for (auto shot : shots(profile.camera)) {
            if (shot.source.doors.empty()) continue;
            const auto door = shot.source.doors.front();
            // The closed leaf hides the room. When open, insert an unknown barrier
            // before the room and poison the unconfirmed material as well.
            auto& s = shot.source;
            if (!door.closed)
                for (int x = 1; x < s.extent().x - 1; ++x) s.at({x, 3, 0}) = {};
            const auto before = draw(shot, size, profile);
            if (!door.closed)
                CHECK(std::ranges::any_of(before.hits.samples(),
                                          [](const Hit& h) { return h.kind == HitKind::unknown; }));
            for (int x = 1; x < s.extent().x - 1; ++x) {
                s.at({x, 2, 0}) = {Shape::wall, Material::wood};
                s.at({x, 1, 0}) = air;
                if (!door.closed) s.at({x, 3, 0}).material = Material::wood;
            }
            const auto after = draw(shot, size, profile);
            CHECK(before.hits == after.hits);
            CHECK(before.shaded == after.shaded);
            CHECK(before.glyphs == after.glyphs);
            // Positive control: with a clear passage the changed room must be visible.
            if (!door.closed) {
                for (int x = 1; x < s.extent().x - 1; ++x) s.at({x, 3, 0}) = floorTile;
                const auto visible = draw(shot, size, profile);
                for (int x = 1; x < s.extent().x - 1; ++x) s.at({x, 2, 0}) = floorTile;
                CHECK(visible.glyphs != draw(shot, size, profile).glyphs);
            }
            ++pairs;
        }
    CHECK(pairs == 8);
    std::cout << pairs << " pairs behind closed doors and unknown barriers identical\n";
}

void lighting() {
    auto p = surfaceProfile.shading;
    p.sun = {0, 3, 0};
    p.fill = 0;
    HitBuffer hits({{}, 3, 1, 3, 1});
    auto& h = hits.at(0, 0);
    h = {HitKind::surface, {}, 2, p.halfDepth, {0, 1, 0}, Part::wall, Material::none};
    hits.at(1, 0) = h;
    hits.at(1, 0).normal = {0, -1, 0};
    auto& unknown = hits.at(2, 0);
    unknown.material = Material::wood;
    unknown.u = std::numeric_limits<double>::quiet_NaN();
    const auto a = shade(hits, p);
    CHECK(a.info() == hits.info() && a.at(2, 0) == ShadedSample{});
    near(a.at(0, 0).luminance, .9 / 2);
    near(a.at(1, 0).luminance, .9 / 2 * p.ambient);
    h.distance *= 2; // same viewDepth
    near(shade(hits, p).at(0, 0).luminance, .9 / 4);
    near(shade(hits, p, {{}, 2}).at(0, 0).luminance, .9 / 4 * p.below * p.below);
    p.light = 0;
    const ToneTable table(surfaceProfile.ascii, classicFont, classicPalette);
    const auto black = encode(shade(hits, p), table);
    for (auto g : black.samples()) CHECK(g == Glyph{});
    for (double bad : {-1., 1.1, std::numeric_limits<double>::quiet_NaN(),
                       std::numeric_limits<double>::infinity()}) {
        for (auto member :
             {&ShadingProfile::ambient, &ShadingProfile::light, &ShadingProfile::texture,
              &ShadingProfile::fill, &ShadingProfile::below}) {
            auto invalid = p;
            invalid.*member = bad;
            rejects<std::invalid_argument>([&] { shade(hits, invalid); });
        }
    }
    for (auto sun : {Vec3{}, Vec3{1, 0, std::numeric_limits<double>::infinity()}}) {
        p.sun = sun;
        rejects<std::invalid_argument>([&] { shade(hits, p); });
    }
    std::cout
        << "light direction, half-distance, lower levels, darkness and invalid profiles checked\n";
}

// A fixed patch at identical distance, angle and illumination. Compare spatial
// variation without colour, first along a row, then along a column.
void materials() {
    auto style = surfaceProfile.ascii;
    style.accents = false;
    const ToneTable table(style, classicFont, classicPalette);
    constexpr int n = 48;
    for (double light : {1., .6}) {
        auto profile = surfaceProfile.shading;
        profile.light = light;
        auto patch = [&](Material m, double distance) {
            HitBuffer hits({{}, 3, 1, n, n});
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x)
                    hits.at(x, y) = {HitKind::surface, {}, distance,     distance,    {0, 1, 0},
                                     Part::wall,       m,  (x + .5) / n, (y + .5) / n};
            return encode(shade(hits, profile), table);
        };
        auto variation = [](const GlyphFrame& image) {
            int across = 0, down = 0;
            for (int y = 0; y < n; ++y)
                for (int x = 0; x < n; ++x) {
                    const auto g = image.at(x, y);
                    if (x > 0) across += image.at(x - 1, y) != g;
                    if (y > 0) down += image.at(x, y - 1) != g;
                }
            return std::pair{across, down};
        };
        for (auto m : {Material::stone, Material::wood, Material::soil, Material::none}) {
            const auto [x, y] = variation(patch(m, 2));
            if (m == Material::wood) CHECK(x > 2 * y);
            if (m == Material::stone) CHECK(y > x);
            if (m == Material::none)
                CHECK(x == 0 && y == 0);
            else
                CHECK(x > 0 && y > 0);
            CHECK(variation(patch(m, 9)) == std::pair{0, 0});
            std::cout << "light " << light << ", material " << int(m) << ", changes X/Y " << x
                      << "/" << y << "\n";
        }
    }
}

void anchored(const VisualProfile& profile) {
    // Re-centre a capture in all three axes. The local hit cells change but every
    // rendered pixel must stay the same. Include negative map coordinates.
    for (auto shot : shots(profile.camera)) {
        auto& src = shot.source;
        src.origin = {-8, 15, 3};
        const auto original = draw(shot, sizes[0], profile);
        const auto [w, h, d] = src.extent();
        const auto shift = [](Coord c) { return Coord{c.x + 1, c.y + 2, c.z + 1}; };
        VisibleScene moved({w + 1, h + 2, d + 1});
        for (int z = 0; z < d; ++z)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) moved.at(shift({x, y, z})) = src.at({x, y, z});
        moved.player = shift(src.player);
        moved.origin = {-9, 13, 2};
        for (auto door : src.doors)
            moved.doors.push_back({shift(door.cell), door.axis, door.closed});
        src = std::move(moved);
        const auto shifted = draw(shot, sizes[0], profile);
        CHECK(original.glyphs == shifted.glyphs);
        src.origin = {};
        CHECK(original.glyphs != draw(shot, sizes[0], profile).glyphs);
    }

    if (profile.version == 4) {
        std::cout << "8 re-centred captures, positive controls checked\n";
        return;
    }
    // One step changes distance but the central ray still hits the exact same
    // point of the leaf or stone pillar. Undo the known light falloff at that point.
    for (auto shot : {shots(profile.camera)[0], shots(profile.camera)[1]}) {
        const auto a = draw(shot, {1, 1}, profile);
        --shot.source.player.y;
        const auto b = draw(shot, {1, 1}, profile);
        const auto& ha = a.hits.at(0, 0);
        const auto& hb = b.hits.at(0, 0);
        CHECK(ha.kind == HitKind::surface && ha.cell == hb.cell && ha.part == hb.part);
        near(ha.distance - hb.distance, 1);
        near(ha.u, hb.u);
        near(ha.v, hb.v);
        const auto p = profile.shading;
        near((a.shaded.at(0, 0).luminance - p.fill) * std::exp2(1 / p.halfDepth),
             b.shaded.at(0, 0).luminance - p.fill);
    }
    std::cout << "8 re-centred captures, positive controls and 2 actual steps checked\n";
}

void palettes() {
    auto mono = surfaceProfile.ascii;
    mono.accents = false;
    const ToneTable gray(mono, classicFont, classicPalette);
    for (auto size : sizes)
        for (double light : {1., .6}) {
            auto p = surfaceProfile;
            p.shading.light = light;
            int surfaces = 0, accents = 0, blanks = 0;
            for (const auto& shot : replayViews(p.camera, FPP_FIXTURES)) {
                const auto f = draw(shot, size, p);
                const auto plain = encode(f.shaded, gray);
                const auto outline = draw(shot, size, grayscaleProfile).glyphs;
                CHECK(presentable(f.glyphs, f.hits.info()) && presentable(plain, f.hits.info()));
                int upper = 0, lower = 0;
                double top = 0, bottom = 0;
                for (std::size_t i = 0; i < plain.samples().size(); ++i) {
                    const auto& hit = f.hits.samples()[i];
                    const auto& s = f.shaded.samples()[i];
                    const auto g = f.glyphs.samples()[i], m = plain.samples()[i];
                    CHECK(m.code == g.code && m.bg == 0 && g.bg == 0);
                    if (hit.kind != HitKind::surface) {
                        CHECK(s == ShadedSample{} && g == Glyph{} && m == Glyph{});
                        ++blanks;
                        continue;
                    }
                    ++surfaces;
                    CHECK(s.luminance > 0 && s.luminance <= 1 && g.code != ' ');
                    CHECK(m.fg == 7 || m.fg == 8 || m.fg == 15);
                    CHECK((s.tint == Tint::amber) == (hit.material == Material::wood));
                    CHECK(stroke(g) == stroke(outline.samples()[i]));
                    if (stroke(g)) CHECK(g.code == outline.samples()[i].code);
                    if (g != m) {
                        CHECK(s.tint == Tint::amber && (g.fg == 6 || g.fg == 14));
                        ++accents;
                    }
                    if (hit.part != Part::slab || hit.normal.z != 1) continue;
                    if (hit.cell.z < shot.source.player.z) {
                        bottom += tone(m);
                        ++lower;
                    } else {
                        top += tone(m);
                        ++upper;
                    }
                }
                if (std::string_view(shot.name).starts_with("opening")) {
                    CHECK(upper && lower);
                    CHECK(top / upper - bottom / lower > .08);
                    std::cout << size.cols << ", light " << light << ", " << shot.name
                              << ", floor Z/Z-1 " << top / upper << "/" << bottom / lower << "\n";
                }
            }
            CHECK(accents > 0 && surfaces + blanks == 11 * size.cols * size.rows);
            std::cout << size.cols << " x " << size.rows << ", light " << light << ", " << surfaces
                      << " surfaces, " << accents << " warm, " << blanks << " unknown\n";
        }
}

void litHidden() {
    for (double light : {1., .6})
        for (bool accents : {false, true}) {
            auto p = surfaceProfile;
            p.shading.light = light;
            p.ascii.accents = accents;
            hidden(p);
        }
}

} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::string_view group = argv[1];
    if (group == "gray_wedge")
        grayWedge();
    else if (group == "contours")
        contours();
    else if (group == "grayscale")
        grayscale();
    else if (group == "gray_hidden")
        hidden(grayscaleProfile);
    else if (group == "lighting")
        lighting();
    else if (group == "materials")
        materials();
    else if (group == "anchored")
        anchored(surfaceProfile);
    else if (group == "relief_anchored")
        anchored(classicProfile);
    else if (group == "relief_hidden") {
        constexpr Viewport layouts[]{{108, 43}, {130, 45}};
        for (auto mode : {Lighting::etching, Lighting::firelight, Lighting::relief})
            for (double light : {1., .6})
                for (bool accents : {false, true}) {
                    auto p = classicProfile;
                    p.shading.mode = mode;
                    p.shading.light = light;
                    p.ascii.accents = accents;
                    hidden(p, layouts);
                }
    } else if (group == "palettes")
        palettes();
    else if (group == "lit_hidden")
        litHidden();
    else
        return 2;
}
