#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <ostream>
#include <string>
#include <vector>

namespace lc { namespace cli {
// Explicit type takes precedence over filename extension. An extensionless
// filename denotes TGA. ASCII-only comparison avoids locale and signed-char UB.
inline bool acceptsTga(const std::string& explicitType, const std::string& extension) {
    const auto& type=explicitType.empty() ? extension : explicitType;
    if (type.empty()) return true;
    const std::size_t begin=type[0]=='.' ? 1 : 0;
    if (type.size()-begin!=3) return false;
    const auto lower=[](char c) { return c>='A' && c<='Z' ? char(c-'A'+'a') : c; };
    return lower(type[begin])=='t' && lower(type[begin+1])=='g' && lower(type[begin+2])=='a';
}
inline bool framebufferFits(int width, int height, int actualWidth, int actualHeight) {
    return width>0 && height>0 && actualWidth>=width && actualHeight>=height;
}
// OpenGL BGR bytes in bottom-left row order, matching a 24-bit TGA descriptor.
inline bool tgaByteCount(int width, int height, std::size_t& bytes) {
    if (width <= 0 || height <= 0 || width > 65535 || height > 65535) return false;
    const auto w = std::size_t(width), h = std::size_t(height);
    if (w > (std::numeric_limits<std::size_t>::max)()/3 ||
        h > (std::numeric_limits<std::size_t>::max)()/(w*3)) return false;
    const auto count = w*3*h;
    if (count > std::size_t((std::numeric_limits<std::streamsize>::max)())) return false;
    bytes = count;
    return true;
}
inline bool writeTga(std::ostream& out, int width, int height, const std::vector<std::uint8_t>& pixels) {
    std::size_t bytes = 0;
    if (!tgaByteCount(width,height,bytes) || pixels.size()!=bytes) return false;
    std::array<std::uint8_t,18> header{};
    header[2]=2; // Uncompressed true-color; no color map or image ID.
    header[12]=std::uint8_t(width & 255); header[13]=std::uint8_t((width >> 8) & 255);
    header[14]=std::uint8_t(height & 255); header[15]=std::uint8_t((height >> 8) & 255);
    header[16]=24; // Descriptor zero: bottom-left origin.
    out.write(reinterpret_cast<const char*>(header.data()),std::streamsize(header.size()));
    out.write(reinterpret_cast<const char*>(pixels.data()),std::streamsize(bytes));
    out.flush();
    return bool(out);
}
}}
