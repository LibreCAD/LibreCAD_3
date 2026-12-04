#include "regiongeometry.h"
#include "cadentitypath_p.h"
#include "pathnumeric_p.h"
#include "cad/primitive/arc.h"
#include "cad/primitive/circle.h"
#include "cad/primitive/ellipse.h"
#include "cad/geometry/georegion.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace lc { namespace viewer { namespace render {
namespace {
void check(bool ok,const char* code) { if (!ok) throw std::invalid_argument(code); }
bool same(Point a,Point b) {return a.x==b.x && a.y==b.y;}
struct RegionEdge {Point start;PathElement end;double startRound=0,endRound=0;bool used=false;};
struct RegionBuilder {
    RegionLimits limits;RecordedRegion out;std::size_t stored=0;
    void tick(std::size_t n=1) {check(n<=limits.work-out.visited,"region-work-limit");out.visited+=n;}
    double round(Point a,Point b) const {
        return 128*std::numeric_limits<double>::epsilon()*(1+std::max({std::abs(a.x),std::abs(a.y),std::abs(b.x),std::abs(b.y)}));
    }
    double generationRound(const lc::entity::CADEntity_CSPtr& entity,const Transform& transform) const {
        double radius=0;
        if (auto p=std::dynamic_pointer_cast<const lc::entity::Arc>(entity)) radius=p->radius();
        else if (auto p=std::dynamic_pointer_cast<const lc::entity::Circle>(entity)) radius=p->radius();
        else if (auto p=std::dynamic_pointer_cast<const lc::entity::Ellipse>(entity)) radius=std::max(p->majorRadius(),p->minorRadius());
        const auto u=transform.distance({radius,0}),v=transform.distance({0,radius});
        const double bound=128*std::numeric_limits<double>::epsilon()*(std::abs(u.x)+std::abs(u.y)+std::abs(v.x)+std::abs(v.y));
        check(std::isfinite(bound),"precision-limit");return bound;
    }
    bool near(Point a,Point b,double rounding) const {
        if (same(a,b)) return true;
        const double d=std::hypot(a.x-b.x,a.y-b.y);
        return std::isfinite(d) && d<=rounding && d+rounding<=limits.joinError;
    }
    void join(Point a,Point b,double rounding) {
        check(near(a,b,rounding),"disconnected-region-loop");
        if (!same(a,b)) out.positionBound=std::max(out.positionBound,std::nextafter(std::hypot(a.x-b.x,a.y-b.y)+rounding,std::numeric_limits<double>::infinity()));
        check(out.positionBound<=limits.joinError,"precision-limit");
    }
    void append(PathElement e) {
        check(out.boundary.path.size()<limits.recording.elements,"vertex-limit");out.boundary.path.push_back(e);
    }
    void loop(const lc::geo::Loop& loop,const PaintState& state) {
        // A DXF hatch may declare a loop with no edges; it encloses no area.
        // A loop whose edges record nothing is still rejected below.
        const auto& entities=loop.entities();if (entities.empty()) return;
        check(entities.size()<=limits.recording.elements-stored,"vertex-limit");std::vector<RegionEdge> edges;
        for (const auto& entity:entities) {
            tick();auto budget=limits.recording;budget.elements=std::min(budget.elements-stored,limits.work-out.visited);budget.commands=1;
            // Join before adding the camera translation. A pan must not turn
            // source-generation roundoff into either a real gap or a snap.
            auto local=state.transform;local.tx=local.ty=0;
            PathRecorder part(budget);part.setTransform(local);detail::captureCadEntity(part,entity,budget,true);
            check(part.commands().size()==1,"invalid-region-loop");const auto& path=part.commands()[0].path;
            check(path.size()<=limits.recording.elements-stored,"vertex-limit");stored+=path.size();
            const double generated=generationRound(entity,local);
            Point current{},first{};double currentRound=0,firstRound=0;bool started=false;
            for (const auto& e:path) {
                tick();const double endpointRound=round(e.point,e.point)+generated;
                if (e.verb==PathVerb::Move) {current=first=e.point;currentRound=firstRound=endpointRound;started=true;continue;}
                check(started,"invalid-region-loop");auto end=e;
                if (e.verb==PathVerb::Close) {end.verb=PathVerb::Line;end.point=first;}
                const double endRound=e.verb==PathVerb::Close?firstRound:endpointRound;
                if (!same(current,end.point) || end.verb!=PathVerb::Line) edges.push_back({current,end,currentRound,endRound,false});
                current=end.point;currentRound=endRound;
            }
        }
        check(!edges.empty(),"invalid-region-loop");
        // First stored edge fixes winding. Uniqueness, not nearest-neighbor
        // guessing, determines the rest; comparisons share a bounded work cap.
        const Point first=edges[0].start;append({PathVerb::Move,first});append(edges[0].end);edges[0].used=true;
        Point current=edges[0].end.point;double currentRound=edges[0].endRound;
        for (std::size_t i=1;i<edges.size();++i) {
            std::size_t found=edges.size();bool reverse=false;
            for (std::size_t j=0;j<edges.size();++j) {
                tick();if (edges[j].used) continue;
                for (bool back:{false,true}) if (near(current,back?edges[j].end.point:edges[j].start,
                        currentRound+(back?edges[j].endRound:edges[j].startRound))) {
                    check(found==edges.size(),"ambiguous-region-loop");found=j;reverse=back;
                }
            }
            check(found<edges.size(),"disconnected-region-loop");auto& edge=edges[found];edge.used=true;
            join(current,reverse?edge.end.point:edge.start,currentRound+(reverse?edge.endRound:edge.startRound));auto end=edge.end;
            if (reverse) {end.point=edge.start;if (end.verb==PathVerb::Cubic) std::swap(end.control1,end.control2);}
            append(end);current=end.point;currentRound=reverse?edge.startRound:edge.endRound;
        }
        join(current,first,currentRound+edges[0].startRound);out.boundary.path.back().point=first;append({PathVerb::Close,first});
    }
    void place(const Transform& transform) {
        double rounding=0;
        auto point=[&](Point p) {
            detail::Sum x,y;x.add(p.x);x.add(transform.tx);y.add(p.y);y.add(transform.ty);
            rounding=std::max(rounding,x.error()+y.error());return Point{x.value(),y.value()};
        };
        for (auto& e:out.boundary.path) {
            tick();e.point=point(e.point);
            if (e.verb==PathVerb::Quadratic || e.verb==PathVerb::Cubic || e.verb==PathVerb::Conic) e.control1=point(e.control1);
            if (e.verb==PathVerb::Cubic) e.control2=point(e.control2);
        }
        if (rounding) out.positionBound=std::nextafter(out.positionBound+rounding,std::numeric_limits<double>::infinity());
        check(out.positionBound<=limits.joinError,"precision-limit");
    }
};
void chargeRegion(const RecordedRegion& input,std::size_t vertices,std::size_t& work) {
    check(vertices<=MaxFrameElements && work<=4*MaxFrameElements,"invalid-limits");
    check(input.visited<=work,"region-work-limit");work-=input.visited;
}
PreparedFill prepareRegionFillImpl(const RecordedRegion& input,FillRule rule,FillLimits limits,
                                   const LinearGradient* gradient) {
    chargeRegion(input,limits.vertices,limits.work);
    auto out=gradient?prepareFill(input.boundary,rule,limits,*gradient,input.positionBound):
                      prepareFill(input.boundary,rule,limits,input.positionBound);
    out.visited+=input.visited;return out;
}
PreparedFill prepareRegionFillImpl(const lc::geo::Region& region,const PaintState& state,FillRule rule,
                                   FillLimits limits,const LinearGradient* gradient) {
    RegionLimits recording;recording.recording.elements=limits.vertices;recording.work=limits.work;
    return prepareRegionFillImpl(recordRegion(region,state,recording),rule,limits,gradient);
}
}
RecordedRegion recordRegion(const lc::geo::Region& region,const PaintState& state,RegionLimits limits) {
    check(limits.work<=4*MaxFrameElements && std::isfinite(limits.joinError) && limits.joinError>=0 && limits.joinError<=1.0/64,"invalid-limits");
    PathRecorder validation(limits.recording);detail::inheritPaintState(validation,state);
    check(limits.recording.commands>0,"command-limit");check(state.dash.size()<=limits.recording.elements,"state-limit");
    check(region.loopList().size()<=limits.recording.elements,"vertex-limit");
    RegionBuilder builder{limits,{},0};builder.out.boundary.operation=PaintOperation::Fill;builder.out.boundary.state=state;
    builder.tick(state.dash.size());for (const auto& loop:region.loopList()) {builder.tick();builder.loop(loop,state);}
    builder.place(state.transform);
    return std::move(builder.out);
}
PreparedFill prepareRegionFill(const RecordedRegion& input,FillRule rule,FillLimits limits) {
    return prepareRegionFillImpl(input,rule,limits,nullptr);
}
PreparedFill prepareRegionFill(const RecordedRegion& input,FillRule rule,FillLimits limits,const LinearGradient& gradient) {
    return prepareRegionFillImpl(input,rule,limits,&gradient);
}
PreparedFill prepareRegionFill(const lc::geo::Region& region,const PaintState& state,FillRule rule,FillLimits limits) {
    return prepareRegionFillImpl(region,state,rule,limits,nullptr);
}
PreparedFill prepareRegionFill(const lc::geo::Region& region,const PaintState& state,FillRule rule,FillLimits limits,const LinearGradient& gradient) {
    return prepareRegionFillImpl(region,state,rule,limits,&gradient);
}
PreparedTiledHatch prepareRegionHatch(const RecordedRegion& input,const HatchTile& tile,double scale,double angle,FillRule rule,StrokeStyle style,TiledHatchLimits limits) {
    chargeRegion(input,limits.geometry.vertices,limits.geometry.work);
    auto out=prepareTiledHatch(input.boundary,tile,scale,angle,rule,style,limits,input.positionBound);out.mask.visited+=input.visited;out.visited+=input.visited;return out;
}
PreparedTiledHatch prepareRegionHatch(const lc::geo::Region& region,const HatchTile& tile,double scale,double angle,FillRule rule,StrokeStyle style,TiledHatchLimits limits) {
    RegionLimits recording;recording.recording.elements=limits.geometry.vertices;recording.work=limits.geometry.work;
    return prepareRegionHatch(recordRegion(region,tile.state,recording),tile,scale,angle,rule,style,limits);
}
}}}
