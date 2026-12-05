#pragma once
#include "painters/renderframe.h"
#include <rhi/qrhi.h>
#include <memory>

namespace lc { namespace rhi { namespace detail {
std::size_t coverageResolveCount(const viewer::render::Frame& frame);

// Owns buffers and pipelines for a device, but never begins or ends its frame.
class Executor {
public:
    struct Counts { unsigned draws = 0, indexed = 0; };
    Executor();
    void releaseTarget();
    void prepare(QRhi* device, QRhiRenderTarget* target, const viewer::render::Frame& frame);
    Counts render(QRhiCommandBuffer* commands, QRhiRenderTarget* target,
                  const viewer::render::Frame& frame);
    QByteArray shaderIdentity() const;
private:
    QRhiGraphicsPipeline* pipelineFor(const viewer::render::DrawRange& draw) const;
    QShader vertex, fragment, straightFragment;
    QRhi* device = nullptr;
    QRhiRenderPassDescriptor* pass = nullptr;
    std::unique_ptr<QRhiBuffer> vertices, indices, uniforms;
    std::unique_ptr<QRhiShaderResourceBindings> bindings;
    std::unique_ptr<QRhiGraphicsPipeline> pipeline, unionPipeline, maskedUnionPipeline,
        straightPipeline, unionStraightPipeline, maskPipeline, clearStencil;
};
}}}
