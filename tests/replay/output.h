#pragma once

#include "core/ascii/ascii.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fpp::replay {

struct Image {
    int width{}, height{};
    std::vector<Rgb> pixels; // row by row from the top
};

inline void writeFile(const std::filesystem::path& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), std::streamsize(bytes.size()));
    out.close();
    if (!out) throw std::runtime_error("cannot write " + path.string());
}

inline std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot read " + path.string());
    return {std::istreambuf_iterator<char>(in), {}};
}

// Characters, one line per row.
inline std::string text(const GlyphFrame& frame) {
    std::string out;
    for (int row = 0; row < frame.info().rows; ++row) {
        for (int col = 0; col < frame.info().cols; ++col)
            out += static_cast<char>(frame.at(col, row).code);
        out += '\n';
    }
    return out;
}

// DF colour indices, one hexadecimal digit per cell. Foreground rows, then background.
inline std::string colors(const GlyphFrame& frame) {
    std::string out;
    for (bool foreground : {true, false}) {
        out += foreground ? "fg\n" : "bg\n";
        for (int row = 0; row < frame.info().rows; ++row) {
            for (int col = 0; col < frame.info().cols; ++col) {
                const auto g = frame.at(col, row);
                const int index = foreground ? g.fg : g.bg;
                if (index > 15) throw std::invalid_argument("colour outside the palette");
                out += "0123456789abcdef"[index];
            }
            out += '\n';
        }
    }
    return out;
}

// Depth view, 0 reserved for cells without data.
inline std::uint8_t depthGrey(const Hit& hit) {
    if (hit.kind != HitKind::surface) return 0;
    return std::uint8_t(std::clamp(int(std::lround(255 / (1 + hit.viewDepth / 2))), 1, 255));
}

inline std::uint8_t lightGrey(const ShadedSample& sample) {
    if (sample.kind != HitKind::surface) return 0;
    return std::uint8_t(std::clamp(int(std::lround(255 * sample.luminance)), 1, 255));
}

// Grey cells as blocks of px x py pixels, the binary PGM used for depth images.
template <class Sample, class Grey>
std::string pgm(const Frame<Sample>& frame, int px, int py, Grey grey) {
    const auto& info = frame.info();
    std::string out =
        "P5\n" + std::to_string(info.cols * px) + ' ' + std::to_string(info.rows * py) + "\n255\n";
    for (int row = 0; row < info.rows; ++row) {
        std::string line;
        for (int col = 0; col < info.cols; ++col)
            line.append(std::size_t(px), static_cast<char>(grey(frame.at(col, row))));
        for (int i = 0; i < py; ++i) out += line;
    }
    return out;
}

inline std::string ppm(const Image& image) {
    std::string out =
        "P6\n" + std::to_string(image.width) + ' ' + std::to_string(image.height) + "\n255\n";
    for (const auto& p : image.pixels) {
        out += static_cast<char>(p.r);
        out += static_cast<char>(p.g);
        out += static_cast<char>(p.b);
    }
    return out;
}

// Each cell as px x py pixels of its mean colour on black, relative to the densest glyph.
inline Image toneImage(const GlyphFrame& frame, int px, int py, const FontProfile& font,
                       const Palette& palette) {
    const auto& info = frame.info();
    Image image{info.cols * px, info.rows * py, {}};
    image.pixels.resize(std::size_t(image.width) * std::size_t(image.height));
    const double most = font.maxCoverage();
    for (int row = 0; row < info.rows; ++row)
        for (int col = 0; col < info.cols; ++col) {
            const auto g = frame.at(col, row);
            if (g.code < 32 || g.code > 126 || g.fg > 15)
                throw std::invalid_argument("glyph outside the font or palette");
            const double k = font.coverage[g.code - 32] / most;
            const auto c = palette[g.fg];
            auto scale = [k](std::uint8_t v) { return std::uint8_t(std::lround(v * k)); };
            const Rgb mean{scale(c.r), scale(c.g), scale(c.b)};
            for (int y = 0; y < py; ++y)
                std::fill_n(image.pixels.begin() +
                                std::ptrdiff_t((row * py + y) * image.width + col * px),
                            px, mean);
        }
    return image;
}

struct Atlas {
    int width{}, height{};
    std::vector<std::uint8_t> lit; // row by row from the top, 1 for a glyph pixel
};

