#include "check.h"
#include "core/control/control.h"
#include "core/profile.h"
#include "core/render/render.h"
#include "core/scene/io.h"
#include "tests/replay/output.h"

#include <cmath>
#include <iostream>
#include <numbers>
#include <sstream>
#include <string_view>
#include <utility>

using namespace fpp;

namespace {

constexpr int dx[]{0, 1, 1, 1, 0, -1, -1, -1}, dy[]{-1, -1, 0, 1, 1, 1, 0, -1};

// Forward follows the nearest of the eight steps to the camera direction of View,
// F = (sin a, -cos a) with X to the east and Y to the south. Left, back and the
// diagonals keep their angle to forward.
void steps() {
    CHECK(relative(Step::n, 90) == Step::e && relative(Step::w, 90) == Step::n);
    CHECK(relative(Step::ne, 90) == Step::se && relative(Step::s, 180) == Step::n);
    CHECK(relative(Step::nw, 270) == Step::sw && relative(Step::e, 0) == Step::e);
    CHECK(sector(15) == 0 && sector(30) == 1 && sector(60) == 1 && sector(75) == 2);
    CHECK(sector(345) == 0 && sector(330) == 7 && sector(-15) == 0 && sector(720) == 0);
    for (int yaw = 0; yaw < 360; yaw += yawStep) {
        const double a = yaw * std::numbers::pi / 180;
        int best = -1;
        double most = -2;
        for (int d = 0; d < 8; ++d) {
            const double dot =
                (dx[d] * std::sin(a) - dy[d] * std::cos(a)) / std::hypot(dx[d], dy[d]);
            if (dot > most + 1e-9) most = dot, best = d;
        }
        CHECK(int(relative(Step::n, yaw)) == best);
        for (int input = 0; input < 8; ++input) {
            const int out = int(relative(Step(input), yaw));
            CHECK(out == (input + best) % 8);
        }
    }
    std::cout << "24 headings, 8 steps each, forward nearest to the camera direction\n";
}

void turns() {
    Pose pose;
    for (int i = 0; i < 24; ++i) pose = turn(pose, Look::right);
    CHECK(pose == Pose{});
    for (int i = 0; i < 6; ++i) pose = turn(pose, Look::left);
    CHECK(pose == (Pose{270, 0}));
    for (int i = 0; i < 20; ++i) pose = turn(pose, Look::up);
    CHECK(pose.pitch == pitchLimit);
    for (int i = 0; i < 40; ++i) pose = turn(pose, Look::down);
    CHECK(pose.pitch == -pitchLimit);
    CHECK(normalized({-15, 90}) == (Pose{345, 75}) && normalized({735, -80}) == (Pose{15, -75}));
    // The hundred turns of the game test end in the starting pose without clamping.
    pose = {};
    const std::pair<Look, int> sequence[]{{Look::right, 24}, {Look::left, 24}, {Look::up, 13},
                                          {Look::down, 13},  {Look::down, 13}, {Look::up, 13}};
    int count = 0;
    for (const auto& [look, n] : sequence)
        for (int i = 0; i < n; ++i, ++count) {
            pose = turn(pose, look);
            CHECK(std::abs(pose.pitch) < pitchLimit);
        }
    CHECK(count == 100 && pose == (Pose{0, 0}));
    std::cout << "yaw in steps of 15 degrees, pitch clamped at 75\n";
}

void decisions() {
    const Situation idle{.engaged = true, .input = true};
    KeySet look{.looks = 1, .look = Look::left};
    CHECK(decide(look, idle) == Decision::turn);
    CHECK(decide(look, {.engaged = true, .input = false}) == Decision::turn);
    CHECK(decide(look, {}) == Decision::pass);
    look.others = 1; // another binding of the same physical key
    CHECK(decide(look, idle) == Decision::pass);
    CHECK(decide({.looks = 2}, idle) == Decision::pass);

    // Up gives A_MOVE_N together with cursor and scrolling aliases.
    const KeySet up{.steps = 1, .step = Step::n, .others = 3};
    CHECK(decide(up, idle) == Decision::steer);
    CHECK(decide(up, {.engaged = true, .input = false}) == Decision::hold);
    CHECK(decide(up, {.engaged = true, .input = true, .macro = true}) == Decision::pass);
    CHECK(decide(up, {}) == Decision::pass);
    CHECK(decide(up, {.latched = true}) == Decision::hold);
    CHECK(decide({.steps = 1, .otherMoves = 1}, idle) == Decision::pass);
    CHECK(decide({.steps = 2}, idle) == Decision::pass);
    CHECK(decide({.otherMoves = 1}, idle) == Decision::pass);
    CHECK(decide({.others = 5}, idle) == Decision::pass);
    CHECK(decide({}, idle) == Decision::pass);
    std::cout << "camera keys only alone, one planar step only while engaged\n";
}

void label() {
    CHECK(heading({90, -30}, 135) == " E  090 -30 z135 ");
    CHECK(heading({45, 0}, 7) == " NE 045 +00 z7 ");
    CHECK(heading({345, 5}, 134) == " N  345 +05 z134 ");
    GlyphFrame frame({{}, 1, 1, 108, 43});
    const auto blank = frame;
    stampHeading(frame, {}, 135);
    stampHeading(frame, {360, 0}, 135);
    CHECK(frame == blank);
    stampHeading(frame, {90, -30}, 135);
    const std::string_view text = " E  090 -30 z135 ";
    for (int col = 0; col < 108; ++col)
        for (int row = 0; row < 43; ++row) {
            const auto g = frame.at(col, row);
            if (row == 0 && col < int(text.size()))
                CHECK(g.code == std::uint8_t(text[std::size_t(col)]) && g.bg == 0 &&
                      g.fg == (col == 1 ? 15 : 7));
            else
                CHECK(g == Glyph{});
        }
    GlyphFrame narrow({{}, 1, 1, 5, 2}); // " S  1" of " S  180 +00 z135 "
    stampHeading(narrow, {180, 0}, 135);
    CHECK(narrow.at(1, 0).code == 'S' && narrow.at(4, 0).code == '1' && narrow.at(0, 1) == Glyph{});
    std::cout << "heading label only away from north and level\n";
}

// The world turned around the eye by quarter turns, so that the cell to the east of the
// adventurer lies to the north. A camera at yaw 90 must see the same surfaces there.
VisibleScene quarter(const VisibleScene& source, int turns) {
    auto scene = source;
    for (int t = 0; t < turns; ++t) {
        const auto [w, h, d] = scene.extent();
        VisibleScene next({h, w, d});
        next.key = scene.key;
        next.origin = scene.origin;
        const auto move = [&](Coord p) { return Coord{p.y, w - 1 - p.x, p.z}; };
        next.player = move(scene.player);
        for (int z = 0; z < d; ++z)
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) next.at(move({x, y, z})) = scene.at({x, y, z});
        for (auto door : scene.doors) {
            door.cell = move(door.cell);
            door.axis = door.axis == DoorAxis::x ? DoorAxis::y : DoorAxis::x;
            next.doors.push_back(door);
        }
        scene = std::move(next);
    }
    return scene;
}

