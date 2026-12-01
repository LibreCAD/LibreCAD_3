#include "pathframe.h"
#include "pathgeometry.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace lc { namespace viewer { namespace render {
namespace {
void check(bool condition, const char* diagnostic) {
    if (!condition) throw std::invalid_argument(diagnostic);
}
void appendTriangles(Frame& frame_, const std::vector<std::array<Point,3>>& triangles,
            const PaintState& state, double positionBound) {
    check(std::isfinite(positionBound) && positionBound >= 0 && positionBound <= .25,
          "invalid-position-bound");
    for (const double c : state.rgba)
        check(std::isfinite(c) && c >= 0 && c <= 1, "invalid-color");
    check(triangles.size() <= (MaxFrameElements - frame_.vertices.size()) / 3,
          "vertex-limit");
    if (triangles.empty()) return;
    // The current single-sample executor does not implement the requested AA.
    check(!state.antialias, "unsupported-frame-antialias");
    check(frame_.width && frame_.height, "suspended-frame");
    check(frame_.draws.size() < MaxFrameElements, "draw-limit");
    const float a = float(state.rgba[3]);
    const std::array<float,4> color{{float(state.rgba[0] * state.rgba[3]),
                                     float(state.rgba[1] * state.rgba[3]),
                                     float(state.rgba[2] * state.rgba[3]), a}};
    std::vector<Vertex> packed;
    packed.reserve(triangles.size() * 3);
    const double available = std::nextafter(.25 - positionBound, 0.);
    for (const auto& triangle : triangles) for (const auto& point : triangle) {
        check(std::isfinite(point.x) && std::isfinite(point.y) &&
              std::abs(point.x) <= 1e8 && std::abs(point.y) <= 1e8, "precision-limit");
        const float x = float(point.x), y = float(point.y);
        // Reserve physical-pixel headroom for viewport/float transform and
        // subpixel rasterization. Vulkan permits only four subpixel bits per
        // axis; 1/8 covers their combined coordinate error. Cross-device
        // transform and Metal raster certification remain open.
        const double scale = std::max({1.,double(frame_.width),double(frame_.height),
                                       std::abs(point.x),std::abs(point.y)});
        const double reserve = std::nextafter(1./8 + 64 * std::numeric_limits<float>::epsilon() * scale,
                                               std::numeric_limits<double>::infinity());
        check(reserve <= available, "precision-limit");
        const double remaining = std::nextafter(available - reserve, 0.);
        const double dx = std::abs(double(x) - point.x), dy = std::abs(double(y) - point.y);
        if (dx != 0 || dy != 0) {
            // Directed rounding bounds the squared Euclidean error without
            // relying on an implementation-specific hypot() error guarantee.
            const auto up = [](double value) {
                return std::nextafter(value, std::numeric_limits<double>::infinity());
            };
            const double errorSquared = up(up(dx * dx) + up(dy * dy));
            const double budgetSquared = std::nextafter(remaining * remaining, 0.);
            check(errorSquared <= budgetSquared, "precision-limit");
        }
        packed.push_back({x,y,color[0],color[1],color[2],color[3]});
    }
    // Complete all potentially throwing work before publishing the new range.
    // Reserving ranges first keeps vertex insertion atomic on allocation failure.
    if (frame_.draws.size() == frame_.draws.capacity())
        frame_.draws.reserve(std::min(MaxFrameElements,
            std::max<std::size_t>(1, frame_.draws.size() * 2)));
    const std::size_t first = frame_.vertices.size(), count = packed.size();
    frame_.vertices.insert(frame_.vertices.end(), packed.begin(), packed.end());
    frame_.draws.push_back({first,count,false,Coverage::Union});
}
}

PreparedFrameBuilder::PreparedFrameBuilder(int width, int height, std::array<float,4> clear) {
    frame_.width = width;
    frame_.height = height;
    frame_.clear = clear;
    validateFrame(frame_);
}

void PreparedFrameBuilder::append(const PreparedStroke& stroke) {
    check(stroke.coverage == StrokeCoverage::UnionBeforeOver, "invalid-stroke-coverage");
    appendTriangles(frame_, stroke.triangles, stroke.state, stroke.positionBound);
}

void PreparedFrameBuilder::append(const PreparedFill& fill) {
    check(fill.triangles.empty() || !fill.hasGradient, "unsupported-frame-gradient");
    appendTriangles(frame_, fill.triangles, fill.state, fill.positionBound);
}

Frame PreparedFrameBuilder::finish() && {
    validateFrame(frame_);
    return std::move(frame_);
}
}}}
