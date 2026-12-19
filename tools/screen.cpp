// Draw a grid dump from tools/screen.lua with the Classic font atlas, or count the cells
// that differ between two dumps outside and inside a rectangle.
// Usage: fpp_screen DUMP ATLAS.bmp OUTPUT.ppm [LEFT TOP RIGHT BOTTOM]
//        fpp_screen --compare DUMP DUMP LEFT TOP RIGHT BOTTOM
#include "tests/replay/output.h"

#include <iostream>
#include <sstream>
#include <string>

using namespace fpp;

namespace {

struct Dump {
    int width{}, height{};
    Palette palette{};
    std::vector<Glyph> cells; // row by row
};

Dump readDump(const std::string& text) {
    std::istringstream in(text);
    std::string tag;
    int version{};
    Dump dump;
    if (!(in >> tag >> version >> dump.width >> dump.height) || tag != "FPPS" || version != 1 ||
        dump.width <= 0 || dump.height <= 0 || dump.width > 1000 || dump.height > 1000)
        throw std::runtime_error("invalid screen dump header");
    for (auto& c : dump.palette) {
        int r, g, b;
        if (!(in >> r >> g >> b) || r < 0 || g < 0 || b < 0 || r > 255 || g > 255 || b > 255)
            throw std::runtime_error("invalid palette");
        c = {std::uint8_t(r), std::uint8_t(g), std::uint8_t(b)};
    }
    for (int y = 0; y < dump.height; ++y) {
        std::string row;
        if (!(in >> row) || row.size() != std::size_t(dump.width) * 4)
            throw std::runtime_error("invalid screen row");
        for (int x = 0; x < dump.width; ++x) {
            const auto cell = row.substr(std::size_t(x) * 4, 4);
            dump.cells.push_back({std::uint8_t(std::stoi(cell.substr(0, 2), nullptr, 16)),
                                  std::uint8_t(std::stoi(cell.substr(2, 1), nullptr, 16)),
                                  std::uint8_t(std::stoi(cell.substr(3, 1), nullptr, 16))});
        }
    }
    return dump;
}

} // namespace

int compare(char** argv) {
    const auto a = readDump(replay::readFile(argv[2])), b = readDump(replay::readFile(argv[3]));
    if (a.width != b.width || a.height != b.height) throw std::runtime_error("different sizes");
    const int left = std::stoi(argv[4]), top = std::stoi(argv[5]), right = std::stoi(argv[6]),
              bottom = std::stoi(argv[7]);
    int outside = 0, inside = 0, outsideCells = 0, insideCells = 0;
    for (int y = 0; y < a.height; ++y)
        for (int x = 0; x < a.width; ++x) {
            const bool in = x >= left && x <= right && y >= top && y <= bottom;
            const std::size_t i = std::size_t(y) * a.width + x;
            const bool differ = a.cells[i] != b.cells[i];
            (in ? inside : outside) += differ;
            (in ? insideCells : outsideCells) += 1;
        }
    std::cout << "outside_changed=" << outside << '/' << outsideCells
              << " inside_changed=" << inside << '/' << insideCells << '\n';
    return 0;
}

int main(int argc, char** argv) try {
    if (argc == 8 && std::string_view(argv[1]) == "--compare") return compare(argv);
    if (argc != 4 && argc != 8) {
        std::cerr << "usage: fpp_screen DUMP ATLAS.bmp OUTPUT.ppm [LEFT TOP RIGHT BOTTOM]\n";
        return 2;
    }
    const auto dump = readDump(replay::readFile(argv[1]));
    const auto atlas = replay::parseAtlas(replay::readFile(argv[2]));
    int left = 0, top = 0, right = dump.width - 1, bottom = dump.height - 1;
    if (argc == 8) {
        left = std::stoi(argv[4]);
        top = std::stoi(argv[5]);
        right = std::stoi(argv[6]);
        bottom = std::stoi(argv[7]);
        if (left < 0 || top < 0 || right >= dump.width || bottom >= dump.height || left > right ||
            top > bottom)
            throw std::runtime_error("crop outside the screen");
    }
    GlyphFrame frame({{}, 0, 0, right - left + 1, bottom - top + 1});
    for (int y = top; y <= bottom; ++y)
        for (int x = left; x <= right; ++x)
            frame.at(x - left, y - top) = dump.cells[std::size_t(y) * dump.width + x];
    replay::writeFile(argv[3],
                      replay::ppm(replay::glyphImage(frame, atlas, classicFont, dump.palette)));
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
