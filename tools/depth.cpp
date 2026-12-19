#include "core/profile.h"
#include "core/trace/trace.h"
#include "tests/parameters.h"
#include "tests/shots.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

using namespace fpp;
using test::number;
namespace fs = std::filesystem;

namespace {

void overrideParameter(VisualProfile& profile, std::string_view arg) {
    if (!test::setParameter(profile, arg))
        throw std::invalid_argument("unknown parameter: " + std::string(arg));
}

// Metrics refer to the fixtures in tests/scenes.h, in cells before PGM enlargement.
struct Measures {
    int surfaces{}, below{}, lowerFloor{}, rim{}, frame{}, through{};
    int left{}, right{}, top{}, bottom{}, samples{};
    int firstRow = -1, lastRow = -1;

    void record(const VisibleScene& source, const Hit& hit, int x, int y) {
        ++surfaces;
        const bool lower = hit.cell.z < source.player.z;
        const bool edge = hit.part == Part::slab && hit.normal.z == 0;
        const bool beyond = !source.doors.empty() && hit.cell.y < source.doors.front().cell.y;
        const bool target =
            hit.part == Part::door || (hit.part == Part::wall && hit.cell == test::pillar);
        if (lower) {
            ++below;
            if (hit.part == Part::slab && hit.normal.z == 1) ++lowerFloor;
        }
        if (edge) ++rim;
        if (hit.part == Part::frame) ++frame;
        if (beyond) ++through;
        // Full subject including the frame, or the cut sides and interior of the opening.
        if (target || hit.part == Part::frame || beyond || edge || lower) {
            if (firstRow == -1) firstRow = y;
            lastRow = y;
        }
        // The pillar in the corridor or the closed leaf in the doorway.
        if (target) {
            if (!samples) {
                left = right = x;
                top = bottom = y;
            }
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
            ++samples;
        }
    }
};

void render(const fs::path& dir, std::ostream& log, const test::Shot& shot,
            const GeometryProfile& g, bool classic) {
    const RenderScene scene(shot.source, g);
    const View view(scene, shot.camera);
    const auto [cols, rows, px, py] = view.viewport();
    const auto eye = view.eye();
    const auto pose = view.camera();
    std::ofstream file(dir / (std::string(shot.name) + ".pgm"), std::ios::binary);
    // 2 x 3 pixels per 8 x 12 Classic cell, no font or shading applied.
    file << "P5\n" << cols * 2 << ' ' << rows * 3 << "\n255\n";
    Measures m;
    for (int y = 0; y < rows; ++y) {
        std::string line;
        for (int x = 0; x < cols; ++x) {
            const Hit hit = trace(scene, view.ray(x, y));
            int grey = 0;
            if (hit.kind == HitKind::surface) {
                grey = std::clamp(int(std::lround(255 / (1 + hit.viewDepth / 2))), 1, 255);
                m.record(shot.source, hit, x, y);
            }
            line.append(2, static_cast<char>(grey));
        }
        for (int i = 0; i < 3; ++i) file.write(line.data(), line.size());
    }
    file.close();
    if (!file) throw std::runtime_error("cannot write depth image");
    log << shot.name << ',' << cols << ',' << rows << ',' << px << ',' << py << ',' << eye.x << ','
        << eye.y << ',' << eye.z << ',' << pose.yaw << ',' << pose.pitch << ','
        << pose.horizontalFov << ',' << pose.eyeHeight << ',' << g.levelHeight << ',' << g.slab
        << ',' << g.doorThickness << ',' << g.frame << ',' << m.surfaces << ',' << m.below;
    if (classic)
        log << ',' << g.frameDepth << ',' << (m.samples ? m.right - m.left + 1 : 0) << ','
            << (m.samples ? m.bottom - m.top + 1 : 0) << ',' << m.samples << ',' << m.frame << ','
            << m.through << ',' << m.rim << ',' << m.lowerFloor << ',' << m.firstRow << ','
            << (m.lastRow == -1 ? -1 : rows - 1 - m.lastRow);
    log << '\n';
}

} // namespace

int main(int argc, char** argv) try {
    const bool classic = argc > 2 && std::string_view(argv[2]) == "--classic";
    if (argc < 2 || (!classic && argc > 6)) {
        std::cerr << "usage: fpp_depth DIR [horizontalFov [eyeHeight [levelHeight [yaw]]]]\n"
                     "       fpp_depth DIR --classic [name=value ...]\n";
        return 2;
    }
    VisualProfile profile{};
    if (classic) {
        profile = classicProfile;
        for (int i = 3; i < argc; ++i) overrideParameter(profile, argv[i]);
    } else {
        // Preserve the four reference images and camera.csv byte for byte.
        if (argc > 2) profile.camera.horizontalFov = number(argv[2]);
        if (argc > 3) profile.camera.eyeHeight = number(argv[3]);
        if (argc > 4) profile.geometry.levelHeight = number(argv[4]);
        if (argc > 5) profile.camera.yaw = number(argv[5]);
    }
    const fs::path dir(argv[1]);
    fs::create_directories(dir);
    std::ofstream log(dir / "camera.csv");
    log << "scene,cols,rows,px,py,eyeX,eyeY,eyeZ,yaw,pitch,hFov,eyeHeight,H,slab,doorThickness,"
           "frame,hits,below";
    if (classic)
        log << ",frameDepth,targetWidth,targetHeight,targetHits,frameHits,through,rim,lowerFloor,"
               "topMargin,bottomMargin";
    log << '\n' << std::setprecision(16);
    const auto shots = test::shots(profile.camera);
    for (std::size_t i = 0; i < (classic ? shots.size() : 4); ++i)
        render(dir, log, shots[i], profile.geometry, classic);
    log.close();
    if (!log) throw std::runtime_error("cannot write camera parameters");
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
