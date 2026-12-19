#pragma once

#include "core/scene/scene.h"

namespace fpp::test {

constexpr Cell floorTile{Shape::floor, Material::stone};
constexpr Cell wall{Shape::wall, Material::stone};
constexpr Cell air{Shape::empty};
constexpr Coord pillar{3, 7, 0};

inline VisibleScene room(int width, int length, int levels) {
    VisibleScene s({width, length, levels + 1});
    for (int z = 0; z <= levels; ++z)
        for (int y = 0; y < length; ++y)
            for (int x = 0; x < width; ++x) {
                bool rim = x == 0 || x == width - 1 || y == 0 || y == length - 1;
                s.at({x, y, z}) = rim ? wall : floorTile;
            }
    return s;
}

inline VisibleScene corridor() {
    auto s = room(7, 13, 1);
    s.player = {3, 10, 0};
    s.at(pillar) = wall;
    return s;
}

inline VisibleScene doorway(bool closed) {
    auto s = room(7, 9, 1);
    s.player = {3, 6, 0};
    for (int x : {1, 2, 4, 5}) s.at({x, 4, 0}) = wall;
    s.doors.push_back({{3, 4, 0}, DoorAxis::y, closed});
    return s;
}

inline VisibleScene opening() {
    auto s = room(7, 9, 2);
    s.player = {3, 6, 1};
    for (int y = 4; y <= 5; ++y) s.at({3, y, 1}) = air;
    return s;
}

} // namespace fpp::test
