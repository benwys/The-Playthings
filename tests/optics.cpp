#include "check.h"
#include "shots.h"
#include "core/profile.h"
#include "core/scene/io.h"
#include "core/trace/trace.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <numbers>

using namespace fpp;
using namespace fpp::test;

namespace {

constexpr Viewport single{1, 1, 8, 12};
constexpr Vec3 up{0, 0, 1}, down{0, 0, -1}, south{0, 1, 0}, west{-1, 0, 0};

void vectorNear(Vec3 actual, Vec3 expected) {
    near(actual.x, expected.x);
    near(actual.y, expected.y);
    near(actual.z, expected.z);
}

void surface(Hit hit, Part part, double depth, Vec3 normal) {
    CHECK(hit.kind == HitKind::surface && hit.part == part);
    near(hit.viewDepth, depth);
    vectorNear(hit.normal, normal);
}

void projection() {
    RenderScene scene(corridor());
    const View front(scene);
    vectorNear(front.eye(), {3.5, 10.5, 0.0625 + 0.62});
    const double tangent = std::tan(42.5 * std::numbers::pi / 180);
    vectorNear(front.ray(0, 0).direction, {-119. / 120 * tangent, -1, 44. / 45 * tangent * 9 / 16});
    vectorNear(front.ray(119, 44).direction,
               {119. / 120 * tangent, -1, -44. / 45 * tangent * 9 / 16});
    const View square(scene, {}, {3, 3, 7, 7});
    vectorNear(square.ray(1, 1).direction, {0, -1, 0});
    vectorNear(square.ray(2, 0).direction, {2 * tangent / 3, -1, 2 * tangent / 3});
    vectorNear(View(scene, {90}, single).ray(0, 0).direction, {1, 0, 0});
    vectorNear(View(scene, {-90}, single).ray(0, 0).direction, west);
    vectorNear(View(scene, {540, 30}, single).ray(0, 0).direction, {0, std::sqrt(.75), .5});
    near(View(scene, {45, -90}).camera().pitch, -75);
    near(View(scene, {45, 90}).camera().pitch, 75);
    rejects<std::out_of_range>([&] { front.ray(0, 45); });
    rejects<std::invalid_argument>([&] { View invalid(scene, {0, 0, 180}); });
    rejects<std::invalid_argument>([&] { View invalid(scene, {}, {5, 5, 0, 0}); });
    rejects<std::invalid_argument>([&] { View invalid(scene, {0, 0, 85, 1}); });
    rejects<std::invalid_argument>([] { RenderScene invalid(corridor(), {0}); });
    auto bad = doorway(true);
    bad.player = bad.doors.front().cell;
    rejects<std::invalid_argument>([&] { View invalid{RenderScene(bad)}; });
    bad.doors.clear();
    bad.at(bad.player) = {};
    rejects<std::invalid_argument>([&] { View invalid{RenderScene(bad)}; });
}

void wallDepth() {
    auto source = room(17, 10, 1);
    source.player = {8, 6, 0};
    RenderScene scene(source);
    View view(scene, {}, {121, 45, 8, 12});
    for (int col = 0; col < 121; ++col) {
        Ray ray = view.ray(col, 22);
        Hit hit = trace(scene, ray);
        surface(hit, Part::wall, 5.5, south);
        near(hit.distance, 5.5 * std::hypot(1., ray.direction.x));
        near(hit.v, .6825);
    }
    const RenderScene hall(corridor());
    surface(trace(hall, View(hall, {}, single).ray(0, 0)), Part::wall, 2.5, south);
    surface(trace(hall, {{3.5, 10.5, .6}, {.25, -1, 0}}), Part::wall, 9.5, south);
}

void vertical() {
    for (double height : {.75, 1., 1.8}) {
        const RenderScene scene(opening(), {height});
        const View view(scene, {0, -45}, single);
        const auto eye = view.eye();
        const auto floor = trace(scene, {eye, down});
        surface(floor, Part::slab, .62 * height, up);
        CHECK(floor.cell == scene.player);
        surface(trace(scene, {eye, up}), Part::slab, (1 - .0625 - .62) * height, down);
        const auto lower = trace(scene, {{3.5, 5.5, eye.z}, down});
        surface(lower, Part::slab, 1.62 * height, up);
        CHECK(lower.cell == Coord{3, 5, 0});
        if (height == 1) {
            const auto pitched = trace(scene, view.ray(0, 0));
            surface(pitched, Part::slab, 1.62 * std::sqrt(2.), up);
            CHECK(pitched.cell == Coord{3, 4, 0});
        }
    }
    auto s = opening();
    s.at({3, 5, 1}) = wall;
    surface(trace(RenderScene(s), {{3.5, 5.5, .5}, up}), Part::wall, .5, down);
}

void corners() {
    auto s = room(7, 7, 1);
    s.player = {2, 3, 0};
    const Ray diagonal{{2.5, 3.5, .5}, {1, -1, 0}};
    s.at({3, 3, 0}) = s.at({2, 2, 0}) = wall;
    auto hit = trace(RenderScene(s), diagonal);
    surface(hit, Part::wall, .5, west);
    near(hit.distance, std::sqrt(.5));
    const RenderScene scene(s);
    surface(trace(scene, View(scene, {45}, single).ray(0, 0)), Part::wall, std::sqrt(.5), west);
    s.at({3, 3, 0}) = floorTile;
    surface(trace(RenderScene(s), diagonal), Part::wall, .5, south);
    s.at({2, 2, 0}) = {};
    CHECK(trace(RenderScene(s), diagonal) == Hit{});
    s.at({2, 2, 0}) = floorTile;
    s.at({3, 2, 0}) = wall;
    surface(trace(RenderScene(s), diagonal), Part::wall, .5, west);

    // All three planes at once, with a solid touched only at the vertex.
    s.at({3, 2, 0}) = air;
    for (int y : {2, 3})
        for (int x : {2, 3}) s.at({x, y, 1}) = air;
    s.at({3, 3, 1}) = wall;
    surface(trace(RenderScene(s), {{2.5, 3.5, .5}, {1, -1, 1}}), Part::wall, .5, west);
}

void doors() {
    const auto closed = doorway(true), opened = doorway(false);
    const RenderScene a(closed), b(opened);
    const Ray center = View(a, {}, single).ray(0, 0);
    surface(trace(a, center), Part::door, 2. - 1. / 16, south);
    surface(trace(b, center), Part::wall, 5.5, south);
    surface(trace(b, {{3.01, 6.5, .6}, {0, -1, 0}}), Part::frame, 2. - 1. / 16, south);
    surface(trace(b, {{3.5, 6.5, .98}, {0, -1, 0}}), Part::frame, 2. - 1. / 16, south);
    // Starting in the same cell, hit the leaf before reaching the floor.
    surface(trace(a, {{3.5, 4.9, .4}, {0, -1, -.5}}), Part::door, .3375, south);
    surface(trace(a, {{3.5, 4.9, .1}, {0, -1, -.5}}), Part::slab, .075, up);
    auto rotated = room(9, 7, 1);
    rotated.player = {2, 3, 0};
    rotated.doors.push_back({{4, 3, 0}, DoorAxis::x, true});
    const RenderScene r(rotated);
    surface(trace(r, View(r, {90}, single).ray(0, 0)), Part::door, 2. - 1. / 16, west);
    auto masked = closed;
    masked.at({3, 5, 0}) = {};
    CHECK(trace(RenderScene(masked), center) == Hit{});
    masked.doors.clear();
    masked.at({3, 4, 0}) = air;
    CHECK(trace(RenderScene(masked), center) == Hit{});
}

void classicGeometry() {
    const auto& g = classicProfile.geometry;
    for (DoorAxis axis : {DoorAxis::x, DoorAxis::y}) {
        auto source = room(9, 9, 1);
        source.player = {4, 4, 0};
        source.doors.push_back({source.player, axis, true});
        const RenderScene closed(source, g);
        rejects<std::invalid_argument>([&] { View invalid(closed, classicProfile.camera); });
        source.doors.front().closed = false;
        const RenderScene open(source, g);
        const View view(open, classicProfile.camera);
        vectorNear(view.eye(), {4.5, 4.5, .91875});
        CHECK(closed.boxes(source.player).size() == 5 && open.boxes(source.player).size() == 4);
        for (const auto& box : closed.boxes(source.player)) {
            for (int k = 0; k < 3; ++k) {
                const double base = k == 2 ? 0 : 4;
                CHECK(base <= box.low[k] && box.low[k] < box.high[k] && box.high[k] <= base + 1);
            }
            CHECK(box.material == (box.part == Part::slab ? Material::stone : Material::wood));
        }

        // Sample both sides, including the exact seams at 3/32 and 29/32.
        for (double sign : {-1., 1.}) {
            const Vec3 n = axis == DoorAxis::x ? Vec3{sign, 0, 0} : Vec3{0, sign, 0};
            for (int i = 1; i < 32; ++i)
                for (int j = 3; j < 32; ++j) {
                    Vec3 origin{4 + i / 32., 4.5 + 2 * sign, 1.5 * j / 32};
                    if (axis == DoorAxis::x) std::swap(origin.x, origin.y);
                    const Ray ray{origin, n * -1};
                    const bool frame = i <= 3 || i >= 29 || j >= 29;
                    surface(trace(closed, ray), frame ? Part::frame : Part::door,
                            frame ? 1.75 : 1.9375, n);
                    surface(trace(open, ray), frame ? Part::frame : Part::wall, frame ? 1.75 : 5.5,
                            n);
                }
        }
    }

    const RenderScene hole(opening(), g);
    CHECK(hole.known({3, 5, 1}) && hole.boxes({3, 5, 1}).empty());
    const Vec3 eye = View(hole, classicProfile.camera).eye();
    surface(trace(hole, {eye, down}), Part::slab, .825, up);
    surface(trace(hole, {{3.5, 5.5, eye.z}, down}), Part::slab, 2.325, up);
    surface(trace(hole, {{3.5, 5.5, 1.55}, west}), Part::slab, .5, {1, 0, 0});

    // At -45 degrees the far lip must fit in the frame, with floor above and below it.
    Camera pitch = classicProfile.camera;
    pitch.pitch = -45;
    const View tilted(hole, pitch);
    for (int row : {0, tilted.viewport().rows - 1}) {
        const auto edge = trace(hole, tilted.ray(tilted.viewport().cols / 2, row));
        CHECK(edge.kind == HitKind::surface && edge.part == Part::slab && edge.normal == up);
        CHECK(edge.cell.z == hole.player.z);
    }

    auto invalidDoor = doorway(true);
    invalidDoor.doors.front().axis = static_cast<DoorAxis>(2);
    rejects<std::invalid_argument>([&] { RenderScene invalid(invalidDoor, g); });
    auto unsupported = corridor();
    unsupported.at(pillar).shape = static_cast<Shape>(255);
    const RenderScene masked(unsupported, g);
    CHECK(!masked.known(pillar) && masked.boxes(pillar).empty());
    CHECK(trace(masked, View(masked, classicProfile.camera, single).ray(0, 0)) == Hit{});
    for (double depth : {0., 1.01, std::numeric_limits<double>::quiet_NaN()}) {
        auto bad = g;
        bad.frameDepth = depth;
        rejects<std::invalid_argument>([&] { RenderScene invalid(doorway(false), bad); });
    }
}

void classicOcclusion() {
    for (auto& shot : shots(classicProfile.camera)) {
        auto& source = shot.source;
        if (source.doors.empty()) continue;
        const RenderScene scene(source, classicProfile.geometry);
        const View view(scene, shot.camera);
        const auto door = source.doors.front();
        // Mask the row behind the door. Only rays that got through may change.
        for (int x = 1; x < scene.extent.x - 1; ++x) source.at({x, door.cell.y - 1, 0}) = {};
        const RenderScene masked(source, classicProfile.geometry);
        int through = 0;
        for (int y = 0; y < view.viewport().rows; ++y)
            for (int x = 0; x < view.viewport().cols; ++x) {
                const Ray ray = view.ray(x, y);
                const Hit hit = trace(scene, ray);
                CHECK(hit.kind == HitKind::surface);
                if (hit.cell.y < door.cell.y) {
                    ++through;
                    CHECK(trace(masked, ray) == Hit{});
                } else {
                    CHECK(trace(masked, ray) == hit);
                }
            }
        CHECK(door.closed ? through == 0 : through > 0);
    }
}

void limits() {
    VisibleScene s({40, 4, 1});
    for (int x = 0; x < 40; ++x)
        for (int y = 0; y < 4; ++y) s.at({x, y, 0}) = air;
    s.at({25, 1, 0}) = wall;
    const RenderScene scene(s);
    surface(trace(scene, {{1, 1.5, .5}, {1, 0, 0}}), Part::wall, 24, west);
    CHECK(trace(scene, {{.5, 1.5, .5}, {2, 0, 0}}) == Hit{});  // physical distance 24.5
    CHECK(trace(scene, {{1, 1.5, .5}, {1, .01, 0}}) == Hit{}); // within depth but out of range
    CHECK(trace(scene, {{1, 1.5, .5}, west}) == Hit{});
    CHECK(trace(scene, {{-1, 1.5, .5}, {1, 0, 0}}) == Hit{});
    CHECK(trace(scene, {{1, 1.5, .5}, {}}) == Hit{});
    CHECK(trace(scene, {{1, 1.5, .5}, {0, std::numeric_limits<double>::quiet_NaN(), 0}}) == Hit{});
    VisibleScene tower({1, 1, 135});
    for (int z = 0; z < 135; ++z) tower.at({0, 0, z}) = air;
    tower.at({0, 0, 129}) = wall;
    CHECK(trace(RenderScene(tower, {.1}), {{.5, .5, .05}, up}) == Hit{});
    tower.at({0, 0, 128}) = wall;
    surface(trace(RenderScene(tower, {.1}), {{.5, .5, .05}, up}), Part::wall, 12.75, down);
}

// Independent oracle for fully known scenes. Test every inward-facing plane
// in world units, without grid traversal or the renderer's interval test.
int compareAll(const VisibleScene& source, Camera camera, GeometryProfile geometry = {}) {
    const RenderScene scene(source, geometry);
    const View view(scene, camera);
    std::vector<Box> boxes;
    for (int z = 0; z < scene.extent.z; ++z)
        for (int y = 0; y < scene.extent.y; ++y)
            for (int x = 0; x < scene.extent.x; ++x) {
                auto list = scene.boxes({x, y, z});
                boxes.insert(boxes.end(), list.begin(), list.end());
            }
    for (auto& box : boxes) {
        box.low.z *= geometry.levelHeight;
        box.high.z *= geometry.levelHeight;
    }
    const auto [cols, rows, px, py] = view.viewport();
    for (int j = 0; j < rows; ++j)
        for (int i = 0; i < cols; ++i) {
            const Ray ray = view.ray(i, j);
            const Vec3 d = ray.direction;
            double expected = 1e9;
            for (const auto& box : boxes)
                for (int k = 0; k < 3; ++k) {
                    if (d[k] == 0) continue;
                    const double plane = d[k] > 0 ? box.low[k] : box.high[k];
                    const double t = (plane - ray.eye[k]) / d[k];
                    if (t <= 0 || t >= expected) continue;
                    const auto point = ray.eye + d * t;
                    auto inside = [&](int a) {
                        return point[a] >= box.low[a] - 1e-12 && point[a] <= box.high[a] + 1e-12;
                    };
                    if (inside((k + 1) % 3) && inside((k + 2) % 3)) expected = t;
                }
            const Hit actual = trace(scene, ray);
            CHECK(actual.kind == HitKind::surface);
            near(actual.viewDepth, expected);
        }
    return cols * rows;
}

void live(const std::filesystem::path& dir) {
    for (auto name : {"closed.scene", "open.scene", "hills.scene"}) {
        std::ifstream file(dir / name);
        RenderScene scene(readScene(file));
        const View view(scene, {-90}, single);
        auto hit = trace(scene, view.ray(0, 0));
        if (std::string(name) == "closed.scene") surface(hit, Part::door, 1. - 1. / 16, {1, 0, 0});
        if (std::string(name) == "open.scene") CHECK(hit == Hit{}); // cabinet ahead
        surface(trace(scene, {view.eye(), down}), Part::slab, .62, up);
    }
}

} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::string group = argv[1];
    if (group == "projection")
        projection();
    else if (group == "wall")
        wallDepth();
    else if (group == "vertical")
        vertical();
    else if (group == "corners")
        corners();
    else if (group == "doors")
        doors();
    else if (group == "classic_geometry")
        classicGeometry();
    else if (group == "classic_occlusion")
        classicOcclusion();
    else if (group == "limits")
        limits();
    else if (group == "reference") {
        compareAll(corridor(), {});
        compareAll(doorway(false), {});
        compareAll(doorway(true), {});
        compareAll(opening(), {0, -45});
        compareAll(opening(), {27, -52}, {1.7});
        std::cout << "27000 depths match plane intersections\n";
    } else if (group == "classic_reference") {
        int count = 0;
        for (const auto& shot : shots(classicProfile.camera))
            count += compareAll(shot.source, shot.camera, classicProfile.geometry);
        CHECK(count == 43200);
        std::cout << count << " Classic depths match plane intersections\n";
    } else
        live(group);
}
