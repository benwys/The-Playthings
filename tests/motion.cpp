// Compare what Classic displayed with a fresh render of each filtered scene.
// For motion statistics, follow the hit on the surface, not a fixed screen cell.
#include "check.h"
#include "core/profile.h"
#include "core/render/render.h"
#include "tests/replay/export.h"
#include "tests/replay/output.h"
#include "tests/replay/views.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <sstream>

using namespace fpp;
using namespace fpp::replay;
using namespace fpp::test;
using namespace std::string_literals;
namespace fs = std::filesystem;

namespace {
struct Sample {
    std::string scene;
    Exported frame;
    int tick, renders, drawn, below;
};
using Route = std::map<std::string, Sample>;

bool sameImage(const Exported& a, const Exported& b) {
    return a.info.cols == b.info.cols && a.info.rows == b.info.rows && a.pose == b.pose &&
           a.origin == b.origin && a.profile == b.profile && a.accents == b.accents &&
           a.glyphs == b.glyphs;
}

Route load(const fs::path& dir) {
    std::ifstream csv(dir / "motion.csv");
    Route route;
    std::string row;
    std::getline(csv, row);
    while (std::getline(csv, row)) {
        // Plain ASCII fields without quoted commas. XYZ is relative to region 159/684.
        std::ranges::replace(row, ',', ' ');
        std::ranges::replace(row, '/', ' ');
        std::istringstream in(row);
        std::string name, ui, size, forward, accents, font, palette;
        Coord pos, region, local;
        Sample s;
        Pose pose;
        FrameInfo i;
        int version;
        CHECK(in >> name >> s.scene >> pos.x >> pos.y >> pos.z >> region.x >> region.y >>
              region.z >> local.x >> local.y >> local.z >> s.tick >> ui >> size >> pose.yaw >>
              pose.pitch >> forward >> i.key.mapEpoch >> i.key.captureSeq >> i.viewRev >>
              i.layoutRev >> s.renders >> s.drawn >> s.below >> version >> accents >> font >>
              palette);
        const auto text = readFile(dir / "shots" / (name + ".frame"));
        CHECK(text.starts_with("FPPF 3 "));
        s.frame = readFrame(text);
        CHECK((ui == "128x64" && size == "108x43") || (ui == "150x66" && size == "130x45"));
        i.cols = size == "108x43" ? 108 : 130;
        i.rows = size == "108x43" ? 43 : 45;
        CHECK(i == s.frame.info && pose == s.frame.pose);
        CHECK(version == 4 && s.frame.profile == 4 && accents == "true" && s.frame.accents);
        CHECK(font == "curses_640x300" && palette == "classic");
        CHECK(pos ==
              Coord{local.x + 48 * (region.x - 159), local.y + 48 * (region.y - 684), local.z});
        CHECK(s.frame.origin == Coord{pos.x + 48 * 159 - 24, pos.y + 48 * 684 - 24, pos.z - 4});
        CHECK(forward == stepNames[sector(pose.yaw)]);
        CHECK(route.emplace(name, std::move(s)).second);
    }
    CHECK(route.size() == 138);
    return route;
}

void reference(const Route& route, const fs::path& dir, std::string set, std::string current,
               std::string previous) {
    const auto& s = route.at(current);
    const auto base = fs::path(FPP_REFERENCES) / set / previous;
    CHECK(readFile(dir / "shots" / (s.scene + ".scene")) == readFile(base.string() + ".scene"));
    CHECK(sameImage(s.frame, readFrame(readFile(base.string() + ".frame"))));
    std::cout << current << " = " << set << "/" << previous << " (scene, pose, origin, layers)\n";
}

void returns(const Route& route, const fs::path& dir) {
    int count = 0;
    auto compare = [&](std::string a, std::string b, int ticks = 0, bool panel = false) {
        const auto& first = route.at(a);
        const auto& last = route.at(b);
        CHECK(first.scene == last.scene && sameImage(first.frame, last.frame));
        CHECK(first.frame.info != last.frame.info);
        if (ticks >= 0) CHECK(last.tick - first.tick == ticks);
        if (panel) CHECK(last.frame.info.key.mapEpoch > first.frame.info.key.mapEpoch);
        ++count;
    };
    for (std::string suffix : {"", "-wide"}) {
        compare("gate" + suffix, "turn-360" + suffix);
        for (int a = 0; a <= 55; a += 5)
            compare("down-" + std::to_string(a) + suffix, "up-" + std::to_string(a) + suffix);
        CHECK(route.at("down-35" + suffix).below > route.at("down-45" + suffix).below);
        CHECK(route.at("down-45" + suffix).below > 0 && !route.at("down-60" + suffix).below);
    }
    compare("inventory-before", "inventory-return", 0, true);
    compare("door-opened", "door-return", 0, true);
    compare("talk-return", "aim-return", 0, true);
    for (int y = 65; y <= 68; ++y)
        compare("north-" + std::to_string(y), "back-" + std::to_string(y), -1);
    std::cout << count << " returns identical with new headers\n";

    // Conversation costs time. The door behind the player has closed even though
    // the south view remains identical. Looking north must use the new scene.
    const auto& a = route.at("talk-before");
    const auto& b = route.at("talk-return");
    CHECK(b.tick > a.tick && sameImage(a.frame, b.frame));
    auto scene = [&](std::string name) {
        return readFile(dir / "shots" / (route.at(name).scene + ".scene"));
    };
    CHECK(scene("talk-before") == scene("door-opened"));
    CHECK(scene("talk-return") == scene("exit-101") && scene("exit-101") == scene("door-closed"));
    CHECK(scene("talk-before") != scene("talk-return"));
    CHECK(sameImage(route.at("exit-101").frame, route.at("door-closed").frame));
    CHECK(!sameImage(route.at("exit-101").frame, route.at("door-opened").frame));
    for (auto name : {"approach", "hall", "gate", "gate-wide", "door-closed", "door-open",
                      "door-opened", "corridor"})
        reference(route, dir, "relief", name, name);
    reference(route, dir, "relief", "door-return", "door-opened-return");
    reference(route, dir, "relief", "exit-96", "field");
    for (auto a : {"90"s, "180"s, "270"s}) reference(route, dir, "camera", "turn-" + a, "gate-" + a);
    for (auto a : {"30"s, "45"s}) reference(route, dir, "camera", "down-" + a, "opening-" + a);
    reference(route, dir, "camera", "south-68", "corridor-180");
}

struct Picture {
    Coord origin;
    View view;
    Frames frames;
    GlyphFrame hard, plain;
};

Picture draw(const Sample& s, const fs::path& dir) {
    auto src = loadScene(dir / "shots" / (s.scene + ".scene"));
    const auto& f = s.frame;
    const auto& i = f.info;
    src.origin = f.origin;
    src.key = i.key;
    CHECK(src.player == Coord{24, 24, 4});
    auto p = classicProfile;
    p.camera.yaw = f.pose.yaw;
    p.camera.pitch = f.pose.pitch;
    const RenderScene scene(src, p.geometry);
    const View view(scene, p.camera, {i.cols, i.rows}, {i.viewRev, i.layoutRev});
    const ToneTable selected(p.ascii, classicFont, classicPalette);
    auto frames = render(scene, view, p.shading, selected);
    auto game = frames.glyphs;
    stampHeading(game, f.pose, src.origin.z + src.player.z);
    CHECK(presentable(game, i) && std::ranges::equal(game.samples(), f.glyphs));
    int below = 0;
    for (const auto& h : frames.hits.samples())
        below += h.kind == HitKind::surface && h.cell.z == src.player.z - 1;
    CHECK(below == s.below);

    // One switch at a time, before stamping the heading. Reuse the exact same rays and light.
    auto variant = [&](bool AsciiStyle::* option) {
        auto style = p.ascii;
        style.*option = false;
        return encode(frames.shaded, ToneTable(style, classicFont, classicPalette));
    };
    auto hard = variant(&AsciiStyle::smoothEdges);
    auto plain = variant(&AsciiStyle::hatching);
    return {f.origin, view, std::move(frames), std::move(hard), std::move(plain)};
}

bool stroke(Glyph g) {
    return std::string_view("|-/\\").find(char(g.code)) != std::string_view::npos;
}

double tone(Glyph g) {
    return brightness({char(g.code), g.fg}, classicFont, classicPalette);
}

double dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

// Project a world point onto the next grid using its actual ray basis. Adjacent
// cells usually sample slightly different points even on a stationary surface.
struct Tracking {
    int renders{}, edges{}, near{}, smoothSame{}, hardSame{}, details{}, sameHatch{};
    int exact{}, misplaced{};
    double delta{}, plainDelta{};

