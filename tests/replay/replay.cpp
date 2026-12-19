#include "core/profile.h"
#include "core/render/render.h"
#include "tests/parameters.h"
#include "tests/replay/output.h"
#include "tests/replay/views.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

using namespace fpp;
namespace fs = std::filesystem;

namespace {

constexpr std::string_view usage =
    "usage: fpp_replay DIR [--font ATLAS.bmp] [--size COLSxROWS]... [--fixtures DIR] "
    "[--time N] [--profile diagnostic|grayscale|surfaces|relief] [ramp=diagnostic] [contrast=N] [edge=N] "
    "[--mono] [light=N] [ambient=N] [texture=N] [fill=N] [below=N] [contact=N] [name=value ...]\n";

bool count(std::string_view text, int& value, int most) {
    auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc{} && end == text.data() + text.size() && value > 0 && value <= most;
}

Viewport parseSize(std::string_view text) {
    Viewport v{0, 0, classicFont.cellWidth, classicFont.cellHeight};
    const auto x = text.find('x');
    if (x == text.npos || !count(text.substr(0, x), v.cols, 1000) ||
        !count(text.substr(x + 1), v.rows, 1000))
        throw std::invalid_argument("invalid size: " + std::string(text));
    return v;
}

// Apply overrides after profile selection, irrespective of argument order.
bool setParameter(VisualProfile& p, std::string_view arg) {
    if (p.version >= 3 && arg == "--mono") {
        p.ascii.accents = false;
        return true;
    }
    if (p.version >= 2 && arg == "ramp=diagnostic") {
        p.ascii.ramp = diagnosticRamp;
        return true;
    }
    struct Field {
        std::string_view name;
        unsigned since;
        double& value;
    };
    const Field fields[]{
        {"halfDepth=", 1, p.shading.halfDepth}, {"contrast=", 2, p.ascii.contrast},
        {"edge=", 2, p.ascii.edgeThreshold},    {"light=", 3, p.shading.light},
        {"ambient=", 3, p.shading.ambient},     {"texture=", 3, p.shading.texture},
        {"fill=", 3, p.shading.fill},           {"below=", 3, p.shading.below},
        {"contact=", 4, p.shading.contact},
    };
    for (const auto& [name, since, value] : fields) {
        if (p.version >= since && arg.starts_with(name)) {
            value = test::number(arg.substr(name.size()));
            return true;
        }
    }
    return test::setParameter(p, arg);
}

// Median and 95th percentile of repeated renders after 100 warm-up frames. Nothing is saved.
void time(const Viewport& viewport, std::string_view name, int repeats, const RenderScene& scene,
          const View& view, const ShadingProfile& shading, const ToneTable& tones) {
    std::vector<double> ms;
    for (int i = -100; i < repeats; ++i) {
        const auto start = std::chrono::steady_clock::now();
        const auto frames = render(scene, view, shading, tones);
        const auto stop = std::chrono::steady_clock::now();
        if (i >= 0) ms.push_back(std::chrono::duration<double, std::milli>(stop - start).count());
    }
    std::ranges::sort(ms);
    std::cout << viewport.cols << 'x' << viewport.rows << ' ' << name << std::fixed
              << std::setprecision(3) << " median " << ms[ms.size() / 2] << " p95 "
              << ms[ms.size() * 95 / 100] << " ms\n";
}

struct Output {
    fs::path dir;
    std::ostream& log;
    const VisualProfile& profile;
    const replay::Atlas* atlas;
};

// The replayer plays the presenter. It accepts only the frame expected for this capture,
// view and layout, then writes every stage.
void save(const Output& out, std::string_view name, const Viewport& viewport,
          const FrameInfo& expected, const HitBuffer* hits, const ShadedFrame& shaded,
          const GlyphFrame& glyphs, const View* view, Coord origin = {}) {
    if (!presentable(glyphs, expected)) throw std::logic_error("frame not presentable");
    const auto& info = glyphs.info();
    const fs::path base = out.dir / std::string(name);
    // Small views keep the cell proportion, 2 x 3 pixels as the depth images.
    const int unit = std::gcd(viewport.cellWidth, viewport.cellHeight);
    const int px = viewport.cellWidth / unit, py = viewport.cellHeight / unit;
    replay::writeFile(base.string() + ".txt", replay::text(glyphs));
    replay::writeFile(base.string() + ".colors", replay::colors(glyphs));
    if (hits)
        replay::writeFile(base.string() + ".depth.pgm",
                          replay::pgm(*hits, px, py, replay::depthGrey));
    replay::writeFile(base.string() + ".light.pgm", replay::pgm(shaded, px, py, replay::lightGrey));
    replay::writeFile(base.string() + ".tone.ppm",
                      replay::ppm(replay::toneImage(glyphs, px, py, classicFont, classicPalette)));
    if (out.atlas)
        replay::writeFile(
            base.string() + ".glyphs.ppm",
            replay::ppm(replay::glyphImage(glyphs, *out.atlas, classicFont, classicPalette)));

    int surfaces = 0, blank = 0;
    double luminance = 0, tone = 0;
    for (const auto& s : shaded.samples()) {
        surfaces += s.kind == HitKind::surface;
        luminance += s.luminance;
    }
    for (const auto& g : glyphs.samples()) {
        blank += g.code == ' ';
        tone += brightness({char(g.code), g.fg}, classicFont, classicPalette);
    }
    const auto cells = glyphs.samples().size();
    const auto& k = info.key;
    auto& log = out.log;
    log << info.cols << 'x' << info.rows << ',' << name << ',' << k.mapEpoch << ',' << k.region.x
        << ',' << k.region.y << ',' << k.region.z << ',' << k.playerId << ',' << k.captureSeq << ','
        << info.viewRev << ',' << info.layoutRev << ',' << info.cols << ',' << info.rows << ','
        << viewport.cellWidth << ',' << viewport.cellHeight << ',' << classicFont.name
        << ",classic," << out.profile.version << ',';
    if (view) {
        const auto e = view->eye();
        const auto c = view->camera();
        const auto& g = out.profile.geometry;
        log << e.x << ',' << e.y << ',' << e.z << ',' << c.yaw << ',' << c.pitch << ','
            << c.horizontalFov << ',' << c.eyeHeight << ',' << g.levelHeight << ',' << g.slab << ','
            << g.doorThickness << ',' << g.frame << ',' << g.frameDepth << ','
            << out.profile.shading.halfDepth;
    } else {
        log << ",,,,,,,,,,,,";
    }
    log << ',' << cells << ',' << surfaces << ',' << blank << ',' << luminance / double(cells)
        << ',' << tone / double(cells);
    if (out.profile.version >= 2)
        log << ',' << (out.profile.ascii.ramp.data() == diagnosticRamp ? "diagnostic" : "classic")
            << ',' << out.profile.ascii.contrast << ',' << out.profile.ascii.edgeThreshold;
    if (out.profile.version >= 3) {
        const auto& s = out.profile.shading;
        log << ',' << s.light << ',' << s.ambient << ',' << s.sun.x << ',' << s.sun.y << ','
            << s.sun.z << ',' << s.texture << ',' << s.fill << ',' << s.below << ','
            << out.profile.ascii.accents << ',' << origin.x << ',' << origin.y << ',' << origin.z;
    }
    if (out.profile.version >= 4)
        log << ',' << out.profile.shading.contact << ',' << out.profile.ascii.hatching << ','
            << out.profile.ascii.smoothEdges;
    log << '\n';
}

} // namespace