// 24-bit uncompressed BMP with white glyphs on magenta, as data/art/curses_640x300.bmp.
inline Atlas parseAtlas(std::string_view bytes) {
    auto u = [&](std::size_t at, int size) {
        if (at + std::size_t(size) > bytes.size()) throw std::runtime_error("truncated atlas");
        std::uint32_t v = 0;
        for (int i = size - 1; i >= 0; --i) v = v << 8 | static_cast<unsigned char>(bytes[at + i]);
        return v;
    };
    if (bytes.substr(0, 2) != "BM") throw std::runtime_error("atlas is not a BMP file");
    const auto offset = u(10, 4), header = u(14, 4);
    const auto width = static_cast<std::int32_t>(u(18, 4));
    const auto height = static_cast<std::int32_t>(u(22, 4));
    if (header < 40 || offset < 14 + std::size_t(header) || u(26, 2) != 1 || u(28, 2) != 24 ||
        u(30, 4) != 0 || width <= 0 || width > 4096 || height == 0 || height < -4096 ||
        height > 4096)
        throw std::runtime_error("unsupported atlas format");
    const int h = std::abs(height);
    const std::size_t stride = (std::size_t(width) * 3 + 3) / 4 * 4;
    if (offset + stride * std::size_t(h) > bytes.size())
        throw std::runtime_error("truncated atlas");
    Atlas atlas{width, h, std::vector<std::uint8_t>(std::size_t(width) * std::size_t(h))};
    for (int y = 0; y < h; ++y) {
        const std::size_t line = offset + stride * std::size_t(height > 0 ? h - 1 - y : y);
        for (int x = 0; x < width; ++x) {
            const auto* p = reinterpret_cast<const unsigned char*>(bytes.data() + line + 3 * x);
            const bool white = p[0] == 255 && p[1] == 255 && p[2] == 255;
            if (!white && !(p[0] == 255 && p[1] == 0 && p[2] == 255))
                throw std::runtime_error("atlas pixel neither white nor magenta");
            atlas.lit[std::size_t(y) * std::size_t(width) + std::size_t(x)] = white;
        }
    }
    return atlas;
}

inline int litPixels(const Atlas& atlas, const FontProfile& font, int code) {
    const int x0 = font.cellWidth * (code % 16), y0 = font.cellHeight * (code / 16);
    int lit = 0;
    for (int y = 0; y < font.cellHeight; ++y)
        for (int x = 0; x < font.cellWidth; ++x)
            lit += atlas.lit[std::size_t(y0 + y) * std::size_t(atlas.width) + std::size_t(x0 + x)];
    return lit;
}

// Another font needs a new measurement. Reject an atlas that disagrees with the profile.
inline void checkAtlas(const Atlas& atlas, const FontProfile& font) {
    if (font.cellWidth <= 0 || font.cellHeight <= 0 || atlas.width != 16 * font.cellWidth ||
        atlas.height != 16 * font.cellHeight)
        throw std::runtime_error("atlas size does not match the font profile");
    for (int code = 32; code <= 126; ++code)
        if (litPixels(atlas, font, code) != font.coverage[code - 32])
            throw std::runtime_error("atlas coverage does not match the font profile");
}

// The frame at the font's own cell size, glyph pixels in fg and the rest in bg.
inline Image glyphImage(const GlyphFrame& frame, const Atlas& atlas, const FontProfile& font,
                        const Palette& palette) {
    checkAtlas(atlas, font);
    const auto& info = frame.info();
    const int cw = font.cellWidth, ch = font.cellHeight;
    Image image{info.cols * cw, info.rows * ch, {}};
    image.pixels.resize(std::size_t(image.width) * std::size_t(image.height));
    for (int row = 0; row < info.rows; ++row)
        for (int col = 0; col < info.cols; ++col) {
            const auto g = frame.at(col, row);
            if (g.fg > 15 || g.bg > 15) throw std::invalid_argument("colour outside the palette");
            const int x0 = cw * (g.code % 16), y0 = ch * (g.code / 16);
            for (int y = 0; y < ch; ++y)
                for (int x = 0; x < cw; ++x) {
                    const bool on = atlas.lit[std::size_t(y0 + y) * std::size_t(atlas.width) +
                                              std::size_t(x0 + x)];
                    image.pixels[std::size_t(row * ch + y) * std::size_t(image.width) +
                                 std::size_t(col * cw + x)] = palette[on ? g.fg : g.bg];
                }
        }
    return image;
}

} // namespace fpp::replay