    void follow(const Picture& a, const Picture& b) {
        const auto [w, h, px, py] = b.view.viewport();
        const auto corner = b.view.ray(0, 0).direction;
        const auto forward = (corner + b.view.ray(w - 1, h - 1).direction) * .5;
        const auto dx = b.view.ray(1, 0).direction + corner * -1;
        const auto dy = b.view.ray(0, 1).direction + corner * -1;
        const Coord shift{a.origin.x - b.origin.x, a.origin.y - b.origin.y,
                          a.origin.z - b.origin.z};
        const Vec3 offset{double(shift.x), double(shift.y),
                          shift.z * classicProfile.geometry.levelHeight};
        const auto origin = a.view.eye() + offset + b.view.eye() * -1;
        std::vector<Hit> points;
        std::vector<Hatch> expected;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                const auto& hit = a.frames.hits.at(x, y);
                if (hit.kind != HitKind::surface) continue;
                const auto point = origin + a.view.ray(x, y).direction * hit.viewDepth;
                const double depth = dot(point, forward);
                if (depth < 1e-6) continue;
                int col = int(std::floor(w / 2. + dot(point, dx) / (depth * dot(dx, dx))));
                int row = int(std::floor(h / 2. + dot(point, dy) / (depth * dot(dy, dy))));
                if (col < 1 || col >= w - 1 || row < 1 || row >= h - 1) continue;
                const Coord cell{hit.cell.x + shift.x, hit.cell.y + shift.y, hit.cell.z + shift.z};
                auto sameFace = [&](int u, int v) {
                    const auto& other = b.frames.hits.at(u, v);
                    return other.kind == HitKind::surface && other.cell == cell &&
                           other.normal == hit.normal && other.part == hit.part &&
                           other.material == hit.material;
                };
                const auto g = a.frames.glyphs.at(x, y);
                if (stroke(g)) {
                    ++edges;
                    bool found = false, smooth = false, hard = false;
                    for (int v = row - 1; v <= row + 1; ++v)
                        for (int u = col - 1; u <= col + 1; ++u) {
                            const auto next = b.frames.glyphs.at(u, v);
                            if (!sameFace(u, v) || !stroke(next)) continue;
                            found = true;
                            smooth |= g.code == next.code;
                            hard |= a.hard.at(x, y).code == b.hard.at(u, v).code;
                        }
                    near += found;
                    smoothSame += smooth;
                    hardSame += hard;
                } else if (sameFace(col, row) && !stroke(b.frames.glyphs.at(col, row))) {
                    auto first = a.frames.shaded.at(x, y).hatch,
                         next = b.frames.shaded.at(col, row).hatch;
                    if (first == Hatch::plain || next == Hatch::plain) continue;
                    ++details;
                    sameHatch += first == next;
                    delta += std::abs(tone(g) - tone(b.frames.glyphs.at(col, row)));
                    plainDelta += std::abs(tone(a.plain.at(x, y)) - tone(b.plain.at(col, row)));
                    // A step moves the capture box. Test the original point (u,v)
                    // separately from the nearest pixel, within the detail range.
                    const double distance = std::sqrt(dot(point, point));
                    if (shift != Coord{} && distance < 6.5) {
                        auto& sample = points.emplace_back(hit);
                        sample.cell = cell;
                        sample.viewDepth = depth;
                        sample.distance = distance;
                        expected.push_back(first);
                    }
                }
            }
        }
        if (points.empty()) return;
        HitBuffer probes({{}, 0, 0, int(points.size()), 1});
        for (int k = 0; k < int(points.size()); ++k) probes.at(k, 0) = points[k];
        auto p = classicProfile.shading;
        p.contact = 0; // the probe list has no spatial neighbours
        auto sample = [&](Coord origin) {
            return shade(probes, p,
                         {origin, 4, b.view.eye(), classicProfile.geometry.levelHeight,
                          classicProfile.geometry.frame});
        };
        const auto anchored = sample(b.origin);
        const auto wrong = sample(a.origin); // positive control: forget to move the origin
        for (std::size_t k = 0; k < expected.size(); ++k) {
            CHECK(anchored.samples()[k].hatch == expected[k]);
            misplaced += wrong.samples()[k].hatch != expected[k];
            ++exact;
        }
    }
};

