#pragma once
#include "pathfill.h"
#include "renderlimits.h"
#include <cstddef>
#include <vector>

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
}}}
