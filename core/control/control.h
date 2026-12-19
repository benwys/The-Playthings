#pragma once

#include "core/ascii/ascii.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace fpp {

// The eight planar steps clockwise from north. DF numbers them differently.
enum class Step : std::uint8_t { n, ne, e, se, s, sw, w, nw };
inline constexpr std::array<std::string_view, 8> stepNames{"N", "NE", "E", "SE",
                                                           "S", "SW", "W", "NW"};

// Ctrl+Shift with an arrow in the default Classic bindings.
enum class Look : std::uint8_t { left, right, up, down };

// Whole degrees keep 24 turns of 15 degrees exact. Yaw runs clockwise from north in
// [0, 360), pitch is positive upwards within the range accepted by View.
struct Pose {
    int yaw{}, pitch{};
    bool operator==(const Pose&) const = default;
};

inline constexpr int yawStep = 15, pitchStep = 5, pitchLimit = 75;

Pose turn(Pose pose, Look look);
Pose normalized(Pose pose);

// floor((yaw + 22.5) / 45) mod 8. A multiple of 15 degrees never lies on a boundary.
int sector(int yaw);

// The step the game receives for a key that means this step relative to the camera.
Step relative(Step input, int yaw);

// One feed call reduced to the keys the controller distinguishes.
struct KeySet {
    int looks{}; // camera keys
    Look look{};
    int steps{}; // planar steps
    Step step{};
    int otherMoves{}; // vertical, careful and same-square movement
    int others{};     // every other interface key
};

struct Situation {
    bool engaged{}; // FPP was drawn for this actor in the last render and still may be
    bool input{};   // the adventurer takes input, so a step becomes an action
    bool macro{};   // DF records or plays a macro
    bool latched{}; // the last relative step key may still be held after FPP was lost
};

// pass:  forward the set unchanged
// turn:  the camera consumes the set, DF receives nothing
// steer: forward a copy with the step replaced by its relative direction
// hold:  forward a copy without the step key
enum class Decision : std::uint8_t { pass, turn, steer, hold };
Decision decide(const KeySet& keys, const Situation& situation);

// The label in the top left corner of the scene while the camera differs from the
// reference pose (north, level), e.g. " E  090 -30 z135 ". Forward steps go to E.
std::string heading(Pose pose, int level);

// Stamp the label into the frame. The reference pose leaves every cell unchanged.
void stampHeading(GlyphFrame& frame, Pose pose, int level);

} // namespace fpp