void rotation(const std::string& fixtures) {
    for (const char* name : {"closed", "open", "hills"}) {
        std::istringstream text(replay::readFile(fixtures + "/" + name + ".scene"));
        const auto source = readScene(text);
        for (int turns = 1; turns < 4; ++turns) {
            const RenderScene turned(source, classicProfile.geometry);
            const RenderScene north(quarter(source, turns), classicProfile.geometry);
            for (int pitch : {0, -45}) {
                auto camera = classicProfile.camera;
                camera.pitch = pitch;
                const Viewport size{108, 43};
                camera.yaw = 90 * turns;
                const auto a = traceFrame(turned, View(turned, camera, size));
                camera.yaw = 0;
                const auto b = traceFrame(north, View(north, camera, size));
                int same = 0, cells = 0;
                for (int row = 0; row < size.rows; ++row)
                    for (int col = 0; col < size.cols; ++col) {
                        ++cells;
                        auto p = a.at(col, row), q = b.at(col, row);
                        if (p.kind != q.kind) continue;
                        if (p.kind == HitKind::unknown) {
                            ++same;
                            continue;
                        }
                        Coord cell = p.cell;
                        for (int t = 0; t < turns; ++t) cell = {cell.y, 48 - cell.x, cell.z};
                        same += cell == q.cell && std::abs(p.viewDepth - q.viewDepth) < 1e-6;
                    }
                // Rays through exact corners may choose either neighbour.
                std::cout << name << " yaw=" << 90 * turns << " pitch=" << pitch << " same=" << same
                          << '/' << cells << '\n';
                CHECK(same >= cells - cells / 1000);
            }
        }
    }
}

} // namespace

int main(int argc, char** argv) try {
    CHECK(argc >= 2);
    const std::string_view group = argv[1];
    if (group == "control_steps")
        steps();
    else if (group == "control_turns")
        turns();
    else if (group == "control_decisions")
        decisions();
    else if (group == "control_heading")
        label();
    else if (group == "control_rotation" && argc == 3)
        rotation(argv[2]);
    else
        return 2;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
