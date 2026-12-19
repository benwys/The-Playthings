// Reproduce a frame exported by `fpp capture` from its filtered scene and compare them.
// Usage: fpp_frame fpp.scene fpp.frame [--font ATLAS.bmp OUTPUT.ppm]
#include "core/control/control.h"
#include "core/profile.h"
#include "core/render/render.h"
#include "core/scene/io.h"
#include "tests/replay/export.h"
#include "tests/replay/output.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <map>
#include <sstream>
#include <string>

using namespace fpp;

int main(int argc, char** argv) try {
    if (argc < 3) {
        std::cerr << "usage: fpp_frame SCENE FRAME [--font ATLAS.bmp OUTPUT.ppm] [--levels]\n"
                     "  compare another style: --profile surfaces|etching|firelight|relief [--mono]\n"
                     "  [--size COLSxROWS] [--flat] [--no-contact] [--no-hatch] [--no-smooth]\n"
                     "  time render(): --bench FRAMES [--size COLSxROWS]\n";
        return 2;
    }
    std::istringstream sceneText(replay::readFile(argv[1]));
    auto source = readScene(sceneText);
    const auto exported = replay::readFrame(replay::readFile(argv[2]));
    source.origin = exported.origin;
    source.key = exported.info.key;

    auto i = exported.info;
    std::string_view style;
    bool mono = false, flat = false, contact = true, hatch = true, smooth = true, levels = false;
    int bench = 0;
    const char* font = nullptr;
    const char* output = nullptr;
    for (int k = 3; k < argc; ++k) {
        const std::string_view arg = argv[k];
        if (arg == "--font" && k + 2 < argc) {
            font = argv[++k];
            output = argv[++k];
        } else if (arg == "--profile" && k + 1 < argc) {
            style = argv[++k];
        } else if (arg == "--mono") {
            mono = true;
        } else if (arg == "--flat") {
            flat = true;
        } else if (arg == "--no-contact") {
            contact = false;
        } else if (arg == "--no-hatch") {
            hatch = false;
        } else if (arg == "--no-smooth") {
            smooth = false;
        } else if (arg == "--levels") {
            levels = true;
        } else if (arg == "--bench" && k + 1 < argc) {
            bench = std::stoi(argv[++k]);
            if (bench < 1 || bench > 100000) throw std::invalid_argument("invalid frame count");
        } else if (arg == "--size" && k + 1 < argc) {
            std::istringstream dims(argv[++k]);
            char x;
            if (!(dims >> i.cols >> x >> i.rows) || x != 'x' || !dims.eof() || i.cols <= 0 ||
                i.rows <= 0 || i.cols > 1000 || i.rows > 1000)
                throw std::invalid_argument("invalid frame size");
        } else {
            throw std::invalid_argument("unexpected option: " + std::string(arg));
        }
    }
    const bool compare = !style.empty();
    auto profile = exported.profile == 3 ? surfaceProfile : classicProfile;
    if (compare) {
        profile = classicProfile;
        if (style == "etching")
            profile.shading.mode = Lighting::etching;
        else if (style == "firelight")
            profile.shading.mode = Lighting::firelight;
        else if (style == "surfaces")
            profile = surfaceProfile;
        else if (style != "relief")
            throw std::invalid_argument("unknown profile");
        profile.ascii.accents = !mono;
        if (!contact) profile.shading.contact = 0;
        if (!hatch) profile.ascii.hatching = false;
        if (!smooth) profile.ascii.smoothEdges = false;
        if (flat) profile.shading.texture = 0;
    } else {
        if (mono || flat || !contact || !hatch || !smooth || (i != exported.info && !bench))
            throw std::invalid_argument("provide --profile for a modified replay");
        profile.ascii.accents = exported.accents;
    }
    profile.camera.yaw = exported.pose.yaw;
    profile.camera.pitch = exported.pose.pitch;
    const RenderScene scene(source, profile.geometry);
    const View view(scene, profile.camera,
                    {i.cols, i.rows, classicFont.cellWidth, classicFont.cellHeight},
                    {i.viewRev, i.layoutRev});
    const ToneTable tones(profile.ascii, classicFont, classicPalette);
    if (bench) {
        // The renderer alone, as in the plugin after the capture: geometry, view, stages.
        using Clock = std::chrono::steady_clock;
        std::vector<double> total, trace, shade, encode;
        for (int k = -std::min(100, bench); k < bench; ++k) {
            const auto start = Clock::now();
            const RenderScene geometry(source, profile.geometry);
            const View timed(geometry, profile.camera,
                             {i.cols, i.rows, classicFont.cellWidth, classicFont.cellHeight},
                             {i.viewRev, i.layoutRev});
            StageTimes stages;
            [[maybe_unused]] const auto frames =
                render(geometry, timed, profile.shading, tones, &stages);
            const double ms =
                std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            if (k < 0) continue;
            total.push_back(ms);
            trace.push_back(stages.trace);
            shade.push_back(stages.shade);
            encode.push_back(stages.encode);
        }
        auto pick = [](std::vector<double> v, double q) {
            std::ranges::sort(v);
            const auto rank = std::size_t(std::max(1., std::ceil(q * double(v.size()))));
            return v[std::min(v.size(), rank) - 1];
        };
        std::cout << "bench " << i.cols << 'x' << i.rows << " frames=" << bench;
        for (const auto& [name, v] : {std::pair{"render", &total}, std::pair{"trace", &trace},
                                      std::pair{"shade", &shade}, std::pair{"encode", &encode}})
            std::cout << ' ' << name << '=' << pick(*v, .5) << '/' << pick(*v, .95) << '/'
                      << pick(*v, .99);
        std::cout << '\n';
        return 0;
    }
    auto frames = render(scene, view, profile.shading, tones);
    if (!compare) stampHeading(frames.glyphs, exported.pose, exported.origin.z + source.player.z);
    if (!presentable(frames.glyphs, i)) throw std::runtime_error("offline frame not presentable");

    int differ = 0, blank = 0, colored = 0, repeated = 0, adjacent = 0;
    double tone = 0;
    for (int row = 0; row < i.rows; ++row)
        for (int col = 0; col < i.cols; ++col) {
            const auto g = frames.glyphs.at(col, row);
            if (!compare) differ += g != exported.glyphs[std::size_t(row) * i.cols + col];
            blank += g.code == ' ';
            colored += g.fg != 0 && g.fg != 7 && g.fg != 8 && g.fg != 15;
            tone += brightness({char(g.code), g.fg}, classicFont, classicPalette);
            if (compare && (g.code == ' ') != (frames.hits.at(col, row).kind == HitKind::unknown))
                throw std::runtime_error("visibility mask changed");
            if (g.code == ' ') continue;
            auto pair = [&](Glyph neighbor) {
                adjacent += neighbor.code != ' ';
                repeated += neighbor.code == g.code;
            };
            if (col) pair(frames.glyphs.at(col - 1, row));
            if (row) pair(frames.glyphs.at(col, row - 1));
        }
    if (compare) {
        std::cout << i.cols << 'x' << i.rows << ',' << i.cols * i.rows - blank << ',' << blank
                  << ',' << colored << ',' << repeated << ',' << adjacent << ','
                  << tone / std::max(1, i.cols * i.rows - blank) << '\n';
    } else {
        std::cout << "frame " << i.cols << 'x' << i.rows << " epoch=" << i.key.mapEpoch
                  << " seq=" << i.key.captureSeq << " cells=" << i.cols * i.rows
                  << " blank=" << blank;
        if (exported.pose != Pose{})
            std::cout << " yaw=" << exported.pose.yaw << " pitch=" << exported.pose.pitch;
        std::cout << " differ=" << differ << '\n';
    }
    if (levels) {
        // Surface hits per level relative to the eyes, e.g. -1 for the floor below a hole.
        std::map<int, int> count;
        for (const auto& hit : frames.hits.samples())
            if (hit.kind == HitKind::surface) ++count[hit.cell.z - source.player.z];
        std::cout << "levels";
        for (const auto& [level, n] : count) std::cout << ' ' << level << '=' << n;
        std::cout << '\n';
    }
    if (font) {
        const auto atlas = replay::parseAtlas(replay::readFile(font));
        replay::checkAtlas(atlas, classicFont);
        replay::writeFile(output, replay::ppm(replay::glyphImage(frames.glyphs, atlas, classicFont,
                                                                 classicPalette)));
    }
    return differ == 0 ? 0 : 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
