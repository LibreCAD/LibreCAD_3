#pragma once
#include "renderlimits.h"
#include <cstddef>

namespace lc { namespace viewer { namespace render {
struct RecordingLimits {
    std::size_t elements = MaxFrameElements, commands = MaxFrameElements;
    std::size_t stackDepth = 1024, dashElements = 1024;
};
}}}
