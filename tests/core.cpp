#include "check.h"
#include "adapter/df53/capture.h"
#include "core/scene/io.h"

#include <filesystem>
#include <fstream>
#include <sstream>

using namespace fpp;

static void layout() {
    VisibleScene scene({49, 49, 9});
    scene.at({15, 16, 1}) = {Shape::wall, Material::stone};
    CHECK(scene.at({16, 15, 1}).shape == Shape::unknown);
    CHECK(scene.index({15, 16, 1}) == (49 + 16) * 49 + 15);
    CHECK(!scene.contains({-1, 0, 0}) && !scene.contains({0, 49, 0}) && !scene.contains({0, 0, 9}));
    rejects<std::out_of_range>([&] { scene.at({49, 0, 0}); });
    rejects<std::invalid_argument>([] { VisibleScene invalid({-1, 2, 3}); });
}

// The plugin reuses a frame only for the same map, actor, window and visible content.
static void content() {
    VisibleScene a({3, 3, 2});
    a.key = {1, {2, 3, 4}, 5, 6};
    a.origin = {10, 20, 30};
    a.player = {1, 1, 0};
    a.at({1, 1, 0}) = {Shape::floor, Material::stone};
    a.doors.push_back({{1, 1, 0}, DoorAxis::x, true});
    auto b = a;
    ++b.key.captureSeq;
    CHECK(a.sameContent(b) && !(a == b));
    std::vector<VisibleScene> other(8, a);
    ++other[0].key.mapEpoch;
    ++other[1].key.region.y;
    ++other[2].key.playerId;
    ++other[3].origin.x;
    other[4].player = {2, 1, 0};
    other[5].at({0, 0, 1}) = {Shape::wall, Material::stone};
    other[6].doors.front().closed = false;
    other[7].doors.clear();
    for (const auto& scene : other) CHECK(!a.sameContent(scene) && !scene.sameContent(a));
    CHECK(!a.sameContent(VisibleScene({3, 3, 1})));
}

static void perception() {
    // Measured controls from saves A and B, dig as a numeric value.
    CHECK(df53::visible(false, true, 1));   // illuminated floor
    CHECK(df53::visible(false, true, 3));   // closed door
    CHECK(!df53::visible(true, false, 1));  // line of sight in darkness
    CHECK(!df53::visible(false, false, 2)); // remembered furniture
    CHECK(!df53::visible(false, false, 4)); // remembered object
    CHECK(!df53::visible(false, false, 0)); // remembered terrain
    for (unsigned dig = 0; dig < 8; ++dig) {
        CHECK(!df53::visible(true, true, dig));
        CHECK(!df53::visible(false, false, dig));
        CHECK(df53::visible(false, true, dig) == bool(dig & 1));
    }
}

struct Block {
    struct Designation {
        struct {
            bool hidden = true, pile = false;
            unsigned dig = 0;
        } bits;
    } designation[16][16];
    df53::Tile content[16][16];
};

