#pragma once

#include "core/shading/shading.h"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

namespace fpp {

// DF colour indices. fg = colour + 8 * bright as in g_src/graphics.cpp, bg 0-7.
struct Glyph {
    std::uint8_t code = ' ';
    std::uint8_t fg = 0, bg = 0;
    bool operator==(const Glyph&) const = default;
};

using GlyphFrame = Frame<Glyph>;

struct Rgb {
    std::uint8_t r{}, g{}, b{};
    bool operator==(const Rgb&) const = default;
};

using Palette = std::array<Rgb, 16>;

// data/init/colors.txt of Classic 53.17. g_src/init.cpp stores LGRAY at 7 and DGRAY
// at 8, the reverse of their order in the file.
inline constexpr Palette classicPalette{{{0, 0, 0},
                                         {32, 125, 241},
                                         {162, 220, 52},
                                         {113, 187, 176},
                                         {255, 17, 58},
                                         {167, 60, 213},
                                         {215, 155, 45},
                                         {192, 192, 192},
                                         {160, 160, 160},
                                         {140, 102, 255},
                                         {19, 253, 101},
                                         {18, 254, 207},
                                         {255, 113, 17},
                                         {232, 17, 255},
                                         {255, 225, 17},
                                         {255, 255, 255}}};

struct FontProfile {
    std::string_view name;
    int cellWidth{}, cellHeight{};
    std::array<std::uint8_t, 95> coverage{}; // lit pixels of codes 32-126
    constexpr int maxCoverage() const {
        int most = 0;
        for (int lit : coverage) most = lit > most ? lit : most;
        return most;
    }
};

// White pixels of data/art/curses_640x300 in Classic 53.17. The BMP and PNG
// versions have identical pixels. One row of the atlas per line.
inline constexpr FontProfile classicFont{
    "curses_640x300", 8, 12, {0,  22, 14, 42, 30, 20, 40, 8,  18, 18, 24, 14, 8,  7,  6,  14, //
                              45, 23, 30, 27, 32, 29, 30, 27, 38, 30, 12, 16, 18, 12, 18, 20, //
                              40, 36, 41, 30, 38, 35, 33, 34, 38, 22, 28, 38, 30, 45, 45, 34, //
                              33, 41, 40, 31, 26, 36, 34, 38, 34, 30, 35, 22, 14, 22, 12, 8,  //
                              6,  24, 33, 20, 33, 24, 26, 32, 33, 22, 28, 32, 24, 30, 25, 24, //
                              32, 32, 23, 20, 22, 25, 22, 26, 22, 28, 22, 20, 16, 20, 15}};

struct Tone {
    char glyph = ' ';
    std::uint8_t fg = 0;
};

// The coverage ramp starts in dark grey,
// then the light grey and white glyphs brighter than the previous tone.
inline constexpr Tone diagnosticRamp[]{
    {' ', 0},                                                       // blank
    {'.', 8},  {':', 8},  {'+', 8},  {'%', 8},  {'*', 8}, {'T', 8}, // dark grey
    {'m', 8},  {'X', 8},  {'W', 8},  {'@', 8},  {'#', 8}, {'M', 8}, //
    {'W', 7},  {'@', 7},  {'#', 7},  {'M', 7},                      // light grey
    {'X', 15}, {'W', 15}, {'@', 15}, {'#', 15}, {'M', 15}};         // white

// A quieter fill for large faces. The four line characters are reserved for edges.
inline constexpr Tone classicRamp[]{
    {' ', 0}, {'.', 8}, {'.', 7},  {'.', 15}, {':', 8},  {'+', 8},  {'+', 7}, {':', 15}, {'x', 8},
    {'*', 8}, {'x', 7}, {'*', 7},  {'X', 8},  {'W', 8},  {'X', 7},  {'#', 8}, {'M', 8},  {'@', 7},
    {'#', 7}, {'M', 7}, {'X', 15}, {'W', 15}, {'@', 15}, {'#', 15}, {'M', 15}};

struct AsciiStyle {
    std::span<const Tone> ramp = diagnosticRamp;
    double contrast = 1;      // slope at mid-grey, 1 for the identity
    double edgeThreshold = 0; // fractional depth step, 0 for coverage only
    bool accents = false;
    bool hatching = false;
    bool smoothEdges = false;
};

// Mean brightness of the cell on black, 1 for the densest glyph in white.
double brightness(Tone tone, const FontProfile& font, const Palette& palette);

// Nearest tone for each of 256 luminance levels. A tie keeps the earlier tone.
class ToneTable {
  public:
    ToneTable(const AsciiStyle& style, const FontProfile& font, const Palette& palette);
    Glyph operator()(double luminance) const;

  private:
    friend GlyphFrame encode(const ShadedFrame&, const ToneTable&);
    std::array<Glyph, 256> levels_{};
    std::array<std::array<Glyph, 256>, 4> strokes_{};
    std::array<std::array<Glyph, 256>, 4> fills_{};
    double edgeThreshold_{};
    bool accents_{}, hatching_{}, smoothEdges_{};
};

// Cells without a confirmed surface stay blank and black for every style.
GlyphFrame encode(const ShadedFrame& shaded, const ToneTable& tones);

} // namespace fpp
