#include "adapter/df53/map.h"
#include "core/control/control.h"
#include "core/profile.h"
#include "core/render/render.h"
#include "core/scene/io.h"
#include "PluginManager.h"
#include "VTableInterpose.h"
#include "modules/Gui.h"
#include "modules/Maps.h"
#include "modules/Screen.h"
#include "modules/Units.h"
#include "modules/World.h"

#include "df/adventurest.h"
#include "df/enabler.h"
#include "df/gamest.h"
#include "df/global_objects.h"
#include "df/graphic.h"
#include "df/interface_key.h"
#include "df/interfacest.h"
#include "df/unit.h"
#include "df/viewscreen_dungeonmodest.h"
#include "df/world.h"

#include <dlfcn.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

using namespace DFHack;

DFHACK_PLUGIN("fpp");
DFHACK_PLUGIN_IS_ENABLED(enabled);
REQUIRE_GLOBAL(adventure);
REQUIRE_GLOBAL(enabler);
REQUIRE_GLOBAL(game);
REQUIRE_GLOBAL(gamemode);
REQUIRE_GLOBAL_NO_USE(gametype);
REQUIRE_GLOBAL(gps);
REQUIRE_GLOBAL(gview);
REQUIRE_GLOBAL(world);

namespace {

using Clock = std::chrono::steady_clock;
using Key = df::interface_key;

double since(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

struct Bounds {
    int left, top, right, bottom; // inclusive
    int cols() const { return right - left + 1; }
    int rows() const { return bottom - top + 1; }
    bool contains(int x, int y) const { return x >= left && x <= right && y >= top && y <= bottom; }
    bool operator==(const Bounds&) const = default;
};

struct Context {
    df::coord pos;
    Bounds rect{};
    int actor = -1;     // DF unit id, never written into a scene
    bool input = false; // TAKING_INPUT, otherwise DF is resolving the last action
};

enum class Display { ascii, native, outline };

struct Counters {
    std::uint64_t feeds{}, renders{}, drawn{}, rendered{}, reused{}, refused{}, clicks{};
} counts;

// Everything that changes layoutRev: the rectangle, the cell size and the live palette.
struct Layout {
    Bounds rect{};
    int cellWidth{}, cellHeight{};
    fpp::Palette palette{};
    bool operator==(const Layout&) const = default;
};

// Milliseconds of the stages of the last render.
struct Times {
    double classify{}, capture{}, geometry{}, trace{}, shade{}, encode{}, pens{}, draw{};
};

// Classic v4. DF decides every step, the camera only follows the confirmed position.
fpp::VisualProfile profile = fpp::classicProfile;
Display display = Display::ascii;
bool suspended = false; // a click in the scene returned the native map until fpp toggle

struct Presenter {
    std::optional<Layout> layout;
    std::uint64_t layoutRev = 0, viewRev = 1;
    std::optional<fpp::ToneTable> tones;
    std::optional<fpp::VisibleScene> scene; // the first capture of the current content
    std::optional<fpp::GlyphFrame> frame;
    fpp::Pose framePose{}; // the pose the frame was rendered for
    std::unique_ptr<Screen::PenArray> pens;
    bool shown = false;            // the last render covered the rectangle with the frame
    const char* failure = nullptr; // why the last eligible render kept 2D
    Times times;                   // this render
    Times traced;                  // the last render that traced a new frame
    std::string error;

    void forget() {
        scene.reset();
        frame.reset();
        shown = false;
    }
} presenter;

// The camera of one adventurer. A different adventurer, disabling FPP or unloading the
// world starts facing north again. The latch keeps the original key of the last step
// that was turned, so its repeats cannot reach DF as native steps after FPP is lost.
struct Steering {
    fpp::Pose pose{};
    int actor = -1;
    std::optional<Key> latch;
    Clock::time_point latchTime{};
    std::uint64_t turns{}, steps{}, held{}, native{};
    const char* last = "none";

    void reset() {
        if (pose != fpp::Pose{}) ++presenter.viewRev;
        pose = {};
        actor = -1;
        latch.reset();
    }
} steering;

// DF repeats a held step at least every 150 ms by default (init.input.repeat_time).
constexpr auto latchWindow = std::chrono::milliseconds(400);

constexpr std::array<Key, 8> stepKeys{Key::A_MOVE_N, Key::A_MOVE_NE, Key::A_MOVE_E, Key::A_MOVE_SE,
                                      Key::A_MOVE_S, Key::A_MOVE_SW, Key::A_MOVE_W, Key::A_MOVE_NW};
constexpr std::array<Key, 4> lookKeys{Key::CUSTOM_CTRL_SHIFT_LEFT, Key::CUSTOM_CTRL_SHIFT_RIGHT,
                                      Key::CUSTOM_CTRL_SHIFT_UP, Key::CUSTOM_CTRL_SHIFT_DOWN};

// Macro state lives in file statics of g_src/enabler_input.cpp. Both exported member
// functions of libg_src_lib.so ignore `this`. Without them every step stays native.
struct Macros {
    using Query = bool (*)(void*);
    Query recording = nullptr, playing = nullptr;
    void resolve() {
        recording =
            reinterpret_cast<Query>(dlsym(RTLD_DEFAULT, "_ZN15enabler_inputst12is_recordingEv"));
        playing = reinterpret_cast<Query>(
            dlsym(RTLD_DEFAULT, "_ZN15enabler_inputst16is_macro_playingEv"));
    }
    bool available() const { return recording && playing; }
    bool active() const { return !available() || recording(enabler) || playing(enabler); }
} macros;

// Measurement of whole renders for `fpp bench`.
enum class BenchMode { off, live, full };
struct Sample {
    double period, native, plugin;
    Times times;
    int outcome; // 0 native picture, 1 frame reused, 2 frame rendered
};
struct Bench {
    bool active = false;
    BenchMode mode{};
    int warmup = 100, frames = 1000;
    std::vector<Sample> samples;
    std::optional<Clock::time_point> previous;
    std::string header, status = "idle";
} bench;

fpp::df53::Session session;
std::string captureStatus = "idle";

void forgetMap() {
    session.reset();
    presenter.forget();
    captureStatus = "idle";
}

void writeFile(const std::filesystem::path& path, const std::string& text) {
    const auto temporary = path.string() + ".tmp";
    std::ofstream out(temporary, std::ios::binary);
    out << text;
    out.close();
    if (!out) throw std::runtime_error("write failed");
    std::filesystem::rename(temporary, path);
}

// Header, characters, then foreground and background DF colour indices in hexadecimal.
// The map origin of the scene lets the replayer reproduce the surface patterns, the
// pose the camera and the heading label.
std::string frameText(const fpp::GlyphFrame& frame, const fpp::Coord& origin, fpp::Pose pose) {
    const auto& info = frame.info();
    std::string out = fmt::format(
        "FPPF 3 {} {} {} {} {} {} {} {} {} {} {} {} {}\n", info.cols, info.rows, info.key.mapEpoch,
        info.key.captureSeq, info.viewRev, info.layoutRev, origin.x, origin.y, origin.z,
        int(profile.ascii.accents), profile.version, pose.yaw, pose.pitch);
    for (int layer = 0; layer < 3; ++layer) {
        for (int row = 0; row < info.rows; ++row) {
            for (int col = 0; col < info.cols; ++col) {
                const auto g = frame.at(col, row);
                out += layer == 0 ? char(g.code) : "0123456789abcdef"[layer == 1 ? g.fg : g.bg];
            }
            out += '\n';
        }
    }
    return out;
}

// The scene and frame of this render when there is one. Otherwise a new capture.
void exportScene(const df::coord& pos, bool current) {
    try {
        const auto dir = Core::getInstance().getConfigPath();
        const bool shown = current && presenter.scene && presenter.frame;
        auto scene =
            shown ? *presenter.scene : fpp::df53::captureMap(session, {pos.x, pos.y, pos.z});
        std::ostringstream text;
        fpp::writeScene(text, scene);
        writeFile(dir / "fpp.scene", text.str());
        if (shown)
            writeFile(dir / "fpp.frame",
                      frameText(*presenter.frame, scene.origin, presenter.framePose));
        captureStatus = fmt::format("saved key={}/{} doors={} framed={}", scene.key.mapEpoch,
                                    scene.key.captureSeq, scene.doors.size(), shown);
    } catch (const std::exception& e) {
        captureStatus = fmt::format("failed ({})", e.what());
    }
}

// The adventure loop resolves an action over several ticks. The position changes only
// at its end, so the frame of the current position stays valid in these states.
bool resolving(df::adventure_game_loop_type state) {
    using L = df::adventure_game_loop_type;
    return state == L::ENTER || state == L::INITIAL_PROCESSING ||
           state == L::SUBSEQUENT_PROCESSING || state == L::MOVE_UNIT_PROCESSING ||
           state == L::FINAL_PROCESSING;
}

const char* classify(df::viewscreen_dungeonmodest* screen, Context& result) {
    if (!enabled) return "disabled";
    if (!screen || Gui::getCurViewscreen(false) != screen || Screen::isDismissed(screen) ||
        screen != adventure->dungeon_screen)
        return "screen";
    if (*gamemode != df::game_mode::ADVENTURE || !World::isAdventureMode()) return "mode";
    if (adventure->offload_timer > 0) return "offload";
    if (!world->status.popups.empty()) return "popup";
    if (gview->cur_textbox) return "text";
    if (adventure->menu != df::ui_advmode_menu::Default) return "menu";
    const auto state = adventure->player_control_state;
    const bool input = state == df::adventure_game_loop_type::TAKING_INPUT;
    if (adventure->tactical_mode || adventure->sleeping || !(input || resolving(state)))
        return "control";
    const auto& panels = game->main_interface.adventure;
    if (panels.abilities.open || panels.barter.open || panels.create.open ||
        panels.assume_identity.open)
        return "panel";
    if (panels.inventory.open && Maps::IsValid()) return "inventory";
    const auto focus = Gui::getFocusStrings(screen);
    // On leaving Inventory DF can keep Help alone for one more render.
    if (focus.size() == 1 && focus.front() == "dungeonmode/Help" && Maps::IsValid()) return "help";
    if (focus.size() != 1 || focus.front() != "dungeonmode/Default") return "focus";
    if (!Maps::IsValid()) return "map";
    auto* player = World::getAdventurer();
    if (!player || !Units::isActive(player) || !Units::isAlive(player) ||
        player->flags1.bits.caged || player->flags1.bits.on_ground ||
        player->flags1.bits.projectile || player->flags1.bits.rider ||
        !Maps::getTileBlock(player->pos))
        return "actor";

    const auto [w, h] = Screen::getWindowSize();
    const auto& v = world->viewport;
    if (Screen::inGraphicsMode() || gps->tile_pixel_x != 8 || gps->tile_pixel_y != 12 ||
        !((w == 128 && h == 64) || (w == 150 && h == 66)) || !v.adv_mode || v.min_x || v.min_y ||
        v.max_x != w || v.max_y != h || v.corner.z != player->pos.z)
        return "layout";
    result.pos = player->pos;
    result.actor = player->id;
    result.input = input;
    // The full Classic viewport includes the HUD. Leave room for both sidebars,
    // announcements above and the action bar below the map.
    result.rect = {10, 10, w - 11, h - 12};
    return nullptr;
}

void outline(const Context& context) {
    const auto [x0, y0, x1, y1] = context.rect;
    const auto& p = context.pos;
    const Screen::Pen horizontal('-', 11), vertical('|', 11);
    for (int x = x0; x <= x1; ++x) {
        Screen::paintTile(horizontal, x, y0);
        Screen::paintTile(horizontal, x, y1);
    }
    for (int y = y0 + 1; y < y1; ++y) {
        Screen::paintTile(vertical, x0, y);
        Screen::paintTile(vertical, x1, y);
    }
    Screen::paintString(Screen::Pen(' ', 11), x0 + 2, y0,
                        fmt::format(" XYZ {},{},{} ", p.x, p.y, p.z));
}

Layout currentLayout(const Context& context) {
    Layout layout{context.rect, gps->tile_pixel_x, gps->tile_pixel_y, {}};
    for (std::size_t i = 0; i < layout.palette.size(); ++i)
        layout.palette[i] = {gps->uccolor[i][0], gps->uccolor[i][1], gps->uccolor[i][2]};
    return layout;
}

// Capture, trace, shade and encode, then draw the complete rectangle. A frame is
// accepted only for the current scene key, both revisions and the rectangle.
const char* drawScene(const Context& context, bool paint) {
    const auto layout = currentLayout(context);
    if (presenter.layout != layout) {
        presenter.layout = layout;
        ++presenter.layoutRev;
        presenter.tones.reset();
        presenter.pens = std::make_unique<Screen::PenArray>(layout.rect.cols(), layout.rect.rows());
        presenter.frame.reset();
    }
    if (!presenter.tones) presenter.tones.emplace(profile.ascii, fpp::classicFont, layout.palette);
    if (bench.active && bench.mode == BenchMode::full) presenter.frame.reset();
    auto& times = presenter.times;
    auto start = Clock::now();
    auto next = fpp::df53::captureMap(session, {context.pos.x, context.pos.y, context.pos.z});
    // Surface patterns follow world tiles. Classic moves the local map 48 tiles per region step.
    next.origin.x += 48 * world->map.region_x;
    next.origin.y += 48 * world->map.region_y;
    // Identical content keeps the key of its first capture, so the frame stays valid.
    if (presenter.scene && presenter.scene->sameContent(next)) next.key = presenter.scene->key;
    presenter.scene = std::move(next);
    times.capture = since(start);

    const auto& rect = layout.rect;
    const fpp::FrameInfo expected{presenter.scene->key, presenter.viewRev, presenter.layoutRev,
                                  rect.cols(), rect.rows()};
    if (!presenter.frame || presenter.frame->info() != expected) {
        start = Clock::now();
        try {
            const fpp::RenderScene geometry(*presenter.scene, profile.geometry);
            auto camera = profile.camera;
            camera.yaw = steering.pose.yaw;
            camera.pitch = steering.pose.pitch;
            const fpp::View view(geometry, camera,
                                 {rect.cols(), rect.rows(), layout.cellWidth, layout.cellHeight},
                                 {presenter.viewRev, presenter.layoutRev});
            times.geometry = since(start);
            fpp::StageTimes stages;
            presenter.frame =
                fpp::render(geometry, view, profile.shading, *presenter.tones, &stages).glyphs;
            times.trace = stages.trace;
            times.shade = stages.shade;
            times.encode = stages.encode;
        } catch (const std::exception& e) {
            presenter.frame.reset();
            presenter.error = e.what();
            return "camera";
        }
        start = Clock::now();
        auto& frame = *presenter.frame;
        fpp::stampHeading(frame, steering.pose, context.pos.z);
        presenter.framePose = steering.pose;
        for (int row = 0; row < rect.rows(); ++row)
            for (int col = 0; col < rect.cols(); ++col) {
                const auto g = frame.at(col, row);
                presenter.pens->set_tile(col, row, Screen::Pen(char(g.code), g.fg, g.bg));
            }
        times.pens = since(start);
        presenter.traced = times;
        ++counts.rendered;
    } else {
        ++counts.reused;
    }
    if (!fpp::presentable(*presenter.frame, expected)) {
        ++counts.refused;
        presenter.frame.reset();
        return "frame";
    }
    if (paint) {
        start = Clock::now();
        presenter.pens->draw(rect.left, rect.top, rect.cols(), rect.rows());
        times.draw = since(start);
    }
    presenter.error.clear();
    return nullptr;
}

// Clear the first click in the scene before the adventure screen sees it, so the map
// below does not act on it. The native map returns and later clicks reach the game.
bool swallowClick() {
    if (!presenter.shown || !presenter.layout) return false;
    auto& e = *enabler;
    const bool button = e.mouse_lbut || e.mouse_rbut || e.mouse_mbut || e.mouse_lbut_down ||
                        e.mouse_rbut_down || e.mouse_mbut_down;
    if (!button || !presenter.layout->rect.contains(gps->mouse_x, gps->mouse_y)) return false;
    e.mouse_lbut = e.mouse_rbut = e.mouse_mbut = 0;
    e.mouse_lbut_down = e.mouse_rbut_down = e.mouse_mbut_down = 0;
    suspended = true;
    presenter.shown = false;
    ++counts.clicks;
    return true;
}

fpp::KeySet keySet(const std::set<Key>& input) {
    fpp::KeySet keys;
    for (const auto key : input) {
        if (const auto it = std::ranges::find(lookKeys, key); it != lookKeys.end()) {
            ++keys.looks;
            keys.look = fpp::Look(it - lookKeys.begin());
        } else if (const auto at = std::ranges::find(stepKeys, key); at != stepKeys.end()) {
            ++keys.steps;
            keys.step = fpp::Step(at - stepKeys.begin());
        } else {
            const std::string_view name = enum_item_key_str(key);
            if (name.starts_with("A_MOVE_") || name.starts_with("A_CARE_MOVE_"))
                ++keys.otherMoves;
            else
                ++keys.others;
        }
    }
    return keys;
}

// Camera keys turn the view without an action. One unambiguous planar step becomes the
// step relative to the camera. Returns the set for DF or nullptr when nothing remains.
std::set<Key>* steer(df::viewscreen_dungeonmodest* screen, std::set<Key>& input,
                     std::set<Key>& copy) {
    const auto keys = keySet(input);
    if (!keys.looks && !keys.steps) return &input;
    const auto now = Clock::now();
    if (steering.latch && now - steering.latchTime > latchWindow) steering.latch.reset();
    Context context;
    const bool eligible = !classify(screen, context);
    const auto original = keys.steps == 1 ? stepKeys[std::size_t(keys.step)] : Key::NONE;
    fpp::Situation situation;
    situation.engaged = eligible && display == Display::ascii && !suspended && presenter.shown &&
                        context.actor == steering.actor;
    situation.input = context.input;
    situation.macro = macros.active();
    situation.latched = steering.latch == original;
    switch (fpp::decide(keys, situation)) {
    case fpp::Decision::turn:
        // A key past the pitch limit is still a camera key, but the view stays valid.
        if (const auto next = fpp::turn(steering.pose, keys.look); next != steering.pose) {
            steering.pose = next;
            ++presenter.viewRev;
            Screen::invalidate();
        }
        ++steering.turns;
        steering.last = "turn";
        return nullptr;
    case fpp::Decision::steer: {
        const auto target = stepKeys[std::size_t(fpp::relative(keys.step, steering.pose.yaw))];
        copy = input;
        copy.erase(original);
        copy.insert(target);
        ++steering.steps;
        steering.last = "step";
        if (target != original) {
            steering.latch = original;
            steering.latchTime = now;
        }
        return &copy;
    }
    case fpp::Decision::hold:
        copy = input;
        copy.erase(original);
        ++steering.held;
        steering.last = situation.engaged ? "hold" : "latch";
        if (situation.latched) steering.latchTime = now;
        return &copy;
    case fpp::Decision::pass:
        break;
    }
    if (keys.steps == 1 && !keys.otherMoves && !keys.looks) {
        ++steering.native;
        steering.last = situation.engaged && situation.macro ? "macro" : "native";
    } else {
        steering.last = "pass";
    }
    return &input;
}

void present(df::viewscreen_dungeonmodest* screen) {
    Context context;
    presenter.failure = nullptr;
    const auto start = Clock::now();
    const char* reason = classify(screen, context);
    presenter.times.classify = since(start);
    if (reason) {
        if (std::string_view(reason) == "inventory" || std::string_view(reason) == "help") {
            session.pauseForPanel();
            presenter.forget();
            captureStatus = "idle";
        } else if (std::string_view(reason) != "control") {
            forgetMap();
        } else if (captureStatus == "pending") {
            captureStatus = "cancelled";
        }
        return;
    }
    fpp::df53::observeMap(session);
    // Another adventurer starts facing north.
    if (context.actor != steering.actor) {
        steering.reset();
        steering.actor = context.actor;
    }
    if (display == Display::outline) {
        // The diagnostic outline is drawn only while the adventurer takes input.
        if (!context.input) {
            presenter.failure = "control";
            if (captureStatus == "pending") captureStatus = "cancelled";
            return;
        }
        if (captureStatus == "pending") exportScene(context.pos, false);
        outline(context);
        ++counts.drawn;
        return;
    }
    if (suspended) return;
    // The native view keeps computing frames without drawing them.
    const bool paint = display == Display::ascii;
    presenter.failure = drawScene(context, paint);
    presenter.shown = paint && !presenter.failure;
    if (presenter.shown) ++counts.drawn;
    if (captureStatus == "pending") exportScene(context.pos, !presenter.failure);
}

void finishBench() {
    std::string out = bench.header + "\nframe,period,native,plugin,classify,capture,geometry,"
                                     "trace,shade,encode,pens,draw,outcome\n";
    for (std::size_t i = std::size_t(bench.warmup); i < bench.samples.size(); ++i) {
        const auto& s = bench.samples[i];
        const auto& t = s.times;
        out += fmt::format("{},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f},"
                           "{:.4f},{:.4f},{}\n",
                           i - std::size_t(bench.warmup), s.period, s.native, s.plugin, t.classify,
                           t.capture, t.geometry, t.trace, t.shade, t.encode, t.pens, t.draw,
                           s.outcome);
    }
    try {
        writeFile(Core::getInstance().getConfigPath() / "fpp-bench.csv", out);
        bench.status = fmt::format("saved {}", bench.frames);
    } catch (const std::exception& e) {
        bench.status = fmt::format("failed ({})", e.what());
    }
    bench.active = false;
    bench.samples.clear();
    bench.samples.shrink_to_fit();
}

void record(Clock::time_point start, Clock::time_point native, Clock::time_point end) {
    const auto ms = [](auto a, auto b) {
        return std::chrono::duration<double, std::milli>(b - a).count();
    };
    Sample sample{bench.previous ? ms(*bench.previous, start) : 0., ms(start, native),
                  ms(native, end), bench.mode == BenchMode::off ? Times{} : presenter.times, 0};
    if (presenter.shown) sample.outcome = presenter.times.trace > 0 ? 2 : 1;
    bench.previous = start;
    bench.samples.push_back(sample);
    if (int(bench.samples.size()) >= bench.warmup + bench.frames) finishBench();
}

const char* displayName() {
    return display == Display::ascii ? "ascii" : display == Display::native ? "native" : "outline";
}

struct DungeonHook : df::viewscreen_dungeonmodest {
    using interpose_base = df::viewscreen_dungeonmodest;

    DEFINE_VMETHOD_INTERPOSE(void, feed, (std::set<df::interface_key> * input)) {
        ++counts.feeds;
        if (swallowClick()) Screen::invalidate();
        std::set<Key> copy;
        auto* forward = input;
        try {
            forward = steer(this, *input, copy);
        } catch (...) {
            forward = input; // the controller never withholds input after a failure
        }
        // Exactly one call for the whole set, or none for a camera key.
        if (forward) INTERPOSE_NEXT(feed)(forward);
    }

    DEFINE_VMETHOD_INTERPOSE(void, render, (uint32_t curtick)) {
        const auto start = Clock::now();
        INTERPOSE_NEXT(render)(curtick);
        const auto native = Clock::now();
        ++counts.renders;
        presenter.shown = false;
        presenter.times = {};
        // Nothing may escape into DF. A failure leaves the native picture.
        if (!(bench.active && bench.mode == BenchMode::off)) {
            try {
                present(this);
            } catch (const std::exception& e) {
                presenter.forget();
                presenter.failure = "error";
                presenter.error = e.what();
            } catch (...) {
                presenter.forget();
                presenter.failure = "error";
                presenter.error = "unknown exception";
            }
        }
        if (bench.active) record(start, native, Clock::now());
    }
};

IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DungeonHook, feed, 0);
IMPLEMENT_VMETHOD_INTERPOSE_PRIO(DungeonHook, render, 0);

command_result setEnabled(bool enable) {
    if (enabled == enable) return CR_OK;
    if (enable) {
        if (!INTERPOSE_HOOK(DungeonHook, feed).apply()) return CR_FAILURE;
        if (!INTERPOSE_HOOK(DungeonHook, render).apply()) {
            INTERPOSE_HOOK(DungeonHook, feed).remove();
            return CR_FAILURE;
        }
    } else {
        INTERPOSE_HOOK(DungeonHook, render).remove();
        INTERPOSE_HOOK(DungeonHook, feed).remove();
        forgetMap();
        presenter.layout.reset();
        presenter.tones.reset();
        presenter.pens.reset();
        bench.active = false;
        bench.samples.clear();
    }
    enabled = enable;
    suspended = false;
    steering.reset();
    if (Gui::getCurViewscreen(false)) Screen::invalidate();
    return CR_OK;
}

void changeView() {
    ++presenter.viewRev;
    presenter.tones.reset(); // rebuilt for the new style with the same layout
    presenter.frame.reset();
    Screen::invalidate();
}

// The pose belongs to the current adventurer, so the next render keeps it.
void setPose(fpp::Pose pose) {
    pose = fpp::normalized(pose);
    if (auto* player = Maps::IsValid() ? World::getAdventurer() : nullptr)
        steering.actor = player->id;
    steering.latch.reset();
    if (pose == steering.pose) return;
    steering.pose = pose;
    ++presenter.viewRev;
    Screen::invalidate();
}

bool integer(const std::string& text, int& value) {
    try {
        std::size_t used = 0;
        value = std::stoi(text, &used);
        return used == text.size();
    } catch (const std::exception&) {
        return false;
    }
}

// Active units in the capture box, for the bench report only.
int unitsNear(const df::coord& p) {
    int count = 0;
    for (auto* unit : world->units.active)
        if (unit && Units::isActive(unit) && std::abs(unit->pos.x - p.x) <= 24 &&
            std::abs(unit->pos.y - p.y) <= 24 && std::abs(unit->pos.z - p.z) <= 4)
            ++count;
    return count;
}

command_result startBench(color_ostream& out, const std::vector<std::string>& args) {
    int frames = 0;
    if (args.size() != 3 || !integer(args[1], frames) || frames < 1 || frames > 100000 ||
        (args[2] != "off" && args[2] != "live" && args[2] != "full"))
        return CR_WRONG_USAGE;
    Context context;
    auto* screen = virtual_cast<df::viewscreen_dungeonmodest>(Gui::getCurViewscreen(false));
    if (const char* reason = classify(screen, context)) {
        out.printerr("Bench unavailable: {}\n", reason);
        return CR_FAILURE;
    }
    bench = {};
    bench.mode = args[2] == "off"    ? BenchMode::off
                 : args[2] == "live" ? BenchMode::live
                                     : BenchMode::full;
    bench.frames = frames;
    bench.samples.reserve(std::size_t(bench.warmup + frames));
    const auto size = Screen::getWindowSize();
    const auto& p = context.pos;
    bench.header = fmt::format(
        "# fpp bench mode={} warmup={} frames={} ui={}x{} frame={}x{} xyz={},{},{} yaw={} "
        "pitch={} profile={} units={}",
        args[2], bench.warmup, frames, size.x, size.y, context.rect.cols(), context.rect.rows(),
        p.x, p.y, p.z, steering.pose.yaw, steering.pose.pitch, profile.version, unitsNear(p));
    bench.status = "running";
    bench.active = true;
    Screen::invalidate();
    return CR_OK;
}

command_result command(color_ostream& out, std::vector<std::string>& args) {
    if (args.empty() || args.size() > 3) return CR_WRONG_USAGE;
    const auto& verb = args[0];
    if (verb == "bench") {
        if (const auto result = startBench(out, args); result != CR_OK) return result;
    } else if (verb == "camera") {
        int yaw = 0, pitch = 0;
        if (args.size() == 3 && integer(args[1], yaw) && integer(args[2], pitch))
            setPose({yaw, pitch});
        else if (args.size() == 2 && args[1] == "reset")
            setPose({});
        else if (args.size() != 1)
            return CR_WRONG_USAGE;
    } else if (args.size() == 3) {
        return CR_WRONG_USAGE;
    } else if (args.size() == 2) {
        if (verb == "view" && (args[1] == "ascii" || args[1] == "native" || args[1] == "outline")) {
            display = args[1] == "ascii"    ? Display::ascii
                      : args[1] == "native" ? Display::native
                                            : Display::outline;
            presenter.shown = false;
            Screen::invalidate();
        } else if (verb == "accents" && (args[1] == "on" || args[1] == "off")) {
            if (profile.ascii.accents != (args[1] == "on")) {
                profile.ascii.accents = args[1] == "on";
                changeView();
            }
        } else {
            return CR_WRONG_USAGE;
        }
    } else if (verb == "toggle") {
        if (enabled && suspended) {
            suspended = false;
            Screen::invalidate();
        } else if (setEnabled(!enabled) != CR_OK) {
            return CR_FAILURE;
        }
    } else if (verb == "off") {
        if (setEnabled(false) != CR_OK) return CR_FAILURE;
    } else if (verb != "status" && verb != "capture") {
        return CR_WRONG_USAGE;
    }

    Context context;
    auto* screen = virtual_cast<df::viewscreen_dungeonmodest>(Gui::getCurViewscreen(false));
    const char* gate = classify(screen, context);
    const char* reason = gate;
    if (!reason && suspended && display != Display::outline) reason = "mouse";
    if (!reason) reason = presenter.failure;
    if (verb == "capture") {
        if (gate) {
            out.printerr("Capture unavailable: {}\n", reason);
            return CR_FAILURE;
        }
        captureStatus = "pending";
        Screen::invalidate();
    }
    const auto size = Screen::getWindowSize();
    const char* mode = reason ? "2D" : display == Display::ascii ? "fpp" : displayName();
    out.print("fpp enabled={} map={} mode={} view={} reason={} ui={}x{}", enabled,
              adventure->offload_timer > 0 ? "offload"
              : Maps::IsValid()            ? "active"
                                           : "none",
              mode, displayName(), reason ? reason : "diagnostic", size.x, size.y);
    if (!gate) {
        const auto [x0, y0, x1, y1] = context.rect;
        out.print(" xyz={},{},{} rect={},{},{},{} input={}", context.pos.x, context.pos.y,
                  context.pos.z, x0, y0, x1, y1, context.input);
    }
    const auto& pose = steering.pose;
    out.print(" yaw={} pitch={} forward={} turns={} steps={} held={} native={} last={} "
              "macros={}",
              pose.yaw, pose.pitch, fpp::stepNames[std::size_t(fpp::sector(pose.yaw))],
              steering.turns, steering.steps, steering.held, steering.native, steering.last,
              macros.available() ? "ok" : "unavailable");
    out.print(" feeds={} renders={} drawn={} capture={}", counts.feeds, counts.renders,
              counts.drawn, captureStatus);
    if (const auto& f = presenter.frame) {
        const auto& i = f->info();
        out.print(" frame={}x{} epoch={} seq={} viewRev={} layoutRev={}", i.cols, i.rows,
                  i.key.mapEpoch, i.key.captureSeq, i.viewRev, i.layoutRev);
    }
    // Copy and drawing of the last render, the stages of the last traced frame.
    const auto& now = presenter.times;
    const auto& t = presenter.traced;
    out.print(" rendered={} reused={} refused={} clicks={} profile={} accents={} "
              "ms={:.3f}/{:.3f}/{:.3f} stages={:.3f}/{:.3f}/{:.3f}/{:.3f}/{:.3f} bench={}",
              counts.rendered, counts.reused, counts.refused, counts.clicks, profile.version,
              profile.ascii.accents, now.capture, t.geometry + t.trace + t.shade + t.encode,
              now.draw, t.geometry, t.trace, t.shade, t.encode, t.pens,
              bench.active ? fmt::format("running/{}", bench.samples.size()) : bench.status);
    if (!presenter.error.empty()) out.print(" error=\"{}\"", presenter.error);
    out.print("\n");
    return CR_OK;
}

} // namespace

