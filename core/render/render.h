#pragma once

#include "core/ascii/ascii.h"

namespace fpp {

struct Frames {
    HitBuffer hits;
    ShadedFrame shaded;
    GlyphFrame glyphs;
};

// Wall-clock milliseconds of the three stages, filled only when requested.
struct StageTimes {
    double trace{}, shade{}, encode{};
};

// The one rendering path for the replayer and the plugin. All stages keep view.info().
Frames render(const RenderScene& scene, const View& view, const ShadingProfile& shading,
              const ToneTable& tones, StageTimes* times = nullptr);

// Draw only a frame made for this scene key, both revisions and the rectangle, with
// printable ASCII and valid DF colour indices in every cell.
bool presentable(const GlyphFrame& frame, const FrameInfo& expected);

} // namespace fpp
