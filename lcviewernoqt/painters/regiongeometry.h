#pragma once
#include "pathhatchtile.h"
#include "pathrecordinglimits.h"
#include "renderlimits.h"

namespace lc { namespace geo { class Region; } }
namespace lc { namespace viewer { namespace render {
struct RegionLimits {
    RecordingLimits recording;
    std::size_t work = 4*MaxFrameElements;
    double joinError = 1.0/64; // maximum certified roundoff join, not endpoint snapping
};
struct RecordedRegion {
    PathCommand boundary;
    double positionBound = 0;
    std::size_t visited = 0; // work already charged during recording
};
// Reorders or reverses only uniquely connected roundoff-close edges. Real gaps,
// branches and disjoint cycles fail; curves and first-edge winding are retained.
RecordedRegion recordRegion(const lc::geo::Region& region, const PaintState& state = {},
                            RegionLimits limits = {});
PreparedFill prepareRegionFill(const RecordedRegion& region, FillRule rule = FillRule::EvenOdd,
                               FillLimits limits = {});
PreparedFill prepareRegionFill(const RecordedRegion& region, FillRule rule, FillLimits limits,
                               const LinearGradient& gradient);
PreparedFill prepareRegionFill(const lc::geo::Region& region, const PaintState& state = {},
                               FillRule rule = FillRule::EvenOdd, FillLimits limits = {});
PreparedFill prepareRegionFill(const lc::geo::Region& region, const PaintState& state,
                               FillRule rule, FillLimits limits, const LinearGradient& gradient);
PreparedTiledHatch prepareRegionHatch(const RecordedRegion& region, const HatchTile& tile,
    double scale = 1, double angle = 0, FillRule rule = FillRule::EvenOdd,
    StrokeStyle style = {}, TiledHatchLimits limits = {});
PreparedTiledHatch prepareRegionHatch(const lc::geo::Region& region, const HatchTile& tile,
    double scale = 1, double angle = 0, FillRule rule = FillRule::EvenOdd,
    StrokeStyle style = {}, TiledHatchLimits limits = {});
}}}