DFhackCExport command_result plugin_init(color_ostream&, std::vector<PluginCommand>& commands) {
    macros.resolve();
    commands.emplace_back("fpp", "First-person ASCII view for Adventure Mode.", command, false,
                          false,
                          "fpp status|toggle|off|capture\nfpp view ascii|native|outline\n"
                          "fpp accents on|off\nfpp camera [reset | YAW PITCH]\n"
                          "fpp bench FRAMES off|live|full\n"
                          "Ctrl+Shift+Left/Right turns by 15 degrees, Ctrl+Shift+Up/Down tilts "
                          "by 5 degrees. Steps follow the camera.");
    return CR_OK;
}

DFhackCExport command_result plugin_enable(color_ostream&, bool enable) {
    return setEnabled(enable);
}

DFhackCExport command_result plugin_onstatechange(color_ostream&, state_change_event event) {
    if (event == SC_WORLD_LOADED || event == SC_WORLD_UNLOADED || event == SC_MAP_LOADED ||
        event == SC_MAP_UNLOADED || event == SC_VIEWSCREEN_CHANGED)
        forgetMap();
    if (event == SC_WORLD_LOADED || event == SC_WORLD_UNLOADED) steering.reset();
    return CR_OK;
}

DFhackCExport command_result plugin_shutdown(color_ostream&) {
    return setEnabled(false);
}
