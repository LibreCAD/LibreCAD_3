#include "device_p.h"
#include <rhi/qrhi_platform.h>
#if defined(Q_OS_MACOS)
#include <IOKit/IOKitLib.h>
#include <objc/message.h>
#include <objc/runtime.h>
#endif

namespace lc { namespace rhi { namespace detail {
MetalIdentity selectedMetalIdentity(QRhi* device) {
    MetalIdentity result;
#if defined(Q_OS_MACOS)
    if (device->backend() != QRhi::Metal) return result;
    const auto* handles = static_cast<const QRhiMetalNativeHandles*>(device->nativeHandles());
    if (!handles || !handles->dev) return result;
    const id metal = reinterpret_cast<id>(handles->dev);
    const SEL registry = sel_registerName("registryID");
    if (!class_respondsToSelector(object_getClass(metal), registry)) return result;
    // registryID is a scalar uint64_t on both Metal ABIs; never inspect a different GPU.
    const auto registryId = reinterpret_cast<std::uint64_t (*)(id, SEL)>(objc_msgSend)(metal, registry);
    if (!registryId) return result;
    const auto matching = IORegistryEntryIDMatching(registryId);
    if (!matching) return result;
    const auto entry = IOServiceGetMatchingService(kIOMainPortDefault, matching); // consumes matching
    if (!entry) return result;
    std::uint64_t actualId = 0;
    io_name_t name = {};
    const bool verified = IORegistryEntryGetRegistryEntryID(entry, &actualId) == KERN_SUCCESS && actualId == registryId &&
            IOObjectGetClass(entry, name) == KERN_SUCCESS;
    IOObjectRelease(entry); // Release the native reference before potentially throwing string allocation.
    if (verified) {
        result.registryId = registryId;
        result.registryClass = name;
    }
#else
    (void)device;
#endif
    return result;
}
}}}
