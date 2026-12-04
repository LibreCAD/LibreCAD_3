#include "regiongradient.h"
#include <stdexcept>

namespace lc { namespace viewer { namespace render {
namespace {
void chargeRegion(const RecordedRegion& region, FillLimits& limits) {
    if (limits.vertices > MaxFrameElements || limits.work > 4*MaxFrameElements)
        throw std::invalid_argument("invalid-limits");
    if (region.visited > limits.work) throw std::invalid_argument("region-work-limit");
    limits.work -= region.visited;
}
}

PreparedGradientFill prepareRegionGradientFill(const RecordedRegion& region, const LinearGradient& gradient,
                                                 FillRule rule, FillLimits limits) {
    chargeRegion(region, limits);
    auto fill = prepareGradientFill(region.boundary, gradient, rule, limits, region.positionBound);
    fill.fill.visited += region.visited;
    return fill;
}

PreparedGradientFill prepareRegionGradientFill(const lc::geo::Region& region, const LinearGradient& gradient,
                                                 const PaintState& state, FillRule rule, FillLimits limits) {
    RegionLimits recording;
    recording.recording.elements = limits.vertices;
    recording.work = limits.work;
    return prepareRegionGradientFill(recordRegion(region, state, recording), gradient, rule, limits);
}
}}}
