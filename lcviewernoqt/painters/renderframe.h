#pragma once
#include "renderlimits.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lc { namespace viewer { namespace render {
// Private prepared-drawing boundary. Model/path preparation remains CPU-only.
// Vertices use target pixel coordinates and SDR RGBA, not CAD doubles.
struct Vertex { float x, y, r, g, b, a; };
struct VertexRange { std::size_t first = 0, count = 0; };
// Triangles blend each primitive; Union resolves arbitrary overlap with one
// constant color; PartitionedUnion resolves a non-overlapping colored mesh once.
enum class Coverage { Triangles, Union, PartitionedUnion };
constexpr bool resolvesCoverage(Coverage coverage) noexcept {
    return coverage == Coverage::Union || coverage == Coverage::PartitionedUnion;
}
// Straight channels are interpolated first, then premultiplied by the RHI shader.
enum class ColorEncoding { Premultiplied, Straight };
struct DrawRange {
    std::size_t first = 0, count = 0; // vertex or index offsets, not byte offsets
    bool indexed = false;
    Coverage coverage = Coverage::Triangles;
    ColorEncoding colorEncoding = ColorEncoding::Premultiplied;
    // Optional non-indexed stencil mask in the same vertex buffer.
    VertexRange stencilMask;
    bool hasStencilMask() const noexcept { return stencilMask.count != 0; }
};
struct Frame {
    int width = 0, height = 0;
    std::array<float, 4> clear{{0, 0, 0, 1}}; // always premultiplied
    std::vector<Vertex> vertices;
    // UInt32 triangle indices. In implicit single-batch mode, empty selects
    // non-indexed triangles; explicit draws can use either kind of range.
    std::vector<std::uint32_t> indices;
    // Empty preserves the single-batch behavior above. Otherwise ranges are
    // drawn in order and may mix indexed and non-indexed triangle lists.
    std::vector<DrawRange> draws;
};
// Either zero dimension suspends the target; suspended frames contain no mesh.
void validateFrame(const Frame& frame);
struct Snapshot {
    int width = 0, height = 0;
    // Owned, tight RGBA8 rows, top-left origin, premultiplied alpha.
    std::vector<std::uint8_t> rgba;
    // Accepted command counts, published only after completed readback. A
    // suspended target has no pixels, no commands and targetReady == false.
    unsigned drawCount = 0, indexedDrawCount = 0;
    bool targetReady = false;
};
}}}
