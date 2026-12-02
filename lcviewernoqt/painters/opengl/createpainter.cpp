#include "painters/createpainter.h"
#include "openglrenderpainter.h"
#include "checkedfactory_p.h"

namespace lc {
namespace viewer {
LcPainter* createOpenGLPainter(unsigned char*, const unsigned int width, const unsigned int height) {
    return new OpenglRenderPainter(width, height);
}
LcPainter* createCheckedOpenGLPainter(unsigned int width, unsigned int height) {
    return new OpenglRenderPainter(width, height, true);
}
}
}
