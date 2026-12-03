#pragma once
#include "pathpoint.h"
#include "renderlimits.h"
#include <array>
#include <cstddef>
#include <vector>

namespace lc { namespace viewer { namespace render {
struct PreparedFill;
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
GradientMesh prepareGradientFill(const PreparedFill& fill, GradientMeshLimits limits = {});
}}}