void sequences(const Route& route, const fs::path& dir, std::ostream& report, std::ofstream& mask) {
    std::set<std::string> seen;
    int cells = 0, renders = 0;
    auto read = [&](const std::string& name) {
        const auto& s = route.at(name);
        if (seen.insert(name).second) cells += int(s.frame.glyphs.size());
        auto p = draw(s, dir);
        for (std::size_t k = 0; k < p.frames.hits.samples().size(); ++k) {
            const auto& h = p.frames.hits.samples()[k];
            const auto g = p.frames.glyphs.samples()[k];
            CHECK((h.kind == HitKind::unknown) == (g.code == ' '));
            CHECK(stroke(g) == stroke(p.hard.samples()[k]));
            CHECK(stroke(g) == stroke(p.plain.samples()[k]));
            if (mask.is_open() && name.starts_with("down-") && h.kind == HitKind::surface &&
                h.cell.z == 3)
                mask << name << ',' << k << '\n';
        }
        return p;
    };
    report << "sequence,transitions,renders,edges,near,smoothSame,hardSame,details,sameHatch,"
              "meanDelta,noHatchDelta,exact,misplaced\n";
    auto series = [&](const std::string& title, const std::vector<std::string>& names) {
        Tracking t;
        std::optional<Picture> previous;
        const Sample* last = nullptr;
        for (const auto& name : names) {
            const auto& s = route.at(name);
            auto picture = read(name);
            if (last) {
                CHECK(s.frame.info.cols == last->frame.info.cols &&
                      s.frame.info.rows == last->frame.info.rows);
                const int n = s.renders - last->renders;
                CHECK(n > 0 && n == s.drawn - last->drawn);
                t.renders += n;
                if (s.frame.origin == last->frame.origin) {
                    CHECK(s.tick == last->tick &&
                          s.frame.info.viewRev == last->frame.info.viewRev + 1);
                    CHECK(s.frame.info.key == last->frame.info.key);
                } else {
                    CHECK(s.tick > last->tick && s.frame.pose == last->frame.pose);
                }
                t.follow(*previous, picture);
            }
            previous = std::move(picture);
            last = &s;
        }
        renders += t.renders;
        CHECK(t.details && t.edges);
        if (route.at(names[0]).frame.origin != route.at(names[1]).frame.origin)
            CHECK(t.exact && t.misplaced);
        report << title << ',' << names.size() - 1 << ',' << t.renders << ',' << t.edges << ','
               << t.near << ',' << t.smoothSame << ',' << t.hardSame << ',' << t.details << ','
               << t.sameHatch << ',' << t.delta / t.details << ',' << t.plainDelta / t.details
               << ',' << t.exact << ',' << t.misplaced << '\n';
    };
    series("walk", {"walk-106", "walk-105", "walk-104", "approach", "hall", "gate"});
    for (std::string suffix : {"", "-wide"}) {
        std::vector<std::string> turns{"gate" + suffix}, tilt;
        for (int a = 15; a <= 360; a += 15) {
            auto name = "turn-" + std::to_string(a) + suffix;
            CHECK(route.at(name).frame.pose == Pose{a % 360, 0});
            turns.push_back(name);
        }
        for (int a = 0; a <= 120; a += 5) {
            int pitch = a <= 60 ? a : 120 - a;
            auto name = (a <= 60 ? "down-" : "up-") + std::to_string(pitch) + suffix;
            CHECK(route.at(name).frame.pose == Pose{270, -pitch});
            tilt.push_back(name);
        }
        series("turn" + suffix, turns);
        series("tilt" + suffix, tilt);
    }
    series("exit", {"exit-101", "exit-100", "exit-99", "exit-98", "exit-97", "exit-96"});
    series("south", {"south-61", "south-62", "south-63", "south-64", "south-65", "south-66",
                     "south-67", "south-68"});
    series("north", {"north-68", "north-67", "north-66", "north-65", "north-64", "back-65",
                     "back-66", "back-67", "back-68"});
    for (const auto& [name, s] : route)
        if (!seen.contains(name)) read(name);
    std::cout << seen.size() << " frames, " << cells << " cells, " << renders
              << " renders between samples, no native fallback within sequences\n";
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2 && argc != 3)
        throw std::invalid_argument("usage: fpp_motion CAPTURES [REPORT_DIR]");
    const fs::path dir = argv[1];
    const auto route = load(dir);
    returns(route, dir);
    std::ofstream report, mask;
    if (argc == 3) {
        const fs::path output = argv[2];
        fs::create_directories(output);
        report.exceptions(std::ios::badbit | std::ios::failbit);
        mask.exceptions(std::ios::badbit | std::ios::failbit);
        report.open(output / "tracking.csv");
        mask.open(output / "below.csv");
        mask << "name,cell\n";
    }
    sequences(route, dir, argc == 3 ? report : std::cout, mask);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
