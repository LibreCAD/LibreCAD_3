#include "pathframe.h"
#include "pathgradient.h"
#include "pathfill.h"
#include "pathhatchtile.h"
#include "pathstroke.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace lc { namespace viewer { namespace render {
namespace {
void check(bool ok, const char* code) {
    if (!ok) throw std::invalid_argument(code);
}

void validatePaint(const PaintState& state, double positionBound) {
    check(std::isfinite(positionBound) && positionBound >= 0 && positionBound <= .25,
          "invalid-position-bound");
    for (double channel : state.rgba)
        check(std::isfinite(channel) && channel >= 0 && channel <= 1, "invalid-color");
}

void validateAppendTarget(const Frame& frame, const PaintState& state) {
    check(!state.antialias, "unsupported-frame-antialias");
    check(frame.width && frame.height, "suspended-frame");
    check(frame.draws.size() < MaxFrameElements, "draw-limit");
}

Vertex pack(const Frame& frame, Point point, const std::array<double,4>& rgba,
            double positionBound, ColorEncoding encoding) {
    for (double channel : rgba)
        check(std::isfinite(channel) && channel >= 0 && channel <= 1, "invalid-gradient-stop");
    check(std::isfinite(point.x) && std::isfinite(point.y) &&
          std::abs(point.x) <= 1e8 && std::abs(point.y) <= 1e8, "precision-limit");

    const double scale = std::max({1., double(frame.width), double(frame.height),
                                   std::abs(point.x), std::abs(point.y)});
    const double reserve = std::nextafter(.125 + 64 * std::numeric_limits<float>::epsilon() * scale,
                                          std::numeric_limits<double>::infinity());
    check(reserve <= .25 - positionBound, "precision-limit");
    const double remaining = std::nextafter(.25 - positionBound - reserve, 0.);
    const float x = float(point.x), y = float(point.y);
    const double dx = std::abs(double(x) - point.x), dy = std::abs(double(y) - point.y);
    if (dx || dy) {
        const auto up = [](double value) {
            return std::nextafter(value, std::numeric_limits<double>::infinity());
        };
        const double error = up(up(dx * dx) + up(dy * dy));
        check(error <= std::nextafter(remaining * remaining, 0.), "precision-limit");
    }

    const float alpha = float(rgba[3]);
    const float factor = encoding == ColorEncoding::Premultiplied ? alpha : 1.f;
    return {x, y, float(rgba[0]) * factor, float(rgba[1]) * factor,
            float(rgba[2]) * factor, alpha};
}

void publish(Frame& frame, const std::vector<Vertex>& vertices,
             Coverage coverage, ColorEncoding encoding, std::size_t maskCount = 0) {
    check(vertices.size() <= MaxFrameElements - frame.vertices.size(), "vertex-limit");
    check(maskCount <= vertices.size() && maskCount % 3 == 0 &&
          (vertices.size() - maskCount) % 3 == 0, "invalid-hatch-mask");
    if (vertices.empty() || maskCount == vertices.size()) return;
    if (frame.draws.size() == frame.draws.capacity())
        frame.draws.reserve(std::min(MaxFrameElements, std::max<std::size_t>(1, frame.draws.size() * 2)));

    const auto first = frame.vertices.size();
    frame.vertices.insert(frame.vertices.end(), vertices.begin(), vertices.end());
    frame.draws.push_back({first + maskCount, vertices.size() - maskCount, false, coverage, encoding,
                           {maskCount ? first : 0, maskCount}});
}

void appendSolid(Frame& frame, const std::vector<std::array<Point,3>>& triangles,
                 const PaintState& state, double positionBound) {
    validatePaint(state, positionBound);
    check(triangles.size() <= (MaxFrameElements - frame.vertices.size()) / 3, "vertex-limit");
    if (triangles.empty()) return;
    validateAppendTarget(frame, state);

    std::vector<Vertex> vertices;
    vertices.reserve(triangles.size() * 3);
    for (const auto& triangle : triangles)
        for (const auto& point : triangle)
            vertices.push_back(pack(frame, point, state.rgba, positionBound,
                                    ColorEncoding::Premultiplied));
    publish(frame, vertices, Coverage::Union, ColorEncoding::Premultiplied);
}

void appendGradient(Frame& frame, const PreparedGradientFill& prepared) {
    const auto& fill = prepared.fill;
    validatePaint(fill.state, fill.positionBound);
    if (fill.triangles.empty()) return;
    validateAppendTarget(frame, fill.state);

    const auto mesh = prepareGradientMesh(prepared, {MaxFrameElements - frame.vertices.size(), MaxFrameElements});
    const double bound = std::nextafter(fill.positionBound + mesh.positionBound,
                                        std::numeric_limits<double>::infinity());
    std::vector<Vertex> vertices;
    vertices.reserve(mesh.triangles.size() * 3);
    for (const auto& triangle : mesh.triangles)
        for (const auto& vertex : triangle)
            vertices.push_back(pack(frame, vertex.point, vertex.rgba, bound, ColorEncoding::Straight));
    publish(frame, vertices, Coverage::PartitionedUnion, ColorEncoding::Straight);
}

void appendHatch(Frame& frame, const PreparedTiledHatch& hatch) {
    const auto& mask = hatch.mask;
    const auto& ink = hatch.ink;
    const double bound = std::nextafter(std::max({hatch.positionBound, mask.positionBound,
        ink.positionBound}), std::numeric_limits<double>::infinity());
    validatePaint(mask.state, bound);
    validatePaint(ink.state, bound);
    check(ink.coverage == StrokeCoverage::UnionBeforeOver, "invalid-stroke-coverage");
    check(mask.triangles.size() <= MaxFrameElements / 3 &&
          ink.triangles.size() <= MaxFrameElements / 3 - mask.triangles.size(), "vertex-limit");
    const std::size_t maskCount = mask.triangles.size() * 3, inkCount = ink.triangles.size() * 3;
    if (!maskCount || !inkCount) return;
    validateAppendTarget(frame, mask.state);
    validateAppendTarget(frame, ink.state);

    std::vector<Vertex> vertices;
    vertices.reserve(maskCount + inkCount);
    const std::array<double, 4> transparent{};
    for (const auto& triangle : mask.triangles)
        for (const auto& point : triangle)
            vertices.push_back(pack(frame, point, transparent, bound, ColorEncoding::Premultiplied));
    for (const auto& triangle : ink.triangles)
        for (const auto& point : triangle)
            vertices.push_back(pack(frame, point, ink.state.rgba, bound, ColorEncoding::Premultiplied));
    publish(frame, vertices, Coverage::Union, ColorEncoding::Premultiplied, maskCount);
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
    appendSolid(frame_, stroke.triangles, stroke.state, stroke.positionBound);
}

void PreparedFrameBuilder::append(const PreparedFill& fill) {
    appendSolid(frame_, fill.triangles, fill.state, fill.positionBound);
}

void PreparedFrameBuilder::append(const PreparedGradientFill& fill) {
    appendGradient(frame_, fill);
}

void PreparedFrameBuilder::append(const PreparedTiledHatch& hatch) {
    appendHatch(frame_, hatch);
}

Frame PreparedFrameBuilder::finish() && {
    validateFrame(frame_);
    return std::move(frame_);
}
}}}
