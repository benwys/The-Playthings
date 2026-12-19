#pragma once

#include "core/scene/scene.h"

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>

namespace fpp::df53 {

// The two higher dig bits and the smooth field can survive lost sight.
constexpr bool visible(bool hidden, bool pile, unsigned dig) {
    return !hidden && pile && (dig & 1u);
}

struct Tile {
    Cell terrain{};
    std::optional<bool> closed{}; // unset = no door
};

class Session {
  public:
    void reset() {
        active_ = false;
        paused_ = false;
        knownDoors_.clear();
    }

    // Inventory and Help cover the same adventure map. Invalidate the view once, but let
    // the next capture re-check previously recognised doors on visible tiles.
    void pauseForPanel() {
        if (active_ && !paused_) {
            paused_ = true;
            ++key_.mapEpoch;
        }
    }

    void observe(Coord region, int actor) {
        if (!active_ || key_.region != region || actor != actor_) {
            if (!active_ || key_.region != region) ++key_.mapEpoch;
            key_.region = region;
            ++key_.playerId; // session-local token, never the DF unit id
            knownDoors_.clear();
            actor_ = actor;
            active_ = true;
        }
        paused_ = false;
    }

    // The block reader uses DF's [x][y] convention. Content is accessed only
    // after the visibility check. Neither callback is stored in the scene.
    template <class GetBlock, class ReadTile>
    VisibleScene capture(Coord player, Coord bounds, GetBlock getBlock, ReadTile readTile) {
        if (!active_ || paused_) throw std::logic_error("no active map");
        VisibleScene scene({49, 49, 9});
        scene.player = {24, 24, 4};
        scene.origin = {player.x - 24, player.y - 24, player.z - 4};
        ++key_.captureSeq;
        scene.key = key_;
        std::vector<Candidate> doors;
        const auto o = scene.origin;
        const auto size = scene.extent();
        const Coord low{std::max(0, o.x), std::max(0, o.y), std::max(0, o.z)};
        const Coord high{std::min(bounds.x, o.x + size.x), std::min(bounds.y, o.y + size.y),
                         std::min(bounds.z, o.z + size.z)};
        for (int z = low.z; z < high.z; ++z)
            for (int by = low.y / 16; by * 16 < high.y; ++by)
                for (int bx = low.x / 16; bx * 16 < high.x; ++bx) {
                    auto* block = getBlock(bx, by, z);
                    if (!block) continue;
                    const int endX = std::min(high.x, bx * 16 + 16);
                    const int endY = std::min(high.y, by * 16 + 16);
                    for (int y = std::max(low.y, by * 16); y < endY; ++y)
                        for (int x = std::max(low.x, bx * 16); x < endX; ++x)
                            copyTile(scene, doors, *block, {x, y, z}, readTile);
                }
        resolveDoors(scene, doors);
        return scene;
    }

  private:
    using Candidate = std::pair<Coord, bool>;

    template <class Block, class ReadTile>
    void copyTile(VisibleScene& scene, std::vector<Candidate>& doors, const Block& block, Coord pos,
                  ReadTile& readTile) const {
        const auto& d = block.designation[pos.x & 15][pos.y & 15].bits;
        if (!visible(d.hidden, d.pile, d.dig)) return;
        const auto tile = readTile(block, pos);
        if (tile.terrain.shape == Shape::unknown) return;
        const auto o = scene.origin;
        const Coord local{pos.x - o.x, pos.y - o.y, pos.z - o.z};
        if (tile.closed.has_value()) {
            if (tile.terrain.shape != Shape::floor) return;
            // A closed leaf must be recognised as furniture. When it opens,
            // DF clears that bit. Retain only previously confirmed doors.
            const bool recognised = d.dig & 2;
            if (*tile.closed && !recognised) return;
            if (recognised || std::ranges::find(knownDoors_, pos) != knownDoors_.end())
                doors.emplace_back(local, *tile.closed);
        }
        scene.at(local) = tile.terrain;
    }

    void resolveDoors(VisibleScene& scene, const std::vector<Candidate>& doors) {
        const auto o = scene.origin;
        knownDoors_.clear();
        for (auto [p, closed] : doors) {
            auto wall = [&](int dx, int dy) {
                Coord q{p.x + dx, p.y + dy, p.z};
                return scene.contains(q) && scene.at(q).shape == Shape::wall;
            };
            const bool alongY = wall(0, -1) && wall(0, 1);
            const bool alongX = wall(-1, 0) && wall(1, 0);
            if (alongX == alongY) {
                scene.at(p) = {}; // insufficient evidence for the orientation
                continue;
            }
            scene.doors.push_back({p, alongY ? DoorAxis::x : DoorAxis::y, closed});
            knownDoors_.push_back({p.x + o.x, p.y + o.y, p.z + o.z});
        }
    }

    bool active_ = false, paused_ = false;
    int actor_{};
    SceneKey key_{};
    std::vector<Coord> knownDoors_;
};

} // namespace fpp::df53
