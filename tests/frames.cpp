#include "check.h"
#include "core/profile.h"
#include "core/render/render.h"
#include "tests/replay/output.h"
#include "tests/replay/views.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <limits>
#include <numbers>
#include <string>

using namespace fpp;
using namespace fpp::test;

namespace {

constexpr Viewport reference{120, 45, 8, 12}, second{108, 43, 8, 12}, wide{130, 45, 8, 12};

const ToneTable& tones() {
    static const ToneTable table(diagnosticProfile.ascii, classicFont, classicPalette);
    return table;
}

double tone(Glyph g) {
    return brightness({char(g.code), g.fg}, classicFont, classicPalette);
}

bool diagnostic(Glyph g) {
    return g.bg == 0 && std::ranges::any_of(diagnosticRamp, [g](Tone t) {
               return t.glyph == char(g.code) && t.fg == g.fg;
           });
}

Frames renderShot(const Shot& shot, Viewport viewport, Revisions revisions = {1, 1}) {
    const RenderScene scene(shot.source, diagnosticProfile.geometry);
    const View view(scene, shot.camera, viewport, revisions);
    return render(scene, view, diagnosticProfile.shading, tones());
}

// Every stage keeps the header, every cell has a diagnostic tone on black and
// cells without a surface stay blank.
void checkFrames(const Frames& f, const FrameInfo& info) {
    const auto cells = std::size_t(info.cols) * std::size_t(info.rows);
    CHECK(f.hits.info() == info && f.shaded.info() == info && f.glyphs.info() == info);
    CHECK(f.hits.samples().size() == cells && f.shaded.samples().size() == cells &&
          f.glyphs.samples().size() == cells);
    CHECK(presentable(f.glyphs, info));
    for (std::size_t i = 0; i < cells; ++i) {
        const auto g = f.glyphs.samples()[i];
        CHECK(g.code >= 32 && g.code <= 126 && g.fg < 16 && g.bg == 0 && diagnostic(g));
        CHECK((g.code == ' ') == (g.fg == 0));
        if (f.hits.samples()[i].kind != HitKind::surface) CHECK(g == Glyph{});
    }
}

void buffers() {
    for (auto [cols, rows] : {std::pair{0, 1}, {1, 0}, {-1, 5}})
        rejects<std::invalid_argument>([=] { GlyphFrame invalid({{}, 0, 0, cols, rows}); });
    GlyphFrame frame({{}, 0, 0, 3, 2});
    CHECK(frame.samples().size() == 6 && frame.at(2, 1) == Glyph{});
    frame.at(2, 1) = {'#', 15, 0};
    CHECK(frame.samples()[5] == Glyph{'#', 15, 0}); // row by row
    for (auto [col, row] : {std::pair{-1, 0}, {3, 0}, {0, 2}, {0, -1}})
        rejects<std::out_of_range>([&] { frame.at(col, row); });

    // The scene key and both revisions reach every stage unchanged.
    auto shot = shots(diagnosticProfile.camera)[5];
    shot.source.key = {3, {10, 9, 8}, 4, 42};
    const RenderScene scene(shot.source, diagnosticProfile.geometry);
    const View view(scene, shot.camera, reference, {7, 9});
    const FrameInfo info{shot.source.key, 7, 9, 120, 45};
    CHECK(view.info() == info);
    const auto f = render(scene, view, diagnosticProfile.shading, tones());
    checkFrames(f, info);

    // HitBuffer keeps every trace result, ShadedFrame its depth and normal.
    int surfaces = 0;
    for (int row = 0; row < 45; ++row)
        for (int col = 0; col < 120; ++col) {
            const Hit& hit = f.hits.at(col, row);
            CHECK(hit == trace(scene, view.ray(col, row)));
            const auto& s = f.shaded.at(col, row);
            CHECK(s.kind == hit.kind && s.viewDepth == hit.viewDepth && s.normal == hit.normal);
            if (hit.kind == HitKind::surface) {
                ++surfaces;
                near(s.luminance, 1 / (1 + hit.viewDepth / 2));
                CHECK(hit.u >= 0 && hit.u <= 1 && hit.v >= 0 && hit.v <= 1);
            } else {
                CHECK(s == ShadedSample{});
            }
        }
    CHECK(surfaces == 5400);
    std::cout << "HitBuffer and ShadedFrame keep all 5400 samples\n";

    for (double half : {0., -1., std::numeric_limits<double>::quiet_NaN(),
                        std::numeric_limits<double>::infinity()})
        rejects<std::invalid_argument>([&] { shade(f.hits, {half}); });
}

void cells() {
    // Palette indices follow g_src/init.cpp, not the order of colors.txt.
    CHECK(classicPalette[0] == Rgb{0, 0, 0} && classicPalette[15] == Rgb{255, 255, 255});
    CHECK(classicPalette[7] == Rgb{192, 192, 192} && classicPalette[8] == Rgb{160, 160, 160});
    CHECK(classicPalette[6] == Rgb{215, 155, 45} && classicPalette[11] == Rgb{18, 254, 207});

    int frames = 0, surfaces = 0;
    for (const auto& shot : replayViews(diagnosticProfile.camera, FPP_FIXTURES)) {
        const auto f = renderShot(shot, reference);
        checkFrames(f, {shot.source.key, 1, 1, 120, 45});
        CHECK(renderShot(shot, reference).glyphs == f.glyphs); // a repeated render
        surfaces += int(std::ranges::count_if(
            f.hits.samples(), [](const Hit& h) { return h.kind == HitKind::surface; }));
        ++frames;
    }
    CHECK(frames == 11);
    std::cout << frames << " frames of 5400 cells, " << surfaces << " surfaces, all printable\n";

    // Invalid tones never reach a frame.
    for (Tone bad : {Tone{'\t', 15}, Tone{'\x7f', 15}, Tone{'\x80', 15}, Tone{'#', 16}}) {
        const Tone ramp[]{{' ', 0}, bad};
        rejects<std::invalid_argument>(
            [&] { ToneTable invalid({ramp}, classicFont, classicPalette); });
    }
    rejects<std::invalid_argument>(
        [] { ToneTable invalid({std::span<const Tone>{}}, classicFont, classicPalette); });
    auto flat = classicFont;
    flat.coverage.fill(0);
    rejects<std::invalid_argument>([&] { ToneTable invalid({}, flat, classicPalette); });

    // No information means a blank black cell, whatever the style.
    const Tone solid[]{{'#', 15}};
    const ToneTable dense({solid}, classicFont, classicPalette);
    ShadedFrame shaded({{}, 0, 0, 2, 1});
    shaded.at(0, 0) = {HitKind::unknown, 3, {0, 1, 0}, 1, Tint::neutral};
    shaded.at(1, 0) = {HitKind::surface, 3, {0, 1, 0}, 0, Tint::neutral};
    const auto glyphs = encode(shaded, dense);
    CHECK(glyphs.at(0, 0) == Glyph{} && glyphs.at(1, 0) == Glyph{'#', 15, 0});
    CHECK(encode(shaded, tones()).at(0, 0) == Glyph{});

    for (Glyph bad : {Glyph{31, 7, 0}, Glyph{127, 7, 0}, Glyph{'#', 16, 0}, Glyph{'#', 7, 8}}) {
        auto copy = glyphs;
        copy.at(1, 0) = bad;
        CHECK(presentable(glyphs, glyphs.info()) && !presentable(copy, copy.info()));
    }
}

// Columns or rows of the pillar face in the corridor.
int span(const HitBuffer& hits, bool across) {
    int low = 1 << 30, high = -1;
    for (int row = 0; row < hits.info().rows; ++row)
        for (int col = 0; col < hits.info().cols; ++col) {
            const auto& h = hits.at(col, row);
            if (h.kind == HitKind::surface && h.part == Part::wall && h.cell == pillar) {
                low = std::min(low, across ? col : row);
                high = std::max(high, across ? col : row);
            }
        }
    return high - low + 1;
}

void sizes() {
    for (const auto& shot : replayViews(diagnosticProfile.camera, FPP_FIXTURES))
        checkFrames(renderShot(shot, second, {1, 2}), {shot.source.key, 1, 2, 108, 43});
    const auto shot = shots(diagnosticProfile.camera)[0];
    checkFrames(renderShot(shot, wide, {1, 3}), {{}, 1, 3, 130, 45});
    std::cout << "11 frames of 4644 cells at 108 x 43, 5850 cells at 130 x 45\n";

    // Same horizontal field and square pixels: a ray step per pixel is equal
    // in both directions for every size, so the cell proportion is kept.
    const RenderScene scene(shot.source, diagnosticProfile.geometry);
    for (Viewport v : {reference, second, wide, Viewport{120, 45, 16, 24}}) {
        const View view(scene, shot.camera, v);
        const int c = v.cols / 2, r = v.rows / 2;
        const auto d = view.ray(c, r).direction;
        const auto across = view.ray(c + 1, r).direction, down = view.ray(c, r + 1).direction;
        near((across.x - d.x) / v.cellWidth, -(down.z - d.z) / v.cellHeight);
        near(view.ray(v.cols - 1, r).direction.x,
             (v.cols - 1.) / v.cols * std::tan(42.5 * std::numbers::pi / 180));
    }

    // The pillar shrinks with the column count in both directions.
    const auto a = renderShot(shot, reference), b = renderShot(shot, second);
    const int w1 = span(a.hits, true), h1 = span(a.hits, false);
    const int w2 = span(b.hits, true), h2 = span(b.hits, false);
    CHECK(w1 == 26 && h1 == 25);
    CHECK(std::abs(w2 - w1 * 108. / 120) <= 1 && std::abs(h2 - h1 * 108. / 120) <= 1);
    std::cout << "pillar " << w1 << " x " << h1 << " cells at 120 x 45, " << w2 << " x " << h2
              << " at 108 x 43\n";
}

void wedgeTest() {
    // The ramp brightens step by step and each colour band densifies.
    double last = -1;
    for (std::size_t i = 0; i < std::size(diagnosticRamp); ++i) {
        const auto t = diagnosticRamp[i];
        const double b = brightness(t, classicFont, classicPalette);
        CHECK(b > last);
        if (i > 0 && t.fg == diagnosticRamp[i - 1].fg)
            CHECK(classicFont.coverage[t.glyph - 32] >
                  classicFont.coverage[diagnosticRamp[i - 1].glyph - 32]);
        last = b;
    }
    CHECK(brightness(diagnosticRamp[0], classicFont, classicPalette) == 0 && last == 1);

    // 256 levels, non-decreasing, every tone in use.
    std::vector<Glyph> used;
    last = -1;
    for (int level = 0; level < 256; ++level) {
        const auto g = tones()(level / 255.);
        CHECK(tone(g) >= last);
        last = tone(g);
        if (std::ranges::find(used, g) == used.end()) used.push_back(g);
    }
    CHECK(used.size() == std::size(diagnosticRamp));
    CHECK(tones()(-1) == Glyph{} && tones()(std::numeric_limits<double>::quiet_NaN()) == Glyph{});
    CHECK(tones()(2) == (Glyph{'M', 15, 0}));

    for (Viewport v : {reference, second}) {
        const FrameInfo info{{}, 1, 1, v.cols, v.rows};
        const auto glyphs = encode(wedge(info), tones());
        CHECK(presentable(glyphs, info));
        double previous = -1;
        int steps = 0;
        for (int col = 0; col < v.cols; ++col) {
            double mean = 0;
            for (int row = 0; row < v.rows; ++row) {
                CHECK(glyphs.at(col, row) == glyphs.at(col, 0));
                mean += tone(glyphs.at(col, row)) / v.rows;
            }
            CHECK(mean >= previous);
            steps += mean > previous;
            previous = mean;
        }
        CHECK(glyphs.at(0, 0) == Glyph{} && glyphs.at(v.cols - 1, 0) == (Glyph{'M', 15, 0}));
        std::cout << "wedge " << v.cols << " x " << v.rows << ": " << steps
                  << " increasing columns, none darker\n";
    }
}

void revisions() {
    auto source = corridor();
    source.key = {3, {10, 9, 8}, 4, 5};
    const RenderScene scene(source, diagnosticProfile.geometry);
    const View view(scene, diagnosticProfile.camera, reference, {1, 1});
    const auto frame = render(scene, view, diagnosticProfile.shading, tones()).glyphs;
    const FrameInfo current{source.key, 1, 1, 120, 45};
    CHECK(presentable(frame, current));

    std::vector<FrameInfo> stale(8, current);
    ++stale[0].viewRev;
    ++stale[1].layoutRev;
    ++stale[2].key.mapEpoch;
    ++stale[3].key.region.z;
    ++stale[4].key.playerId;
    ++stale[5].key.captureSeq;
    stale[6].cols = 108;
    stale[7].rows = 43;
    for (const auto& info : stale) CHECK(!presentable(frame, info));

    // After a turn the old frame no longer fits, the new one does.
    Camera turned = diagnosticProfile.camera;
    turned.yaw = 15;
    const View next(scene, turned, reference, {2, 1});
    const auto fresh = render(scene, next, diagnosticProfile.shading, tones()).glyphs;
    CHECK(!presentable(frame, next.info()) && presentable(fresh, next.info()));
    CHECK(fresh != frame);

    // A view of another capture cannot be traced in this scene.
    auto later = source;
    ++later.key.captureSeq;
    const RenderScene other(later, diagnosticProfile.geometry);
    rejects<std::invalid_argument>([&] { traceFrame(other, view); });
    std::cout << "8 mismatched headers and a view of another capture rejected\n";
}

std::string bmp(int width, int height, const std::vector<std::uint8_t>& lit, bool topDown) {
    const int stride = (width * 3 + 3) / 4 * 4;
    std::string out(54 + std::size_t(stride) * height, '\0');
    auto put = [&](std::size_t at, std::uint32_t v, int size) {
        for (int i = 0; i < size; ++i) out[at + i] = char(v >> (8 * i) & 255);
    };
    out[0] = 'B';
    out[1] = 'M';
    put(2, std::uint32_t(out.size()), 4);
    put(10, 54, 4);
    put(14, 40, 4);
    put(18, std::uint32_t(width), 4);
    put(22, std::uint32_t(topDown ? -height : height), 4);
    put(26, 1, 2);
    put(28, 24, 2);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const std::size_t at =
                54 + std::size_t(stride) * (topDown ? y : height - 1 - y) + 3 * x;
            const bool on = lit[std::size_t(y) * width + x];
            out[at] = char(255);
            out[at + 1] = char(on ? 255 : 0);
            out[at + 2] = char(255);
        }
    return out;
}

