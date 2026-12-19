#pragma once

#include "core/scene/scene.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace fpp {

// The caller owns both counters. viewRev changes with the pose, projection, shading
// or visual profile. layoutRev changes with the rectangle, cell size, font or palette.
struct Revisions {
    std::uint64_t view{}, layout{};
    bool operator==(const Revisions&) const = default;
};

// Common header of HitBuffer, ShadedFrame and GlyphFrame. Every stage copies it.
struct FrameInfo {
    SceneKey key{};
    std::uint64_t viewRev{}, layoutRev{};
    int cols{}, rows{};
    bool operator==(const FrameInfo&) const = default;
};

template <class Sample> class Frame {
  public:
    explicit Frame(const FrameInfo& info) : info_(info) {
        if (info.cols <= 0 || info.rows <= 0) throw std::invalid_argument("invalid frame size");
        samples_.resize(std::size_t(info.cols) * std::size_t(info.rows));
    }
    const FrameInfo& info() const { return info_; }
    Sample& at(int col, int row) { return samples_[index(col, row)]; }
    const Sample& at(int col, int row) const { return samples_[index(col, row)]; }
    std::span<const Sample> samples() const { return samples_; } // row by row
    bool operator==(const Frame&) const = default;

  private:
    std::size_t index(int col, int row) const {
        if (col < 0 || row < 0 || col >= info_.cols || row >= info_.rows)
            throw std::out_of_range("outside frame");
        return std::size_t(row) * std::size_t(info_.cols) + std::size_t(col);
    }
    FrameInfo info_;
    std::vector<Sample> samples_;
};

} // namespace fpp
