#include "cadentitypath_p.h"
#include "cad/primitive/line.h"
#include "cad/primitive/arc.h"
#include "cad/primitive/circle.h"
#include "cad/primitive/ellipse.h"
#include "cad/primitive/lwpolyline.h"
#include "cad/primitive/point.h"
#include "cad/primitive/spline.h"
#include <cmath>
#include <stdexcept>

namespace lc { namespace viewer { namespace render { namespace detail {
namespace {
void check(bool ok,const char* code) { if (!ok) throw std::invalid_argument(code); }
}
Point captureCadPoint(const lc::geo::Coordinate& point) {
    check(std::isfinite(point.x()) && std::isfinite(point.y()) && point.z()==0,"invalid-hatch-coordinate");
    return {point.x(),point.y()};
}
void captureCadEntity(PathRecorder& recorder,const lc::entity::CADEntity_CSPtr& entity,RecordingLimits limits,bool regionBoundary) {
    check(bool(entity),"invalid-hatch-entity");recorder.newPath();
    if (auto p=std::dynamic_pointer_cast<const lc::entity::Line>(entity)) {
        recorder.moveTo(captureCadPoint(p->start()));recorder.lineTo(captureCadPoint(p->end()));
    } else if (auto p=std::dynamic_pointer_cast<const lc::entity::Arc>(entity)) {
        recorder.arc(captureCadPoint(p->center()),p->radius(),p->startAngle(),p->endAngle(),!p->CCW());
    } else if (auto p=std::dynamic_pointer_cast<const lc::entity::Circle>(entity)) {
        recorder.circle(captureCadPoint(p->center()),p->radius());
    } else if (auto p=std::dynamic_pointer_cast<const lc::entity::Ellipse>(entity)) {
        // Its 3D length and XY angle must not silently project a nonplanar axis.
        captureCadPoint(p->majorP());
        const bool closed=!p->isArc();
        // Honor the CAD model's full-ellipse classification and tolerance.
        // Capture the periodic seam explicitly for dashes/joins.
        recorder.ellipse(captureCadPoint(p->center()),p->majorRadius(),p->minorRadius(),p->startAngle(),closed?p->startAngle():p->endAngle(),p->getAngle(),p->isReversed());
        if (closed) recorder.closePath();
    } else if (auto p=std::dynamic_pointer_cast<const lc::entity::LWPolyline>(entity)) {
        const auto& vertices=p->vertex();check(vertices.size()<=limits.elements,"vertex-limit");
        check(p->elevation()==0 && p->extrusionDirection().x()==0 && p->extrusionDirection().y()==0 &&
              p->extrusionDirection().z()==1,"unsupported-hatch-plane");
        check(regionBoundary || p->width()==0,"unsupported-hatch-width");
        std::vector<Point> points;std::vector<double> bulges;
        for (std::size_t i=0;i<vertices.size();++i) {
            const auto& v=vertices[i];check(regionBoundary || (v.startWidth()==0 && v.endWidth()==0),"unsupported-hatch-width");
            points.push_back(captureCadPoint(v.location()));
            if (i+1<vertices.size() || p->closed()) bulges.push_back(v.bulge());
        }
        recorder.polyline(points,bulges,p->closed());
    } else if (auto p=std::dynamic_pointer_cast<const lc::entity::Point>(entity)) {
        check(!regionBoundary,"unsupported-region-entity");
        recorder.point(captureCadPoint(*p),3,PointUnits::Physical);return;
    } else if (auto p=std::dynamic_pointer_cast<const lc::entity::Spline>(entity)) {
        check(p->controlPoints().size()<=limits.elements && p->knotPoints().size()<=limits.elements &&
              p->fitPoints().size()<=limits.elements && p->bezierCount()<=limits.elements,"vertex-limit");
        check(p->bezierCount()>0,"unsupported-hatch-spline");
        check((unsigned(p->flags())&unsigned(lc::geo::Spline::RATIONAL))==0,"unsupported-rational-provider");
        check(!p->closed() && (unsigned(p->flags())&unsigned(lc::geo::Spline::PERIODIC))==0,"unsupported-hatch-spline");
        Point previous{};
        for (std::size_t i=0;i<p->bezierCount();++i) {
            const auto& span=p->bezierAt(i);check(bool(span),"invalid-hatch-entity");
            // The current provider creates only polynomial quadratic/cubic
            // spans. Do not copy an unknown provider's unbounded control array.
            check(bool(std::dynamic_pointer_cast<const lc::geo::Bezier>(span)) ||
                  bool(std::dynamic_pointer_cast<const lc::geo::CubicBezier>(span)),"unsupported-hatch-spline");
            const auto controls=span->getCP();check(controls.size()==3 || controls.size()==4,"unsupported-hatch-spline");
            std::vector<Point> points;for (const auto& c:controls) points.push_back(captureCadPoint(c));
            // One CAD spline is one traversal: keep dash phase and endpoint
            // caps across its provider spans. No snapping error is certified by
            // HatchTile, so a nonidentical provider seam must fail, not bridge.
            if (!i) recorder.moveTo(points.front());
            else check(previous.x==points.front().x && previous.y==points.front().y,"disconnected-hatch-spline");
            if (points.size()==3) recorder.quadraticTo(points[1],points[2]);
            else recorder.cubicTo(points[1],points[2],points[3]);
            previous=points.back();
        }
    } else throw std::invalid_argument("unsupported-hatch-entity");
    recorder.stroke();
}
void inheritPaintState(PathRecorder& recorder,const PaintState& state) {
    state.transform.validate();
    recorder.source(state.rgba[0],state.rgba[1],state.rgba[2],state.rgba[3]);
    recorder.lineWidth(state.lineWidth);recorder.lineWidthCompensation(state.lineWidthCompensation);
    recorder.dash(state.dash,state.dashOffset,state.dashScaled);recorder.antialias(state.antialias);
}}}}}
