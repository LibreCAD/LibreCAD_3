#pragma once
#include "pathrecorder.h"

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
    std::size_t visited = 0;
};

// Split at stop planes so linear vertex interpolation reproduces the gradient.
// Geometry and work are bounded; failure returns no partial mesh.
GradientMesh prepareGradientFill(const PreparedFill& fill, GradientMeshLimits limits = {});
}}}
