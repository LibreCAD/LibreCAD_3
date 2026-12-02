#pragma once
#include <cstddef>
#include <limits>

namespace lc { namespace cli {
// The C callback must not overflow or let a C++ allocation exception escape.
template<class Append>
std::size_t appendCurlBytes(const void* data, std::size_t size, std::size_t count, Append append) noexcept {
    if (count && size > (std::numeric_limits<std::size_t>::max)()/count) return 0;
    const std::size_t bytes=size*count;
    if (!bytes || !data) return 0;
    try { append(static_cast<const char*>(data),bytes); return bytes; }
    catch (...) { return 0; }
}
}}
