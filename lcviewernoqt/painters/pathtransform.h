#pragma once
#include "pathpoint.h"

namespace lc { namespace viewer { namespace render {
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
}}}
