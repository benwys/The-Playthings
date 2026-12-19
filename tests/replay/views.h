#pragma once

#include "core/scene/io.h"
#include "core/shading/shading.h"
#include "tests/shots.h"

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace fpp::test {

inline VisibleScene loadScene(const std::filesystem::path& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    return readScene(in);
}

// Eight synthetic views, then three filtered game samples. Each view has
// its own capture number, as consecutive captures in the plugin would.
inline std::vector<Shot> replayViews(Camera camera, const std::filesystem::path& fixtures) {
    std::vector<Shot> views;
    for (auto& shot : shots(camera)) views.push_back(std::move(shot));
    Camera west = camera;
    west.yaw = 270;
    views.push_back({"live-closed", loadScene(fixtures / "closed.scene"), west});
    // The second capture was taken a step west. FPP1 strips absolute origins.
    // Keep the relative offset so the eye and the grain stay in the same place.
    // The cabinet behind the open door remains unknown.
    auto open = loadScene(fixtures / "open.scene");
    ++open.player.x;
    --open.origin.x;
    views.push_back({"live-open", std::move(open), west});
    // Towards the south-west. Ground below the player's level, slopes and walls.
    Camera hills = camera;
    hills.yaw = 225;
    hills.pitch = -10;
    views.push_back({"live-hills", loadScene(fixtures / "hills.scene"), hills});
    for (std::size_t i = 0; i < views.size(); ++i) views[i].source.key.captureSeq = i + 1;
    return views;
}

// Test wedge for the ASCII stage. Luminance rises from 0 at the left edge to 1 at the
// right, all rows alike.
inline ShadedFrame wedge(const FrameInfo& info) {
    ShadedFrame frame(info);
    for (int row = 0; row < info.rows; ++row)
        for (int col = 0; col < info.cols; ++col) {
            const double luminance = info.cols > 1 ? double(col) / (info.cols - 1) : 1;
            frame.at(col, row) = {HitKind::surface, 0, {}, luminance, Tint::neutral};
        }
    return frame;
}

} // namespace fpp::test
