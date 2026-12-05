#pragma once
#include "renderframe.h"

namespace lc { namespace viewer { namespace render {
struct PreparedStroke;
struct PreparedFill;
struct PreparedGradientFill;
struct PreparedTiledHatch;

// Builds ordered fills/strokes as one coverage domain per command. Unsupported
// antialiasing fails rather than being silently discarded.
// Cross-device certification of the position-error reserve remains open.
class PreparedFrameBuilder {
public:
    PreparedFrameBuilder(int width, int height, std::array<float,4> clear = {{0,0,0,1}});
    void append(const PreparedStroke& stroke);
    void append(const PreparedFill& fill);
    void append(const PreparedGradientFill& fill);
    void append(const PreparedTiledHatch& hatch);
    Frame finish() &&;
private:
    Frame frame_;
};
}}}
