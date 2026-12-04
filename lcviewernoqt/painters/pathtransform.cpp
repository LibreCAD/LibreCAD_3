#include "pathtransform.h"
#include "pathnumeric_p.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace lc { namespace viewer { namespace render {
namespace {
void require(bool condition, const char* diagnostic) {
    if (!condition) throw std::invalid_argument(diagnostic);
}
Point finite(Point p) {
    require(std::isfinite(p.x) && std::isfinite(p.y), "invalid-transform"); return p;
}
Point coordinates(const detail::Sum& x,const detail::Sum& y) {
    // Translation cancellation consumes the shared 1/64px precision budget.
    require(x.error()+y.error()<=1.0/64,"precision-limit"); return {x.value(),y.value()};
}
std::array<double, 4> inverse(const Transform& t) {
    const double m = std::max({std::abs(t.xx), std::abs(t.xy), std::abs(t.yx), std::abs(t.yy)});
    require(std::isfinite(m) && m > 0, "invalid-transform");
    const double a = t.xx / m, b = t.xy / m, c = t.yx / m, d = t.yy / m;
    const double det = a * d - b * c;
    require(std::isfinite(det) && det != 0, "invalid-transform");
    std::array<double, 4> result{{(d / det) / m, (-b / det) / m, (-c / det) / m, (a / det) / m}};
    for (double v : result) require(std::isfinite(v), "invalid-transform");
    return result;
}
}
void Transform::validate() const {
    for (double v : {xx, xy, yx, yy, tx, ty, origin.x, origin.y})
        require(std::isfinite(v), "invalid-transform");
    inverse(*this);
    require(std::isfinite(std::hypot(xx, yx)), "invalid-transform");
}
Point Transform::distance(Point p) const {
    finite(p);
    detail::Sum x("invalid-transform"),y("invalid-transform");
    x.product(xx,p.x);x.product(xy,p.y);y.product(yx,p.x);y.product(yy,p.y);
    return coordinates(x,y);
}
Point Transform::point(Point p) const {
    finite(p);
    detail::Sum x("invalid-transform"),y("invalid-transform");
    x.add(p.x);x.add(-origin.x);y.add(p.y);y.add(-origin.y);
    auto a=x.scaled(xx),b=x.scaled(yx);a.append(y.scaled(xy));b.append(y.scaled(yy));
    a.add(tx);b.add(ty);return coordinates(a,b);
}
Point Transform::inverseDistance(Point p) const {
    finite(p); const auto i = inverse(*this);
    Transform t;t.xx=i[0];t.xy=i[1];t.yx=i[2];t.yy=i[3];return t.distance(p);
}
Point Transform::inversePoint(Point p) const {
    finite(p);const auto i=inverse(*this);
    Transform t;t.xx=i[0];t.xy=i[1];t.yx=i[2];t.yy=i[3];
    t.origin={tx,ty};t.tx=origin.x;t.ty=origin.y;return t.point(p);
}
double Transform::scale() const { return std::hypot(xx, yx); }
}}}
