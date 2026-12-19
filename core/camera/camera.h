#pragma once

#include "core/frame/frame.h"
#include "core/geometry/geometry.h"

namespace fpp {

struct Ray {
    Vec3 eye, direction; // world units, direction deliberately unnormalised
};

struct Viewport {
    int cols = 120, rows = 45;
    int cellWidth = 8, cellHeight = 12;
};

struct Camera {
    double yaw = 0, pitch = 0, horizontalFov = 85; // degrees clockwise from north, up positive
    double eyeHeight = 0.62; // fraction of level height above the standing surface
};

class View {
  public:
    explicit View(const RenderScene& scene, Camera camera = {}, Viewport viewport = {},
                  Revisions revisions = {});
    Ray ray(int column, int row) const;
    Vec3 eye() const { return eye_; }
    Camera camera() const { return camera_; }
    Viewport viewport() const { return viewport_; }
    const FrameInfo& info() const { return info_; } // the scene key, both revisions and size

  private:
    FrameInfo info_;
    Camera camera_;
    Viewport viewport_;
    Vec3 eye_, forward_, right_, up_;
    double halfWidth_, halfHeight_;
};

} // namespace fpp
