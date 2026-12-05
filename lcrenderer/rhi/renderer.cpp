#include "renderer.h"
#include "executor_p.h"
#include "device_p.h"
#ifdef LC_RHI_TEST_FAULTS
#include "tests/faults_p.h"
#endif
#include <QGuiApplication>
#include <QVersionNumber>
#include <rhi/qrhi_platform.h>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <thread>

namespace lc { namespace rhi {
#ifdef LC_RHI_TEST_FAULTS
namespace test {
thread_local Fault activeFault = Fault::None;
thread_local unsigned callbacks = 0;
void setFault(Fault fault) { activeFault = fault; callbacks = 0; }
unsigned callbackCount() { return callbacks; }
}
#endif
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
using viewer::render::Frame;
using viewer::render::Snapshot;
}

namespace {
class OwnedFrame {
public:
    explicit OwnedFrame(QRhi* rhi) : device(rhi) {
#ifdef LC_RHI_TEST_FAULTS
        require(test::activeFault != test::Fault::Begin, "RHI begin frame failed");
#endif
        require(device->beginOffscreenFrame(&cb) == QRhi::FrameOpSuccess, "RHI begin frame failed");
    }
    ~OwnedFrame() { if (active) device->endOffscreenFrame(); }
    QRhi::FrameOpResult finish() { active = false; return device->endOffscreenFrame(); }
    QRhiCommandBuffer* cb = nullptr;
private:
    QRhi* device;
    bool active = true;
};
}

struct OffscreenRenderer::Impl {
    // These CPU result/callback owners outlive device/backend destruction, even
    // after a failed submit. Never reuse them after a terminal host failure.
    QRhiReadbackResult readback;
    bool completed = false, failed = false;
#ifndef Q_OS_MACOS
    QVulkanInstance instance;
#endif
    std::unique_ptr<QRhi> device;
    detail::Executor executor;
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> stencil;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    const std::thread::id owner = std::this_thread::get_id();
    DeviceInfo info;
    void releaseTarget() {
        // Pipelines must be released before their target/pass descriptors.
        executor.releaseTarget(); target.reset(); pass.reset(); stencil.reset(); texture.reset();
    }
    ~Impl() { releaseTarget(); }
    explicit Impl(Api api, int policyLimit) {
        require(qobject_cast<QGuiApplication*>(QCoreApplication::instance()), "RHI requires a live QGuiApplication");
        require(QString::fromLatin1(qVersion()) == QString::fromLatin1(QT_VERSION_STR), "Private RHI Qt build/runtime mismatch");
#ifdef Q_OS_MACOS
        if (api != Api::Metal) throw std::invalid_argument("This RHI provider requires Metal (no fallback)");
        QRhiMetalInitParams params;
        device.reset(QRhi::create(QRhi::Metal, &params));
#else
        if (api != Api::Vulkan) throw std::invalid_argument("This RHI provider requires Vulkan (no fallback)");
        instance.setApiVersion(instance.supportedApiVersion() >= QVersionNumber(1, 1)
                               ? QVersionNumber(1, 1) : QVersionNumber(1, 0));
        instance.setExtensions(QRhiVulkanInitParams::preferredInstanceExtensions());
        require(instance.create(), "RHI Vulkan instance creation failed");
        QRhiVulkanInitParams params; params.inst = &instance;
        device.reset(QRhi::create(QRhi::Vulkan, &params));
#endif
        require(bool(device), "Requested RHI device creation failed (no fallback)");
        require(device->backend() == (api == Api::Metal ? QRhi::Metal : QRhi::Vulkan), "RHI backend mismatch");
        require(device->isTextureFormatSupported(QRhiTexture::RGBA8, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource) &&
                device->supportedSampleCounts().contains(1) && device->resourceLimit(QRhi::MaxUniformBufferRange) >= 64,
                "RHI device lacks required RGBA8/readback/uniform capabilities");
        const int minimum = device->resourceLimit(QRhi::TextureSizeMin);
        const int maximum = device->resourceLimit(QRhi::TextureSizeMax);
        require(minimum > 0 && maximum >= minimum, "Unavailable RHI texture capability limits");
        if (policyLimit < minimum) throw std::invalid_argument("Texture policy is below the device minimum");
        const auto native = device->driverInfo();
        const auto identity = detail::selectedMetalIdentity(device.get());
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_X86_64)
        const auto metalPlatform = api == Api::Metal ? detail::MetalPlatform::Intel : detail::MetalPlatform::None;
#elif defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
        const auto metalPlatform = api == Api::Metal ? detail::MetalPlatform::Arm64 : detail::MetalPlatform::None;
#else
        constexpr auto metalPlatform = detail::MetalPlatform::None;
#endif
        const auto kind = detail::deviceClass(native.deviceType, metalPlatform, identity);
        info = {api, QString::fromUtf8(native.deviceName).toStdString(), kind, qVersion(),
                executor.shaderIdentity().toStdString(), minimum, maximum, std::min(policyLimit, maximum),
                int(native.deviceType), identity.registryId ? std::to_string(identity.registryId) : "", identity.registryClass};
    }
    void checkOwner() const {
        if (std::this_thread::get_id() != owner) throw std::logic_error("RHI access requires its owner thread");
    }
    Snapshot render(const Frame& f) {
        checkOwner();
        require(!failed, "RHI host has a latched terminal failure");
        viewer::render::validateFrame(f); // Invalid input cannot mutate host/resources.
        if (f.width == 0 || f.height == 0) {
            releaseTarget();
            completed = false; readback = QRhiReadbackResult();
            Snapshot suspended;
            suspended.width = f.width; suspended.height = f.height;
            suspended.targetReady = bool(target);
            return suspended; // No target allocation, pass, submit or accepted pixels.
        }
        if (f.width < info.textureSizeMin || f.height < info.textureSizeMin ||
            f.width > info.textureLimit || f.height > info.textureLimit)
            throw TextureSizeLimitError(info.textureLimit, info.textureSizeMin);
        try {
            const bool needsStencil = detail::coverageResolveCount(f) != 0;
            if (!texture || texture->pixelSize() != QSize(f.width, f.height) || (needsStencil && !stencil)) {
                releaseTarget();
                texture.reset(device->newTexture(QRhiTexture::RGBA8, {f.width, f.height}, 1,
                    QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
                require(texture && texture->create(), "RHI target texture allocation failed");
                if (needsStencil) {
                    stencil.reset(device->newRenderBuffer(QRhiRenderBuffer::DepthStencil, {f.width, f.height}, 1));
                    require(stencil && stencil->create(), "RHI stencil allocation failed");
                }
                QRhiTextureRenderTargetDescription description{QRhiColorAttachment(texture.get())};
                if (stencil) description.setDepthStencilBuffer(stencil.get());
                target.reset(device->newTextureRenderTarget(description));
                require(bool(target), "RHI target allocation failed");
                pass.reset(target->newCompatibleRenderPassDescriptor());
                require(bool(pass), "RHI render pass allocation failed");
                target->setRenderPassDescriptor(pass.get());
                require(target->create(), "RHI render target creation failed");
            }
            executor.prepare(device.get(), target.get(), f);
            completed = false; readback = QRhiReadbackResult();
            readback.completed = [this] {
                completed = true;
#ifdef LC_RHI_TEST_FAULTS
                ++test::callbacks;
#endif
            };
            OwnedFrame frame(device.get());
#ifdef LC_RHI_TEST_FAULTS
            require(test::activeFault != test::Fault::AfterBegin, "Injected failure after RHI begin");
#endif
            const auto counts = executor.render(frame.cb, target.get(), f);
            auto* updates = device->nextResourceUpdateBatch();
            updates->readBackTexture(QRhiReadbackDescription(texture.get()), &readback);
            frame.cb->resourceUpdate(updates);
#ifdef LC_RHI_TEST_FAULTS
            require(test::activeFault != test::Fault::QueuedReadback, "Injected failure after RHI readback queue");
#endif
            const auto status = frame.finish();
#ifdef LC_RHI_TEST_FAULTS
            require(test::activeFault != test::Fault::Submit, "RHI submit failed");
            if (test::activeFault == test::Fault::IncompleteReadback) completed = false;
#endif
            require(status == QRhi::FrameOpSuccess, "RHI submit failed");
            require(completed && readback.format == QRhiTexture::RGBA8 && readback.pixelSize == QSize(f.width, f.height) &&
                    readback.data.size() == qsizetype(f.width) * f.height * 4, "Incomplete or invalid RHI readback");
            Snapshot result{f.width, f.height, std::vector<std::uint8_t>(std::size_t(f.width) * f.height * 4)};
            result.drawCount = counts.draws; result.indexedDrawCount = counts.indexed;
            result.targetReady = bool(target);
            const std::size_t stride = std::size_t(f.width) * 4;
            for (int y = 0; y < f.height; ++y) {
                const int source = device->isYUpInFramebuffer() ? f.height - 1 - y : y;
                std::memcpy(result.rgba.data() + y * stride, readback.data.constData() + source * stride, stride);
            }
            return result;
        } catch (...) { failed = true; throw; }
    }
};

OffscreenRenderer::OffscreenRenderer(Api api, int textureLimit) : impl(new Impl(api, textureLimit)) {}
OffscreenRenderer::~OffscreenRenderer() = default;
Snapshot OffscreenRenderer::render(const Frame& f) { return impl->render(f); }
DeviceInfo OffscreenRenderer::deviceInfo() const { impl->checkOwner(); return impl->info; }
std::unique_ptr<OffscreenRenderer> createOffscreenRenderer(Api api, int textureLimit) {
    if (textureLimit < 1 || textureLimit > viewer::render::MaxFrameDimension)
        throw std::invalid_argument("Texture policy must be within the CPU resource bound");
    return std::unique_ptr<OffscreenRenderer>(new OffscreenRenderer(api, textureLimit));
}
}}
