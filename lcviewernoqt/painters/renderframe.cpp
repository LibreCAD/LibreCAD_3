#include "renderframe.h"
#include <cmath>
#include <stdexcept>

namespace lc { namespace viewer { namespace render {
void validateFrame(const Frame& f) {
    if (f.width < 0 || f.height < 0 || f.width > MaxFrameDimension || f.height > MaxFrameDimension ||
        std::uint64_t(f.width) * std::uint64_t(f.height) > MaxFramePixels ||
        f.vertices.size() > MaxFrameElements || f.indices.size() > MaxFrameElements ||
        f.draws.size() > MaxFrameElements ||
        (f.draws.empty() && (f.indices.empty() ? f.vertices.size() % 3 != 0 : f.indices.size() % 3 != 0)) ||
        ((f.width == 0 || f.height == 0) && (!f.vertices.empty() || !f.indices.empty() || !f.draws.empty())))
        throw std::invalid_argument("Invalid frame dimensions or triangle resource limit");
    const auto color = [](float r, float g, float b, float a, bool premultiplied) {
        return std::isfinite(r) && std::isfinite(g) && std::isfinite(b) && std::isfinite(a) &&
               r >= 0 && r <= 1 && g >= 0 && g <= 1 && b >= 0 && b <= 1 && a >= 0 && a <= 1 &&
               (!premultiplied || (r <= a && g <= a && b <= a));
    };
    if (!color(f.clear[0], f.clear[1], f.clear[2], f.clear[3], true))
        throw std::invalid_argument("Frame clear requires premultiplied finite RGBA");
    for (auto index : f.indices)
        if (index >= f.vertices.size()) throw std::invalid_argument("Frame triangle index is out of range");
    for (const auto& v : f.vertices)
        if (!std::isfinite(v.x) || !std::isfinite(v.y) || std::abs(v.x) > 1e8f || std::abs(v.y) > 1e8f ||
            !color(v.r, v.g, v.b, v.a, false))
            throw std::invalid_argument("Frame vertex requires finite coordinates and RGBA in [0,1]");
    if (f.draws.empty()) for (const auto& v : f.vertices)
        if (!color(v.r, v.g, v.b, v.a, true))
            throw std::invalid_argument("Implicit frame draw requires premultiplied RGBA");

    std::size_t referenced = 0;
    for (const auto& draw : f.draws) {
        const std::size_t size = draw.indexed ? f.indices.size() : f.vertices.size();
        if ((draw.coverage != Coverage::Triangles && draw.coverage != Coverage::Union &&
             draw.coverage != Coverage::PartitionedUnion) ||
            (draw.colorEncoding != ColorEncoding::Premultiplied && draw.colorEncoding != ColorEncoding::Straight) ||
            draw.count == 0 || draw.count % 3 != 0 || draw.first > size || draw.count > size - draw.first ||
            draw.count > MaxFrameElements - referenced ||
            (draw.hasStencilMask() && (draw.indexed || draw.coverage != Coverage::Union ||
             draw.stencilMask.count % 3 != 0 ||
             draw.colorEncoding != ColorEncoding::Premultiplied ||
             draw.stencilMask.first > f.vertices.size() ||
             draw.stencilMask.count > f.vertices.size() - draw.stencilMask.first ||
             draw.stencilMask.count > MaxFrameElements - referenced - draw.count ||
             (draw.stencilMask.first < draw.first + draw.count &&
              draw.first < draw.stencilMask.first + draw.stencilMask.count))) ||
            (!draw.hasStencilMask() && draw.stencilMask.first))
            throw std::invalid_argument("Invalid frame draw range or resource limit");
        referenced += draw.count;
        referenced += draw.stencilMask.count;
        const Vertex& first = f.vertices[draw.indexed ? f.indices[draw.first] : draw.first];
        for (std::size_t i = 0; i < draw.count; ++i) {
            const auto& v = f.vertices[draw.indexed ? f.indices[draw.first + i] : draw.first + i];
            if (!color(v.r, v.g, v.b, v.a, draw.colorEncoding == ColorEncoding::Premultiplied))
                throw std::invalid_argument("Frame draw color encoding mismatch");
            if (draw.coverage == Coverage::Union &&
                (v.r != first.r || v.g != first.g || v.b != first.b || v.a != first.a))
                throw std::invalid_argument("Union coverage requires one constant color");
        }
    }
}
}}}
