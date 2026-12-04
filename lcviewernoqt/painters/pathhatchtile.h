#pragma once
#include "pathfill.h"
#include "pathrecordinglimits.h"
#include "renderlimits.h"
#include "pathstroke.h"
#include <array>
#include <cstddef>
#include <vector>

namespace lc { namespace objects { struct Pattern; } }
namespace lc { namespace viewer { namespace render {
// Captures finite owned pattern geometry; repetition, clipping and caching are
// performed only by preparation.
struct HatchTile {
    Point minimum{}, maximum{}; // tight ink bounds
    Point period{};             // origin-anchored cell extent
    PaintState state;
    std::vector<PathCommand> commands;
};
HatchTile recordHatchTile(const lc::objects::Pattern& pattern, const PaintState& state = {},
                          RecordingLimits limits = {});
struct TiledHatchLimits {
    StrokeLimits geometry;
    std::size_t cells = 65536, instances = MaxFrameElements;
};
struct PreparedTiledHatch {
    PreparedFill mask;
    // Union ink before clipping its coverage to the mask and applying color.
    PreparedStroke ink;
    std::size_t cells = 0, instances = 0, visited = 0;
    double positionBound = 0;
};
PreparedTiledHatch prepareTiledHatch(const PathCommand& boundary, const HatchTile& tile,
    double scale = 1, double angle = 0, FillRule rule = FillRule::EvenOdd,
    StrokeStyle style = {}, TiledHatchLimits limits = {}, double inputPositionBound = 0);
}}}
