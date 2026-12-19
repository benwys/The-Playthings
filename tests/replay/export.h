#pragma once

#include "core/control/control.h"

#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fpp::replay {

struct Exported {
    FrameInfo info;
    Coord origin;
    bool accents{};
    unsigned profile = 3;
    Pose pose{};               // FPPF 3, earlier frames face north
    std::vector<Glyph> glyphs; // row by row
};

inline int hex(char c) {
    const std::string digits = "0123456789abcdef";
    const auto at = digits.find(c);
    if (at == std::string::npos) throw std::runtime_error("invalid colour digit");
    return int(at);
}

inline Exported readFrame(const std::string& text) {
    std::istringstream in(text);
    std::string tag, line;
    int version{}, accents{};
    Exported f;
    auto& i = f.info;
    if (!(in >> tag >> version >> i.cols >> i.rows >> i.key.mapEpoch >> i.key.captureSeq >>
          i.viewRev >> i.layoutRev >> f.origin.x >> f.origin.y >> f.origin.z >> accents) ||
        tag != "FPPF" || version < 1 || version > 3 || i.cols <= 0 || i.rows <= 0 ||
        i.cols > 1000 || i.rows > 1000 || (accents != 0 && accents != 1))
        throw std::runtime_error("invalid frame header");
    if (version >= 2 && (!(in >> f.profile) || f.profile != 4))
        throw std::runtime_error("invalid visual profile");
    if (version == 3 && (!(in >> f.pose.yaw >> f.pose.pitch) || normalized(f.pose) != f.pose))
        throw std::runtime_error("invalid camera pose");
    f.accents = accents;
    std::getline(in, line);
    f.glyphs.resize(std::size_t(i.cols) * std::size_t(i.rows));
    for (int layer = 0; layer < 3; ++layer)
        for (int row = 0; row < i.rows; ++row) {
            if (!std::getline(in, line) || line.size() != std::size_t(i.cols))
                throw std::runtime_error("invalid frame row");
            for (int col = 0; col < i.cols; ++col) {
                auto& g = f.glyphs[std::size_t(row) * i.cols + col];
                if (layer == 0) g.code = std::uint8_t(line[col]);
                if (layer == 1) g.fg = std::uint8_t(hex(line[col]));
                if (layer == 2) g.bg = std::uint8_t(hex(line[col]));
            }
        }
    return f;
}

} // namespace fpp::replay
