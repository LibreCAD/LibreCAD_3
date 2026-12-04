#pragma once
#include "pathcommand.h"
#include "renderlimits.h"

namespace lc { namespace viewer { namespace render {
enum class StrokeCap { Butt, Round, Square };
enum class StrokeJoin { Miter, Round, Bevel };
enum class WidthUnits { Physical, Model };
struct StrokeStyle {
    StrokeCap cap = StrokeCap::Butt;
    StrokeJoin join = StrokeJoin::Miter;
    WidthUnits widthUnits = WidthUnits::Physical;
    double miterLimit = 10;
};
struct StrokeLimits {
    // Round-geometry error budget and maximum physical point diameter.
    double positionError = 1.0/16;
    double pointDiameter = 64;
    std::size_t vertices = MaxFrameElements, work = 4*MaxFrameElements;
};
struct DashPattern {
    // Normalized intervals and cycle phase; the recorded PaintState is unchanged.
    std::vector<double> values;
    double period = 0, phase = 0;
};
DashPattern normalizeDash(const PaintState& state);
enum class StrokeCoverage { UnionBeforeOver };
struct PreparedStroke {
    PaintState state;
    std::vector<std::array<Point,3>> triangles;
    StrokeCoverage coverage = StrokeCoverage::UnionBeforeOver;
    Point minimum{}, maximum{};
    double positionBound = 0;
    std::size_t visited = 0;
};
// Meshes overlap by design. Union each command's triangles before applying its
// color once; they are not directly blendable Frame batches.
PreparedStroke prepareStroke(const PathCommand& command, StrokeStyle style = {}, StrokeLimits limits = {});
// Input, output and work budgets cover the complete ordered batch.
std::vector<PreparedStroke> prepareStrokes(const std::vector<PathCommand>& commands,
                                           StrokeStyle style = {}, StrokeLimits limits = {});
}}}
