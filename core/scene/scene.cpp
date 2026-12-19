#include "scene.h"

#include <stdexcept>

namespace fpp {

VisibleScene::VisibleScene(Coord extent) : size_(extent) {
    std::size_t count = 1;
    for (int n : {size_.x, size_.y, size_.z}) {
        if (n <= 0 || count > cells_.max_size() / n)
            throw std::invalid_argument("invalid scene size");
        count *= n;
    }
    cells_.resize(count);
}

bool VisibleScene::contains(Coord p) const {
    return p.x >= 0 && p.x < size_.x && p.y >= 0 && p.y < size_.y && p.z >= 0 && p.z < size_.z;
}

bool VisibleScene::sameContent(const VisibleScene& other) const {
    return key.mapEpoch == other.key.mapEpoch && key.region == other.key.region &&
           key.playerId == other.key.playerId && origin == other.origin && player == other.player &&
           size_ == other.size_ && doors == other.doors && cells_ == other.cells_;
}

std::size_t VisibleScene::index(Coord p) const {
    if (!contains(p)) throw std::out_of_range("outside scene");
    return (std::size_t(p.z) * size_.y + p.y) * size_.x + p.x;
}

} // namespace fpp