int main(int argc, char** argv) try {
    if (argc < 2) {
        std::cerr << usage;
        return 2;
    }
    VisualProfile profile = classicProfile;
    std::vector<Viewport> sizes;
    fs::path fixtures = FPP_FIXTURES;
    std::optional<replay::Atlas> atlas;
    int repeats = 0;
    std::vector<std::string_view> parameters;
    for (int i = 2; i < argc; ++i) {
        const std::string_view arg = argv[i];
        const bool value = i + 1 < argc;
        if (arg == "--font" && value) {
            atlas = replay::parseAtlas(replay::readFile(argv[++i]));
            replay::checkAtlas(*atlas, classicFont);
        } else if (arg == "--size" && value) {
            sizes.push_back(parseSize(argv[++i]));
        } else if (arg == "--fixtures" && value) {
            fixtures = argv[++i];
        } else if (arg == "--time" && value) {
            if (!count(argv[++i], repeats, 100000))
                throw std::invalid_argument("invalid repeat count");
        } else if (arg == "--profile" && value) {
            const std::string_view name = argv[++i];
            if (name == "diagnostic")
                profile = diagnosticProfile;
            else if (name == "grayscale")
                profile = grayscaleProfile;
            else if (name == "surfaces")
                profile = surfaceProfile;
            else if (name == "relief")
                profile = classicProfile;
            else
                throw std::invalid_argument("unknown profile: " + std::string(name));
        } else {
            parameters.push_back(arg);
        }
    }
    for (const auto arg : parameters) {
        if (!setParameter(profile, arg)) {
            std::cerr << "unknown argument: " << arg << '\n' << usage;
            return 2;
        }
    }
    if (sizes.empty()) sizes = {{120, 45, 8, 12}, {108, 43, 8, 12}};

    const ToneTable tones(profile.ascii, classicFont, classicPalette);
    const auto views = test::replayViews(profile.camera, fixtures);
    const fs::path dir(argv[1]);
    fs::create_directories(dir);
    std::ostringstream log;
    log << std::setprecision(16)
        << "size,name,mapEpoch,regionX,regionY,regionZ,playerId,captureSeq,viewRev,layoutRev,"
           "cols,rows,px,py,font,palette,profile,eyeX,eyeY,eyeZ,yaw,pitch,hFov,eyeHeight,H,"
           "slab,doorThickness,frame,frameDepth,halfDepth,cells,surfaces,blank,meanLuminance,"
           "meanTone";
    if (profile.version >= 2) log << ",ramp,contrast,edge";
    if (profile.version >= 3)
        log << ",light,ambient,sunX,sunY,sunZ,texture,fill,below,accents,originX,originY,originZ";
    if (profile.version >= 4) log << ",contact,hatching,smoothEdges";
    log << '\n';
    for (std::size_t s = 0; s < sizes.size(); ++s) {
        const auto& viewport = sizes[s];
        const Revisions revisions{profile.version, s + 1}; // each size is another layout
        const Output out{dir /
                             (std::to_string(viewport.cols) + 'x' + std::to_string(viewport.rows)),
                         log, profile, atlas ? &*atlas : nullptr};
        fs::create_directories(out.dir);
        for (const auto& shot : views) {
            const RenderScene scene(shot.source, profile.geometry);
            const View view(scene, shot.camera, viewport, revisions);
            const auto frames = render(scene, view, profile.shading, tones);
            const FrameInfo expected{shot.source.key, revisions.view, revisions.layout,
                                     viewport.cols, viewport.rows};
            save(out, shot.name, viewport, expected, &frames.hits, frames.shaded, frames.glyphs,
                 &view, scene.origin);
            if (repeats) time(viewport, shot.name, repeats, scene, view, profile.shading, tones);
        }
        const FrameInfo plain{{}, revisions.view, revisions.layout, viewport.cols, viewport.rows};
        const auto shaded = test::wedge(plain);
        save(out, "wedge", viewport, plain, nullptr, shaded, encode(shaded, tones), nullptr);
    }
    replay::writeFile(dir / "frames.csv", log.str());
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
