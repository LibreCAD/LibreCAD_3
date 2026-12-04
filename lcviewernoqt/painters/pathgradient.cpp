#include "pathgradient.h"
#include "pathfill.h"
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
bool same(Point a, Point b) { return a.x == b.x && a.y == b.y; }
Point sub(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
double dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
void valid(Point p) {
    for (double v : {p.x, p.y}) check(std::isfinite(v) && std::abs(v) <= 1e9 &&
                                      (v == 0 || std::abs(v) >= 1e-80), "precision-limit");
}
bool validateGradient(const LinearGradient& gradient, std::size_t stopLimit) {
    check(stopLimit <= 1024, "invalid-limits");
    check(gradient.stops.size() <= stopLimit, "gradient-stop-limit");
    check(!gradient.stops.empty(), "empty-gradient");valid(gradient.start);valid(gradient.end);
    check(!same(gradient.start, gradient.end), "degenerate-gradient");
    bool ordered = true;double previous = 0;
    for (const auto& stop : gradient.stops) {
        check(std::isfinite(stop.offset) && stop.offset >= 0 && stop.offset <= 1, "invalid-gradient-stop");
        for (double channel : stop.rgba) check(std::isfinite(channel) && channel >= 0 && channel <= 1,
                                               "invalid-gradient-stop");
        ordered &= previous <= stop.offset;previous = stop.offset;
    }
    return ordered;
}
void sortStops(LinearGradient& gradient) {
    // Bounded stable insertion sort avoids library-dependent sort fallbacks.
    for (std::size_t i = 1; i < gradient.stops.size(); ++i)
        for (std::size_t j = i; j > 0 && gradient.stops[j].offset < gradient.stops[j-1].offset; --j)
            std::swap(gradient.stops[j], gradient.stops[j-1]);
}
std::array<double,4> sampleStops(const LinearGradient& gradient, Point point) {
    const auto axis = sub(gradient.end, gradient.start), p = sub(point, gradient.start);
    const double t = dot(p, axis) / dot(axis, axis);check(std::isfinite(t), "precision-limit");
    const auto right = std::upper_bound(gradient.stops.begin(), gradient.stops.end(), t,
        [](double value, const GradientStop& stop) { return value < stop.offset; });
    if (right == gradient.stops.begin()) return right->rgba;
    if (right == gradient.stops.end()) return gradient.stops.back().rgba;
    const auto& a = *(right-1);const auto& b = *right;const double f = (t-a.offset)/(b.offset-a.offset);
    std::array<double,4> color;for (unsigned i = 0; i < 4; ++i) color[i] = a.rgba[i]*(1-f)+b.rgba[i]*f;
    return color;
}
struct Segment {
    double low, high;
    std::array<double,4> start, end;
};
struct GradientPoint { Point point; double t; };

std::array<double,4> colorAt(const Segment& segment, double t) {
    auto color = segment.start;
    if (segment.high > segment.low) {
        const double fraction = std::clamp((t - segment.low) / (segment.high - segment.low), 0., 1.);
        for (unsigned channel = 0; channel < color.size(); ++channel)
            color[channel] = segment.start[channel] * (1 - fraction) + segment.end[channel] * fraction;
    }
    return color;
}
}

LinearGradient prepareLinearGradient(const LinearGradient& gradient, std::size_t stopLimit) {
    const bool ordered = validateGradient(gradient, stopLimit);auto prepared = gradient;
    if (!ordered) sortStops(prepared);
    return prepared;
}

std::array<double,4> sampleGradient(const LinearGradient& prepared, Point point) {
    // Validate mutable snapshots; sorted input needs no copy, unsorted input one.
    const bool ordered = validateGradient(prepared, 1024);valid(point);
    if (ordered) return sampleStops(prepared, point);
    auto sorted = prepared;
    sortStops(sorted);
    return sampleStops(sorted, point);
}

PreparedGradientFill prepareGradientFill(const PathCommand& command, const LinearGradient& gradient,
                                         FillRule rule, FillLimits limits, double inputPositionBound) {
    check(std::isfinite(inputPositionBound) && inputPositionBound >= 0 && inputPositionBound <= 1.0/64,
          "invalid-boundary-error");
    check(rule == FillRule::EvenOdd || rule == FillRule::NonZero, "invalid-fill-rule");
    check(limits.vertices <= MaxFrameElements && limits.work <= 4*MaxFrameElements, "invalid-limits");
    const auto n = gradient.stops.size();
    check(n <= limits.work, "fill-work-limit");
    check(n <= 1024, "gradient-stop-limit");
    // Bound validation and insertion sorting before copying or sorting the stops.
    const std::size_t work = n * (n + 3) / 2;
    check(work <= limits.work, "fill-work-limit");
    limits.work -= work;
    auto prepared = prepareLinearGradient(gradient);
    auto fill = prepareFill(command, rule, limits, inputPositionBound);
    fill.visited += work;
    return {std::move(fill), std::move(prepared)};
}

