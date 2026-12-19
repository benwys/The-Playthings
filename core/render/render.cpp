#include "render.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace fpp {

namespace {
using Clock = std::chrono::steady_clock;
double since(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}
} // namespace

Frames render(const RenderScene& scene, const View& view, const ShadingProfile& shading,
              const ToneTable& tones, StageTimes* times) {
    StageTimes local;
    auto& t = times ? *times : local;
    auto start = Clock::now();
    auto hits = traceFrame(scene, view);
    t.trace = since(start);
    start = Clock::now();
    auto shaded = shade(hits, shading,
                        {scene.origin, scene.player.z, view.eye(), scene.geometry.levelHeight,
                         scene.geometry.frame});
    t.shade = since(start);
    start = Clock::now();
    auto glyphs = encode(shaded, tones);
    t.encode = since(start);
    return {std::move(hits), std::move(shaded), std::move(glyphs)};
}

bool presentable(const GlyphFrame& frame, const FrameInfo& expected) {
    return frame.info() == expected && std::ranges::all_of(frame.samples(), [](Glyph g) {
               return g.code >= 32 && g.code <= 126 && g.fg < 16 && g.bg < 8;
           });
}

} // namespace fpp
