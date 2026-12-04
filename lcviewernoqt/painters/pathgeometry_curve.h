#pragma once
#include "pathcommand.h"
#include "renderlimits.h"

namespace lc { namespace viewer { namespace render {
// Coordinates already include zoom and DPR, in physical target pixels.
struct CurveLimits {
    double positionError = 1.0/16, lengthError = 1.0/32;
    std::size_t vertices = MaxFrameElements, work = 4*MaxFrameElements;
    unsigned depth = 32;
};
struct CurveTangents {
    Point start{}, end{};
    bool internal = false;
};
struct CurveMetrics {
    // Map physical vectors into tangent and arc-length metric spaces.
    Transform tangent, length;
    double physicalRadius = 0, normalError = 1.0/32, lengthScale = 1;
    bool dashed = false;
};
struct Polyline {
    std::vector<Point> points;
    bool closed = false;
    std::vector<CurveTangents> tangents;
    struct Edge {
        std::array<Point,4> controls{}; // convex curve hull, including endpoints
        unsigned degree = 1;
        double positionBound = 0;
    };
    std::vector<Edge> edges; // fill certificates, one per consecutive edge
};
struct FlattenedPath {
    std::vector<Polyline> subpaths;
    // Lengths use CurveMetrics::length units; position and normal bounds are pixels.
    double lengthLower = 0, lengthUpper = 0, positionBound = 0, normalBound = 0;
    std::size_t visited = 0;
};
// Bounded de Casteljau subdivision; failure is atomic and leaves the command
// untouched. Positive conics are exact ellipse pieces, not a rational provider.
FlattenedPath flatten(const PathCommand& command, CurveLimits limits = {}, CurveMetrics metrics = {});
}}}
