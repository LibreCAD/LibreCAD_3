#pragma once
#include "pathfill.h"
#include "pathrecordinglimits.h"
#include "renderlimits.h"
#include "pathstroke.h"

namespace lc { namespace objects { struct Pattern; } }
namespace lc { namespace viewer { namespace render {
struct HatchFamily {
    // Model-space line family; scale multiplies origin and spacing.
    Point origin{};
    double angle = 0, spacing = 1;
};
struct HatchLimits {
    FillLimits fill;
    std::size_t lines = 65536, segments = MaxFrameElements;
};
struct PreparedHatch {
    PreparedFill mask;
    // Centerlines extend beyond the mask; clip their coverage to the mask.
    std::vector<std::array<Point,2>> segments;
    std::size_t visited = 0;
};
PreparedHatch prepareHatch(const PathCommand& boundary, const std::vector<HatchFamily>& families,
                           double scale = 1, FillRule rule = FillRule::EvenOdd, HatchLimits limits = {});

// Pattern entities are captured as finite owned geometry, without repeating,
// clipping, executing, or caching the tile.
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
    PreparedStroke ink;
    // Union ink before clipping its coverage to the mask and applying color.
    std::size_t cells = 0, instances = 0, visited = 0;
    double positionBound = 0;
};
PreparedTiledHatch prepareTiledHatch(const PathCommand& boundary, const HatchTile& tile,
    double scale = 1, double angle = 0, FillRule rule = FillRule::EvenOdd,
    StrokeStyle style = {}, TiledHatchLimits limits = {}, double inputPositionBound = 0);
}}}