static void capture() {
    Block blocks[2][2]{};
    auto getBlock = [&](int bx, int by, int z) -> Block* {
        CHECK(bx >= 0 && by >= 0 && bx < 2 && by < 2 && z == 0);
        if (bx == 1 && by == 1) return nullptr;
        return &blocks[bx][by];
    };
    int reads = 0;
    auto read = [&](const Block& block, Coord p) {
        CHECK(p.x < 30 && p.y < 31 && p.z == 0);
        ++reads;
        return block.content[p.x & 15][p.y & 15];
    };
    auto set = [&](int x, int y, Shape shape) {
        auto& b = blocks[x / 16][y / 16];
        b.designation[x % 16][y % 16].bits = {false, true, 1};
        b.content[x % 16][y % 16].terrain = {shape, Material::stone};
    };
    set(15, 16, Shape::wall);
    set(16, 15, Shape::floor);
    set(30, 10, Shape::wall); // past the map edge in a partial block
    set(10, 31, Shape::wall);
    df53::Session state;
    auto take = [&] { return state.capture({15, 15, 0}, {30, 31, 1}, getBlock, read); };
    rejects<std::logic_error>(take);
    state.observe({7, 8, 9}, 121);
    auto a = take();
    CHECK(reads == 2 && a.player == Coord{24, 24, 4} && a.origin == Coord{-9, -9, -4});
    CHECK(a.at({24, 25, 4}).shape == Shape::wall && a.at({25, 24, 4}).shape == Shape::floor);
    CHECK(a.at({25, 25, 4}) == Cell{} && a.at({8, 9, 4}) == Cell{} && a.at({24, 24, 3}) == Cell{});
    blocks[0][0].content[2][1] = {{Shape::floor, Material::wood}, true};
    auto b = take();
    CHECK(reads == 4 && a.key.captureSeq + 1 == b.key.captureSeq);
    a.key.captureSeq = b.key.captureSeq;
    CHECK(a == b);
    state.observe({7, 8, 9}, 122);
    auto c = take();
    CHECK(c.key.playerId != a.key.playerId && c.key.mapEpoch == a.key.mapEpoch);
    state.observe({7, 9, 9}, 122);
    auto d = take();
    CHECK(d.key.mapEpoch > c.key.mapEpoch);
    state.reset();
    rejects<std::logic_error>(take);
    state.observe({7, 9, 9}, 122);
    CHECK(take().key.mapEpoch > d.key.mapEpoch);

    set(8, 7, Shape::wall);
    set(8, 9, Shape::wall);
    set(8, 8, Shape::floor);
    auto& gate = blocks[0][0];
    gate.content[8][8].closed = true;
    CHECK(take().at({17, 17, 4}) == Cell{}); // unconfirmed obstacle
    gate.designation[8][8].bits.dig = 3;
    CHECK(take().doors == std::vector<Door>{{{17, 17, 4}, DoorAxis::x, true}});
    gate.designation[8][8].bits.dig = 1;
    gate.content[8][8].closed = false;
    CHECK(take().doors == std::vector<Door>{{{17, 17, 4}, DoorAxis::x, false}});
    auto opened = take();
    state.pauseForPanel();
    state.pauseForPanel();
    rejects<std::logic_error>(take);
    state.observe({7, 9, 9}, 122);
    auto resumed = take();
    CHECK(resumed.key.mapEpoch == opened.key.mapEpoch + 1);
    CHECK(resumed.key.captureSeq > opened.key.captureSeq && resumed.doors == opened.doors);
    // Door recognition never substitutes for the current visibility test.
    state.pauseForPanel();
    gate.designation[8][8].bits.pile = false;
    state.observe({7, 9, 9}, 122);
    auto lost = take();
    CHECK(lost.doors.empty() && lost.at({17, 17, 4}) == Cell{});
    gate.designation[8][8].bits.pile = true;
    CHECK(take().doors.empty());
    gate.designation[8][8].bits.dig = 3;
    CHECK(take().doors.size() == 1);
    gate.designation[8][8].bits.dig = 1;
    state.pauseForPanel();
    state.observe({7, 9, 9}, 123);
    CHECK(take().doors.empty());
    gate.designation[8][8].bits.dig = 3;
    gate.designation[8][9].bits.hidden = true;
    CHECK(take().at({17, 17, 4}) == Cell{}); // unknown neighbour, no inferred orientation
}

static void fixtures(const std::filesystem::path& dir) {
    for (auto name : {"closed.scene", "open.scene", "hills.scene"}) {
        std::ifstream file(dir / name);
        auto scene = readScene(file);
        CHECK(scene.extent() == Coord{49, 49, 9} && scene.player == Coord{24, 24, 4});
        CHECK(scene.at(scene.player).shape == Shape::floor);
        if (std::string(name) == "closed.scene") {
            CHECK(scene.doors.at(0) == Door{{23, 24, 4}, DoorAxis::x, true});
            CHECK(scene.at({21, 24, 4}) == Cell{});
        } else if (std::string(name) == "open.scene") {
            CHECK(scene.doors.at(0) == Door{{24, 24, 4}, DoorAxis::x, false});
            CHECK(scene.at({22, 24, 4}).shape == Shape::floor);
            CHECK(scene.at({23, 24, 4}) == Cell{}); // cabinet, not a supported surface
        } else
            CHECK(scene.doors.empty());
        auto local = scene;
        scene.key = {21, {10, 9, 8}, 123456, 123};
        scene.origin = {42, 42, 42};
        std::stringstream stream;
        writeScene(stream, scene);
        CHECK(readScene(stream) == local);
    }
    for (auto bad : {"FPP1 1 1 1 0 0 0", "FPP1 1 1 1 0 0 0 D 0 0 0 0 0 END",
                     "FPP1 1 1 1 0 0 0 C 0 0 0 59 0 END", "FPP1 50 1 1 0 0 0 END"}) {
        std::istringstream input(bad);
        rejects<std::runtime_error>([&] { readScene(input); });
    }
}

int main(int argc, char** argv) {
    CHECK(argc == 2);
    layout();
    content();
    perception();
    capture();
    fixtures(argv[1]);
}
