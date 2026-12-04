#pragma once
#include "pathgradient.h"
#include "regiongeometry.h"

namespace lc { namespace viewer { namespace render {
PreparedGradientFill prepareRegionGradientFill(const RecordedRegion& region, const LinearGradient& gradient,
    FillRule rule = FillRule::EvenOdd, FillLimits limits = {});
PreparedGradientFill prepareRegionGradientFill(const lc::geo::Region& region, const LinearGradient& gradient,
    const PaintState& state = {}, FillRule rule = FillRule::EvenOdd, FillLimits limits = {});
}}}
