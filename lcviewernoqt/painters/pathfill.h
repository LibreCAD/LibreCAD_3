#pragma once
#include "pathcommand.h"
#include "pathgradient.h"
#include "renderlimits.h"

namespace lc { namespace viewer { namespace render {
enum class FillRule { EvenOdd, NonZero };
struct FillLimits {
    std::size_t vertices = MaxFrameElements, work = 4*MaxFrameElements;
};
struct PreparedFill {
    PaintState state;
    FillRule rule = FillRule::EvenOdd;
    // Disjoint bands still require shared-boundary coverage to resolve once.
    std::vector<std::array<Point,3>> triangles; // disjoint interiors; resolve coverage once per fill
    Point minimum{}, maximum{};
    double positionBound = 0;
    std::size_t visited = 0;
    bool hasGradient = false;
    LinearGradient gradient;
};
// Implicitly closes contours; unsupported crossing/touching topology fails closed.
PreparedFill prepareFill(const PathCommand& command, FillRule rule = FillRule::EvenOdd,
                         FillLimits limits = {}, double inputPositionBound = 0);
// The gradient overload owns a validated snapshot in the result.
PreparedFill prepareFill(const PathCommand& command, FillRule rule, FillLimits limits,
                         const LinearGradient& gradient, double inputPositionBound = 0);
std::vector<PreparedFill> prepareFills(const std::vector<PathCommand>& commands,
                                       FillRule rule = FillRule::EvenOdd, FillLimits limits = {});
}}}
