#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace fpp {

struct Coord {
    int x{}, y{}, z{};
    bool operator==(const Coord&) const = default;
};

enum class Shape : std::uint8_t { unknown, empty, wall, floor };
enum class Material : std::uint8_t { none, stone, wood, soil };
struct Cell {
    Shape shape = Shape::unknown;
    Material material = Material::none;
    bool operator==(const Cell&) const = default;
};

enum class DoorAxis : std::uint8_t { x, y }; // Axis perpendicular to the leaf.
struct Door {
    Coord cell;
    DoorAxis axis;
    bool closed;
    bool operator==(const Door&) const = default;
};

struct SceneKey {
    std::uint64_t mapEpoch{};
    Coord region{};
    std::uint64_t playerId{}, captureSeq{};
    bool operator==(const SceneKey&) const = default;
};

class VisibleScene {
  public:
    explicit VisibleScene(Coord extent);
    SceneKey key{};
    Coord origin{}, player{};
    std::vector<Door> doors;
    Coord extent() const { return size_; }
    std::size_t cellCount() const { return cells_.size(); }
    bool contains(Coord p) const;
    std::size_t index(Coord p) const;
    Cell& at(Coord p) { return cells_[index(p)]; }
    const Cell& at(Coord p) const { return cells_[index(p)]; }
    bool operator==(const VisibleScene&) const = default;
    // Equal apart from captureSeq: the same map, actor, window and visible content.
    bool sameContent(const VisibleScene& other) const;

  private:
    Coord size_;
    std::vector<Cell> cells_;
};

} // namespace fpp
