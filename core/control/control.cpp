#include "control.h"

#include <algorithm>
#include <cstdio>

namespace fpp {

Pose normalized(Pose pose) {
    pose.yaw = ((pose.yaw % 360) + 360) % 360;
    pose.pitch = std::clamp(pose.pitch, -pitchLimit, pitchLimit);
    return pose;
}

Pose turn(Pose pose, Look look) {
    switch (look) {
    case Look::left:
        pose.yaw -= yawStep;
        break;
    case Look::right:
        pose.yaw += yawStep;
        break;
    case Look::up:
        pose.pitch += pitchStep;
        break;
    case Look::down:
        pose.pitch -= pitchStep;
        break;
    }
    return normalized(pose);
}

int sector(int yaw) {
    const int y = normalized({yaw, 0}).yaw;
    return (2 * y + 45) / 90 % 8;
}

Step relative(Step input, int yaw) {
    return Step((int(input) + sector(yaw)) % 8);
}

Decision decide(const KeySet& keys, const Situation& situation) {
    if (keys.looks > 0) {
        const bool alone =
            keys.looks == 1 && keys.steps == 0 && keys.otherMoves == 0 && keys.others == 0;
        return alone && situation.engaged ? Decision::turn : Decision::pass;
    }
    if (keys.steps != 1 || keys.otherMoves != 0) return Decision::pass;
    if (!situation.engaged) return situation.latched ? Decision::hold : Decision::pass;
    if (situation.macro) return Decision::pass;
    return situation.input ? Decision::steer : Decision::hold;
}

std::string heading(Pose pose, int level) {
    pose = normalized(pose);
    char text[48];
    std::snprintf(text, sizeof text, " %-2s %03d %+03d z%d ",
                  stepNames[std::size_t(sector(pose.yaw))].data(), pose.yaw, pose.pitch, level);
    return text;
}

void stampHeading(GlyphFrame& frame, Pose pose, int level) {
    pose = normalized(pose);
    if (pose == Pose{}) return;
    const auto text = heading(pose, level);
    const int width = std::min<int>(int(text.size()), frame.info().cols);
    for (int col = 0; col < width; ++col) {
        // The forward direction in white, the angles and level in light grey.
        const bool direction = col >= 1 && col <= 2 && text[col] != ' ';
        frame.at(col, 0) = {std::uint8_t(text[col]), std::uint8_t(direction ? 15 : 7), 0};
    }
}

} // namespace fpp
