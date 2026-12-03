#pragma once
#include <cstddef>
#include <cstdint>

namespace lc { namespace viewer { namespace render {
// Initial private resource policy, not an accepted hardware/support floor.
constexpr int MaxFrameDimension = 16384;
constexpr std::uint64_t MaxFramePixels = 1u << 24;
constexpr std::size_t MaxFrameElements = 1u << 20;
}}}
