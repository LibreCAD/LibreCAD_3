#include "regionhatch.h"
#include <stdexcept>

namespace lc { namespace viewer { namespace render {
PreparedTiledHatch prepareRegionHatch(const RecordedRegion& input,const HatchTile& tile,double scale,double angle,
                                      FillRule rule,StrokeStyle style,TiledHatchLimits limits) {
    auto& work=limits.geometry.work;
    if (limits.geometry.vertices>MaxFrameElements || work>4*MaxFrameElements) throw std::invalid_argument("invalid-limits");
    if (input.visited>work) throw std::invalid_argument("region-work-limit");
    work-=input.visited;
    auto out=prepareTiledHatch(input.boundary,tile,scale,angle,rule,style,limits,input.positionBound);
    out.mask.visited+=input.visited;out.visited+=input.visited;return out;
}
PreparedTiledHatch prepareRegionHatch(const lc::geo::Region& region,const HatchTile& tile,double scale,double angle,
                                      FillRule rule,StrokeStyle style,TiledHatchLimits limits) {
    RegionLimits recording;recording.recording.elements=limits.geometry.vertices;recording.work=limits.geometry.work;
    return prepareRegionHatch(recordRegion(region,tile.state,recording),tile,scale,angle,rule,style,limits);
}
}}}
