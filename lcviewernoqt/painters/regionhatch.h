#pragma once
#include "pathhatchtile.h"
#include "regiongeometry.h"

namespace lc { namespace viewer { namespace render {
PreparedTiledHatch prepareRegionHatch(const RecordedRegion& region, const HatchTile& tile,
    double scale = 1, double angle = 0, FillRule rule = FillRule::EvenOdd,
    StrokeStyle style = {}, TiledHatchLimits limits = {});
PreparedTiledHatch prepareRegionHatch(const lc::geo::Region& region, const HatchTile& tile,
    double scale = 1, double angle = 0, FillRule rule = FillRule::EvenOdd,
    StrokeStyle style = {}, TiledHatchLimits limits = {});
}}}
