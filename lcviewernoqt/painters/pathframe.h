#pragma once
#include "renderframe.h"

namespace lc { namespace viewer { namespace render {
struct PreparedStroke;
struct PreparedFill;

// Builds ordered solid commands, each as one coverage union. Unsupported
// antialiasing and gradients fail rather than being silently discarded.
// Cross-device certification of the position-error reserve remains open.
class PreparedFrameBuilder {
public:
    PreparedFrameBuilder(int width, int height, std::array<float,4> clear = {{0,0,0,1}});
    void append(const PreparedStroke& stroke);
    void append(const PreparedFill& fill);
    Frame finish() &&;
private:
    Frame frame_;
};
}}}
