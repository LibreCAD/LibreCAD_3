#pragma once
#include "pathrecorder.h"
#include "cad/base/cadentity.h"
#include "cad/geometry/geocoordinate.h"

namespace lc { namespace viewer { namespace render { namespace detail {
Point captureCadPoint(const lc::geo::Coordinate& point);
void captureCadEntity(PathRecorder& recorder, const lc::entity::CADEntity_CSPtr& entity,
                      RecordingLimits limits, bool regionBoundary = false);
void inheritPaintState(PathRecorder& recorder, const PaintState& state);
}}}}
