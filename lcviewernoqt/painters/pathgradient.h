#pragma once
#include "pathfill.h"
#include "renderlimits.h"
#include <array>
#include <cstddef>
#include <vector>

namespace lc { namespace viewer { namespace render {
struct GradientStop { double offset = 0; std::array<double,4> rgba{{0,0,0,1}}; };
struct LinearGradient { Point start{}, end{}; std::vector<GradientStop> stops; }; // physical axis, straight SDR channels
LinearGradient prepareLinearGradient(const LinearGradient& gradient, std::size_t stopLimit = 1024);
std::array<double,4> sampleGradient(const LinearGradient& prepared, Point physicalPoint);

struct PreparedGradientFill {
    PreparedFill fill;
    LinearGradient gradient;
};
// Owns a validated gradient snapshot and charges its preparation to the fill work budget.
PreparedGradientFill prepareGradientFill(const PathCommand& command, const LinearGradient& gradient,
    FillRule rule = FillRule::EvenOdd, FillLimits limits = {}, double inputPositionBound = 0);

struct GradientVertex {
    Point point;
    std::array<double,4> rgba; // straight channels, before RHI interpolation
};
using GradientTriangle = std::array<GradientVertex,3>;
struct GradientMeshLimits {
    std::size_t vertices = MaxFrameElements, work = MaxFrameElements;
};
struct GradientMesh {
    std::vector<GradientTriangle> triangles; // disjoint interiors
    double positionBound = 0; // clipping error, excluding the fill's bound
};

// Split at stop planes so linear vertex interpolation reproduces the gradient.
// Geometry and work are bounded; failure returns no partial mesh.
GradientMesh prepareGradientMesh(const PreparedGradientFill& fill, GradientMeshLimits limits = {});
}}}