// Each lit pixel in the glyph colour, the rest in the background colour.
void checkImage(const replay::Image& image, const GlyphFrame& frame, const replay::Atlas& atlas) {
    const int cw = classicFont.cellWidth, ch = classicFont.cellHeight;
    CHECK(image.width == frame.info().cols * cw && image.height == frame.info().rows * ch);
    for (int row = 0; row < frame.info().rows; ++row)
        for (int col = 0; col < frame.info().cols; ++col) {
            const auto g = frame.at(col, row);
            int fg = 0;
            for (int y = 0; y < ch; ++y)
                for (int x = 0; x < cw; ++x) {
                    const auto p =
                        image.pixels[std::size_t(row * ch + y) * image.width + col * cw + x];
                    const bool on = atlas.lit[std::size_t(ch * (g.code / 16) + y) * atlas.width +
                                              cw * (g.code % 16) + x];
                    CHECK(p == classicPalette[on ? g.fg : g.bg]);
                    fg += on;
                }
            CHECK(fg == classicFont.coverage[g.code - 32]);
        }
}

void atlasTest() {
    // A synthetic atlas with the Classic coverage, without any file from the game.
    std::vector<std::uint8_t> lit(128 * 192);
    for (int code = 32; code <= 126; ++code)
        for (int i = 0; i < classicFont.coverage[code - 32]; ++i)
            lit[std::size_t(12 * (code / 16) + i / 8) * 128 + 8 * (code % 16) + i % 8] = 1;
    const auto bottomUp = replay::parseAtlas(bmp(128, 192, lit, false));
    CHECK(replay::parseAtlas(bmp(128, 192, lit, true)).lit == lit && bottomUp.lit == lit);
    replay::checkAtlas(bottomUp, classicFont);

    auto shifted = lit;
    shifted[12 * 2 * 128 + 8 * 3] ^= 1; // one pixel of '#'
    rejects<std::runtime_error>([&] {
        replay::checkAtlas(replay::parseAtlas(bmp(128, 192, shifted, false)), classicFont);
    });
    rejects<std::runtime_error>([&] {
        replay::checkAtlas(
            replay::parseAtlas(bmp(120, 192, std::vector<std::uint8_t>(120 * 192), false)),
            classicFont);
    });
    const auto good = bmp(128, 192, lit, false);
    for (auto mutate : {+[](std::string& b) { b[0] = 'X'; }, +[](std::string& b) { b[28] = 32; },
                        +[](std::string& b) { b[30] = 1; }, +[](std::string& b) { b.resize(1000); },
                        +[](std::string& b) { b[60] = 7; }}) {
        auto bad = good;
        mutate(bad);
        rejects<std::runtime_error>([&] { replay::parseAtlas(bad); });
    }

    GlyphFrame frame({{}, 0, 0, 3, 2});
    frame.at(0, 0) = {'M', 15, 0};
    frame.at(1, 0) = {'.', 8, 0};
    frame.at(2, 0) = {'W', 7, 0};
    frame.at(0, 1) = {'#', 11, 1};
    CHECK(replay::text(frame) == "M.W\n#  \n");
    CHECK(replay::colors(frame) == "fg\nf87\nb00\nbg\n000\n100\n");
    checkImage(replay::glyphImage(frame, bottomUp, classicFont, classicPalette), frame, bottomUp);
    const auto tone = replay::toneImage(frame, 2, 3, classicFont, classicPalette);
    CHECK(tone.width == 6 && tone.height == 6);
    CHECK(tone.pixels[0] == (Rgb{255, 255, 255}) && tone.pixels[5] == (Rgb{162, 162, 162}));
    CHECK(tone.pixels[2] == (Rgb{21, 21, 21}) && tone.pixels[35] == (Rgb{0, 0, 0}));
    CHECK(replay::ppm(tone).starts_with("P6\n6 6\n255\n") && replay::ppm(tone).size() == 11 + 108);
    std::cout << "synthetic atlas, text, colours and both images checked\n";
}

int font(const std::filesystem::path& path) {
    if (!std::filesystem::exists(path)) {
        std::cout << "skipped, no atlas at " << path << '\n';
        return 77;
    }
    const auto atlas = replay::parseAtlas(replay::readFile(path));
    replay::checkAtlas(atlas, classicFont); // the coverage table matches the game font
    const FrameInfo info{{}, 1, 1, 120, 45};
    checkImage(replay::glyphImage(encode(wedge(info), tones()), atlas, classicFont, classicPalette),
               encode(wedge(info), tones()), atlas);
    const auto f = renderShot(shots(diagnosticProfile.camera)[0], second);
    checkImage(replay::glyphImage(f.glyphs, atlas, classicFont, classicPalette), f.glyphs, atlas);
    std::cout << "95 coverages and every glyph pixel match " << path.filename() << '\n';
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    CHECK(argc >= 2);
    const std::string group = argv[1];
    if (group == "buffers")
        buffers();
    else if (group == "cells")
        cells();
    else if (group == "sizes")
        sizes();
    else if (group == "wedge")
        wedgeTest();
    else if (group == "revisions")
        revisions();
    else if (group == "atlas")
        atlasTest();
    else if (group == "font" && argc == 3)
        return font(argv[2]);
    else
        return 2;
}
