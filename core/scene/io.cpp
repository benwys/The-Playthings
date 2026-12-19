#include "io.h"

#include <istream>
#include <ostream>
#include <stdexcept>
#include <string>

namespace fpp {

void writeScene(std::ostream& out, const VisibleScene& scene) {
    const auto [w, h, d] = scene.extent();
    auto p = scene.player;
    out << "FPP1 " << w << ' ' << h << ' ' << d << ' ' << p.x << ' ' << p.y << ' ' << p.z << '\n';
    for (int z = 0; z < d; ++z)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const auto cell = scene.at({x, y, z});
                if (cell.shape == Shape::unknown) continue;
                out << "C " << x << ' ' << y << ' ' << z << ' ' << int(cell.shape) << ' '
                    << int(cell.material) << '\n';
            }
    for (const auto& door : scene.doors) {
        p = door.cell;
        out << "D " << p.x << ' ' << p.y << ' ' << p.z << ' ' << int(door.axis) << ' '
            << int(door.closed) << '\n';
    }
    out << "END\n";
    if (!out) throw std::runtime_error("scene write failed");
}

VisibleScene readScene(std::istream& in) {
    std::string tag;
    Coord size, p;
    if (!(in >> tag >> size.x >> size.y >> size.z >> p.x >> p.y >> p.z) || tag != "FPP1" ||
        size.x > 49 || size.y > 49 || size.z > 9)
        throw std::runtime_error("invalid scene header");
    VisibleScene scene(size);
    if (!scene.contains(p)) throw std::runtime_error("invalid player");
    scene.player = p;
    std::vector<bool> doorAt(scene.cellCount());
    int a, b;
    while (in >> tag) {
        if (tag == "END") {
            if (in >> tag) throw std::runtime_error("extra scene data");
            return scene;
        }
        if (!(in >> p.x >> p.y >> p.z >> a >> b) || !scene.contains(p)) break;
        auto& cell = scene.at(p);
        if (tag == "C" && cell.shape == Shape::unknown && a >= 1 && a <= int(Shape::floor) &&
            b >= 0 && b <= int(Material::soil)) {
            cell = {Shape(a), Material(b)};
        } else if (tag == "D" && cell.shape == Shape::floor && !doorAt[scene.index(p)] &&
                   (a == 0 || a == 1) && (b == 0 || b == 1)) {
            doorAt[scene.index(p)] = true;
            scene.doors.push_back({p, DoorAxis(a), bool(b)});
        } else
            break;
    }
    throw std::runtime_error("invalid or truncated scene");
}

} // namespace fpp
