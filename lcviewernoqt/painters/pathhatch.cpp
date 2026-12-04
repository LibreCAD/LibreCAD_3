#include "pathhatch.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace lc { namespace viewer { namespace render {
namespace {
constexpr double eps=std::numeric_limits<double>::epsilon();
void check(bool ok,const char* code) {if (!ok) throw std::invalid_argument(code);}
void validate(FillRule rule,FillLimits limits) {
    check(rule==FillRule::EvenOdd || rule==FillRule::NonZero,"invalid-fill-rule");
    check(limits.vertices<=MaxFrameElements && limits.work<=4*MaxFrameElements,"invalid-limits");
}
Point sub(Point a,Point b) {return {a.x-b.x,a.y-b.y};}
double dot(Point a,Point b) {return a.x*b.x+a.y*b.y;}
void valid(Point p) {
    for (double v:{p.x,p.y}) check(std::isfinite(v) && std::abs(v)<=1e9 &&
                                  (v==0 || std::abs(v)>=1e-80),"precision-limit");
}
}
PreparedHatch prepareHatch(const PathCommand& boundary,const std::vector<HatchFamily>& families,
                          double scale,FillRule rule,HatchLimits limits) {
    check(std::isfinite(scale) && scale>0,"invalid-hatch-scale");validate(rule,limits.fill);
    check(limits.lines<=MaxFrameElements && limits.segments<=MaxFrameElements,"invalid-limits");
    check(families.size()<=limits.fill.work && families.size()<=limits.lines,"hatch-expansion-limit");
    // Validate even empty/degenerate boundaries before returning successful no ink.
    for (const auto& f:families) {
        valid(f.origin);check(std::isfinite(f.angle) && std::isfinite(f.spacing) && f.spacing>0,"invalid-hatch-pattern");
    }
    auto maskLimits=limits.fill;maskLimits.work-=families.size();
    PreparedHatch out;out.mask=prepareFill(boundary,rule,maskLimits);out.visited=out.mask.visited+families.size();
    const std::size_t remainingVertices=limits.fill.vertices-out.mask.triangles.size()*3;
    check(boundary.state.dash.empty(),"unsupported-hatch-pattern");
    const double width=boundary.state.lineWidth+boundary.state.lineWidthCompensation;
    check(std::isfinite(boundary.state.lineWidth) && boundary.state.lineWidth>=0 &&
          std::isfinite(boundary.state.lineWidthCompensation) && std::isfinite(width) && width>=0,"invalid-line-width");
    const double radius=width==0?0.5:width/2;
    auto tick=[&]{check(out.visited<limits.fill.work,"hatch-expansion-limit");++out.visited;};
    std::size_t lines=0;
    for (const auto& f:families) {
        tick();const Point origin=boundary.state.transform.point({f.origin.x*scale,f.origin.y*scale});valid(origin);
        const Point axis=boundary.state.transform.distance({std::cos(f.angle),std::sin(f.angle)});
        const Point delta=boundary.state.transform.distance({-std::sin(f.angle)*f.spacing*scale,std::cos(f.angle)*f.spacing*scale});
        valid(axis);valid(delta);
        const double length=std::hypot(axis.x,axis.y);check(length>0,"precision-limit");
        const Point u{axis.x/length,axis.y/length},n{-u.y,u.x};
        const double spacing=dot(delta,n);check(std::isfinite(spacing) && spacing!=0,"precision-limit");
        if (out.mask.triangles.empty()) continue;
        double low=std::numeric_limits<double>::infinity(),high=-low,alongLow=low,alongHigh=high;
        for (const auto& t:out.mask.triangles) for (Point p:t) {
            tick();const Point v=sub(p,origin);const double k=dot(v,n)/spacing,q=dot(v,u);
            low=std::min(low,k);high=std::max(high,k);alongLow=std::min(alongLow,q);alongHigh=std::max(alongHigh,q);
        }
        const double pad=radius+512*eps*(1+std::max({std::abs(alongLow),std::abs(alongHigh),std::abs(low*spacing),std::abs(high*spacing)}));
        low-=pad/std::abs(spacing);high+=pad/std::abs(spacing);
        const double first=std::ceil(low),last=std::floor(high),count=std::max(0.,last-first+1);
        check(std::abs(first)<4503599627370496. && std::abs(last)<4503599627370496.,"precision-limit");
        check(count<=double(limits.lines-lines),"hatch-expansion-limit");lines+=static_cast<std::size_t>(count);
        for (std::size_t i=0;i<static_cast<std::size_t>(count);++i) {
            tick();const double offset=(first+double(i))*spacing;check(std::isfinite(offset),"precision-limit");
            check(out.segments.size()<limits.segments && out.segments.size()<remainingVertices/2,"hatch-expansion-limit");
            auto p=[&](double t){Point v{origin.x+u.x*t+n.x*offset,origin.y+u.y*t+n.y*offset};valid(v);return v;};
            out.segments.push_back({{p(alongLow-pad),p(alongHigh+pad)}});
        }
    }
    return out;
}
}}}
