#pragma once
#include "pathpoint.h"
#include "renderlimits.h"
#include <array>
#include <cstddef>
#include <vector>

namespace lc { namespace viewer { namespace render {
// CPU-only candidate R2.1 value contract, not an LcPainter implementation.
// Coordinates have no implicit Y flip. Column-vector transforms postmultiply;
// origin subtraction precedes the linear map to retain CAD-local precision.
struct Transform {
    double xx = 1, xy = 0, yx = 0, yy = 1, tx = 0, ty = 0;
    Point origin;
    void validate() const;
    Point point(Point p) const;
    Point distance(Point p) const;
    Point inversePoint(Point p) const;
    Point inverseDistance(Point p) const;
    double scale() const; // length of transformed unit X, not matrix.yy
};
struct PaintState {
    Transform transform;
    std::array<double, 4> rgba{{0, 0, 0, 1}}; // straight alpha; no GPU packing yet
    double lineWidth = 1, lineWidthCompensation = 0;
    std::vector<double> dash;
    double dashOffset = 0;
    bool dashScaled = false, antialias = true;
};
enum class PathVerb { Move, Line, Close, Quadratic, Cubic, Conic };
struct PathElement {
    PathVerb verb;
    Point point; // endpoint; controls and conic weight are owned values
    Point control1{}, control2{};
    double weight = 1;
};
enum class PaintOperation { Stroke, Fill, Point };
enum class PointUnits { Physical, Model };
struct PathCommand {
    PaintOperation operation;
    PaintState state;
    std::vector<PathElement> path; // append-time transformed double coordinates
    double pointDiameter = 0;
    PointUnits pointUnits = PointUnits::Physical;
};
struct RecordingLimits {
    std::size_t elements = MaxFrameElements, commands = MaxFrameElements;
    std::size_t stackDepth = 1024, dashElements = 1024;
};
}}}