GradientMesh prepareGradientMesh(const PreparedGradientFill& prepared, GradientMeshLimits limits) {
    GradientMesh mesh;
    const auto& fill = prepared.fill;
    check(limits.vertices <= MaxFrameElements && limits.work <= MaxFrameElements, "invalid-gradient-limits");
    check(std::isfinite(fill.positionBound) && fill.positionBound >= 0 && fill.positionBound <= .25,
          "invalid-position-bound");
    check(fill.triangles.size() <= MaxFrameElements / 3, "vertex-limit");
    if (fill.triangles.empty()) return mesh;

    std::size_t work = 0;
    const auto charge = [&](std::size_t count = 1) {
        check(count <= limits.work - work, "gradient-work-limit");
        work += count;
    };
    const auto stopCount = prepared.gradient.stops.size();
    check(stopCount > 0, "empty-gradient");
    check(stopCount <= 1024, "gradient-stop-limit");
    charge(stopCount * (stopCount + 3) / 2); // Validation and bounded insertion sorting.

    const auto gradient = prepareLinearGradient(prepared.gradient);
    const double dx = gradient.end.x - gradient.start.x;
    const double dy = gradient.end.y - gradient.start.y;
    const double length = std::hypot(dx, dy);
    check(std::isfinite(length) && length > 0, "degenerate-gradient");
    const double denominator = dx * dx + dy * dy;
    check(std::isfinite(denominator) && denominator > 0, "precision-limit");
    const auto parameter = [&](Point point) {
        const double t = ((point.x - gradient.start.x) * dx + (point.y - gradient.start.y) * dy) / denominator;
        check(std::isfinite(t), "precision-limit");
        return t;
    };

    const auto& stops = gradient.stops;
    std::vector<Segment> segments;
    segments.reserve(stops.size() + 1);
    segments.push_back({-INFINITY, stops.front().offset, stops.front().rgba, stops.front().rgba});
    for (std::size_t i = 1; i < stops.size(); ++i) {
        if (stops[i - 1].offset < stops[i].offset)
            segments.push_back({stops[i - 1].offset, stops[i].offset,
                                stops[i - 1].rgba, stops[i].rgba});
    }
    segments.push_back({stops.back().offset, INFINITY, stops.back().rgba, stops.back().rgba});

    std::vector<GradientPoint> polygon, scratch;
    polygon.reserve(6);
    scratch.reserve(6);
    for (const auto& triangle : fill.triangles) {
        charge(3);
        std::array<GradientPoint,3> source;
        double low = INFINITY, high = -INFINITY;
        for (unsigned i = 0; i < source.size(); ++i) {
            const auto point = triangle[i];
            check(std::isfinite(point.x) && std::isfinite(point.y) &&
                  std::abs(point.x) <= 1e8 && std::abs(point.y) <= 1e8, "precision-limit");
            source[i] = {point, parameter(point)};
            low = std::min(low, source[i].t);
            high = std::max(high, source[i].t);
        }

        std::size_t first = 0, last = segments.size();
        while (first < last) {
            charge();
            const auto middle = first + (last - first) / 2;
            if (segments[middle].high < low) first = middle + 1;
            else last = middle;
        }
        for (auto i = first; i < segments.size() && segments[i].low <= high; ++i) {
            charge();
            const auto& segment = segments[i];
            polygon.assign(source.begin(), source.end());
            const auto clip = [&](double edge, bool above, std::vector<GradientPoint>& input,
                                  std::vector<GradientPoint>& output) {
                output.clear();
                if (input.empty()) return;
                const auto inside = [&](double t) { return above ? t >= edge : t <= edge; };
                auto previous = input.back();
                bool previousInside = inside(previous.t);
                for (const auto& current : input) {
                    charge();
                    const bool currentInside = inside(current.t);
                    if (currentInside != previousInside) {
                        const double deltaT = current.t - previous.t;
                        const double fraction = (edge - previous.t) / deltaT;
                        check(std::isfinite(deltaT) && deltaT != 0 && std::isfinite(fraction) &&
                              fraction >= 0 && fraction <= 1, "precision-limit");
                        const Point delta{current.point.x - previous.point.x,
                                          current.point.y - previous.point.y};
                        const Point point{std::fma(delta.x, fraction, previous.point.x),
                                          std::fma(delta.y, fraction, previous.point.y)};
                        const double scale = std::max({1., std::abs(previous.point.x), std::abs(previous.point.y),
                            std::abs(current.point.x), std::abs(current.point.y), std::abs(gradient.start.x),
                            std::abs(gradient.start.y), std::abs(gradient.end.x), std::abs(gradient.end.y)});
                        const double tError = 64 * std::numeric_limits<double>::epsilon() *
                                              (scale / length + std::abs(edge) + 1);
                        const double dError = 2 * tError;
                        const double denominator = std::abs(deltaT) - dError;
                        check(denominator > 0 && std::isfinite(point.x) && std::isfinite(point.y),
                              "precision-limit");
                        const double fractionError = dError * (1 + 2 * std::abs(fraction)) / denominator;
                        const double error = std::nextafter(std::hypot(delta.x, delta.y) * fractionError +
                            64 * std::numeric_limits<double>::epsilon() * scale,
                            std::numeric_limits<double>::infinity());
                        mesh.positionBound = std::max(mesh.positionBound, error);
                        if (fraction > 0 && fraction < 1) output.push_back({point, edge});
                    }
                    if (currentInside) output.push_back(current);
                    previous = current;
                    previousInside = currentInside;
                }
            };

            if (std::isfinite(segment.low)) {
                clip(segment.low, true, polygon, scratch);
                polygon.swap(scratch);
            }
            if (std::isfinite(segment.high)) {
                clip(segment.high, false, polygon, scratch);
                polygon.swap(scratch);
            }
            for (std::size_t n = 1; n + 1 < polygon.size(); ++n) {
                charge(3);
                check(mesh.triangles.size() < limits.vertices / 3, "vertex-limit");
                mesh.triangles.push_back({{{polygon[0].point, colorAt(segment, polygon[0].t)},
                    {polygon[n].point, colorAt(segment, polygon[n].t)},
                    {polygon[n + 1].point, colorAt(segment, polygon[n + 1].t)}}});
            }
        }
    }
    mesh.positionBound = std::nextafter(mesh.positionBound, std::numeric_limits<double>::infinity());
    check(std::nextafter(fill.positionBound + mesh.positionBound,
                         std::numeric_limits<double>::infinity()) <= .25, "precision-limit");
    return mesh;
}
}}}
