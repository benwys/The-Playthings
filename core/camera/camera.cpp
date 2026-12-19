#include "camera.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace fpp {

View::View(const RenderScene& scene, Camera camera, Viewport viewport, Revisions revisions)
    : info_{scene.key, revisions.view, revisions.layout, viewport.cols, viewport.rows},
      camera_(camera), viewport_(viewport) {
    const auto [w, h, px, py] = viewport;
    if (w <= 0 || h <= 0 || px <= 0 || py <= 0 || !std::isfinite(camera.yaw) ||
        !std::isfinite(camera.pitch) || !(camera.horizontalFov > 0 && camera.horizontalFov < 180))
        throw std::invalid_argument("invalid projection");
    camera_.yaw = std::fmod(camera.yaw, 360.);
    if (camera_.yaw < 0) camera_.yaw += 360;
    camera_.pitch = std::clamp(camera.pitch, -75., 75.);

    const Coord p = scene.player;
    const auto [x, y, z] = p;
    const auto shapes = scene.boxes(p);
    if (shapes.empty() || shapes.front().part != Part::slab ||
        !(camera.eyeHeight > 0 && camera.eyeHeight + scene.geometry.slab < 1))
        throw std::invalid_argument("no safe standing surface");
    const double feet = shapes.front().high.z, eyes = feet + camera.eyeHeight;
    for (const auto& box : shapes.subspan(1)) {
        if (x + .5 >= box.low.x && x + .5 <= box.high.x && y + .5 >= box.low.y &&
            y + .5 <= box.high.y && feet < box.high.z && eyes >= box.low.z)
            throw std::invalid_argument("obstructed camera");
    }
    eye_ = {x + .5, y + .5, eyes * scene.geometry.levelHeight};

    constexpr double rad = std::numbers::pi / 180.;
    const double yaw = camera_.yaw * rad, pitch = camera_.pitch * rad;
    const double sa = std::sin(yaw), ca = std::cos(yaw), sp = std::sin(pitch), cp = std::cos(pitch);
    forward_ = {sa * cp, -ca * cp, sp};
    right_ = {ca, sa, 0};
    up_ = {-sa * sp, ca * sp, cp};
    const double aspect = (double(w) * px) / (double(h) * py);
    halfWidth_ = std::tan(camera.horizontalFov * rad / 2);
    halfHeight_ = halfWidth_ / aspect;
}

Ray View::ray(int column, int row) const {
    if (column < 0 || row < 0 || column >= viewport_.cols || row >= viewport_.rows)
        throw std::out_of_range("outside view");
    const double u = (2 * (column + 0.5) / viewport_.cols - 1) * halfWidth_;
    const double v = (1 - 2 * (row + 0.5) / viewport_.rows) * halfHeight_;
    return {eye_, forward_ + right_ * u + up_ * v};
}

} // namespace fpp
