#pragma once

#include "scenes.h"
#include "core/camera/camera.h"

#include <array>
#include <utility>

namespace fpp::test {

struct Shot {
    const char* name;
    VisibleScene source;
    Camera camera;
};

// The first four poses face north. Move west for the oblique views, keeping the terrain.
inline std::array<Shot, 8> shots(Camera camera) {
    auto side = [camera](const char* name, VisibleScene scene, int x, double yaw, double pitch) {
        scene.player.x = x;
        Camera pose = camera;
        pose.yaw = yaw;
        pose.pitch = pitch;
        return Shot{name, std::move(scene), pose};
    };
    Camera down = camera;
    down.pitch = -45;
    return {
        Shot{"corridor", corridor(), camera},         Shot{"closed", doorway(true), camera},
        Shot{"open", doorway(false), camera},         Shot{"opening", opening(), down},
        side("corridor-side", corridor(), 1, 33, -4), side("closed-side", doorway(true), 2, 27, -4),
        side("open-side", doorway(false), 2, 27, -4), side("opening-side", opening(), 2, 34, -37),
    };
}

} // namespace fpp::test
