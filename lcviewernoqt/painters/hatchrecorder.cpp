#include "pathhatchtile.h"
#include "cadentitypath_p.h"
#include "cad/objects/pattern.h"
#include <cmath>
#include <stdexcept>

namespace lc { namespace viewer { namespace render {
namespace {
void check(bool ok,const char* code) { if (!ok) throw std::invalid_argument(code); }
}
HatchTile recordHatchTile(const lc::objects::Pattern& pattern,const PaintState& state,RecordingLimits limits) {
    PathRecorder recorder(limits);detail::inheritPaintState(recorder,state);
    // One source entity is one submitted paint at most. Aggregate element,
    // command and dash budgets remain enforced by the SAME recorder instance.
    check(pattern.entities.size()<=limits.commands && pattern.entities.size()<=limits.elements,"command-limit");
    HatchTile out;out.state=state;
    if (!pattern.entities.empty()) {
        out.minimum=detail::captureCadPoint(pattern.boundingBox.minP());out.maximum=detail::captureCadPoint(pattern.boundingBox.maxP());
        // Existing DXF pattern cells are anchored at (0,0), as in LCVHatch.
        // Empty margins are part of the repetition, not cropped ink bounds.
        out.period=out.maximum;
        check(std::isfinite(out.maximum.x-out.minimum.x) && std::isfinite(out.maximum.y-out.minimum.y) &&
              out.maximum.x>out.minimum.x && out.maximum.y>out.minimum.y &&
              out.period.x>0 && out.period.y>0,"invalid-hatch-tile");
    }
    for (const auto& entity:pattern.entities) detail::captureCadEntity(recorder,entity,limits);
    out.commands=recorder.commands();return out;
}
}}}
