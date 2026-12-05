#pragma once
#include <rhi/qrhi.h>
#include <cstdint>
#include <string>

namespace lc { namespace rhi { namespace detail {
// Private diagnostic policy. A name or unknown QRhi type never attests a device.
enum class MetalPlatform { None, Intel, Arm64 };
struct MetalIdentity {
    std::uint64_t registryId = 0;
    std::string registryClass;
};
MetalIdentity selectedMetalIdentity(QRhi* device);
inline std::string deviceClass(QRhiDriverInfo::DeviceType type, MetalPlatform platform,
                               const MetalIdentity& identity) {
    if (identity.registryClass == "AppleParavirtGPU")
        return platform == MetalPlatform::Arm64 && identity.registryId != 0 &&
                type == QRhiDriverInfo::IntegratedDevice
            ? "virtual" : "unknown";
    if (identity.registryId != 0 && identity.registryClass == "AppleParavirtAccelerator")
        return platform == MetalPlatform::Intel &&
                (type == QRhiDriverInfo::UnknownDevice || type == QRhiDriverInfo::VirtualDevice)
            ? "virtual" : "unknown"; // Contradictory native typing cannot qualify hardware/software.
    switch (type) {
    case QRhiDriverInfo::CpuDevice: return "software";
    case QRhiDriverInfo::IntegratedDevice: case QRhiDriverInfo::DiscreteDevice:
    case QRhiDriverInfo::ExternalDevice: return "hardware";
    default: break;
    }
    return "unknown";
}
}}}
