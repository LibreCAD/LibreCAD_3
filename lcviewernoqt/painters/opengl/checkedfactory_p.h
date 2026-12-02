#pragma once
namespace lc { namespace viewer {
class LcPainter;
// CLI-only strict initialization; the ordinary GUI factory remains unchanged.
LcPainter* createCheckedOpenGLPainter(unsigned int width, unsigned int height);
}}
