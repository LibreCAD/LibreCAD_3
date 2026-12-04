#pragma once
#include "pathcommand.h"
#include "renderlimits.h"

namespace lc { namespace viewer { namespace render {
enum class FillRule { EvenOdd, NonZero };
struct FillLimits {
    std::size_t vertices = MaxFrameElements, work = 4*MaxFrameElements;
};
struct GradientStop { double offset = 0; std::array<double,4> rgba{{0,0,0,1}}; };
struct LinearGradient { Point start{}, end{}; std::vector<GradientStop> stops; }; // physical axis, straight SDR channels
LinearGradient prepareLinearGradient(const LinearGradient& gradient, std::size_t stopLimit = 1024);
std::array<double,4> sampleGradient(const LinearGradient& prepared, Point physicalPoint);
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
