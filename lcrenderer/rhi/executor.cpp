#include "executor_p.h"
#include "shader_p.h"
#include <QCryptographicHash>
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace lc { namespace rhi { namespace detail {
namespace {
using viewer::render::ColorEncoding;
using viewer::render::Frame;
using viewer::render::Vertex;
using viewer::render::resolvesCoverage;

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

std::size_t coverageResolveCount(const Frame& frame) {
    return std::count_if(frame.draws.begin(), frame.draws.end(),
        [](const auto& draw) { return resolvesCoverage(draw.coverage); });
}
bool needsStencilClear(const Frame& frame) {
    return coverageResolveCount(frame) > 255 || std::any_of(frame.draws.begin(), frame.draws.end(),
        [](const auto& draw) { return draw.hasStencilMask(); });
}

static_assert(sizeof(Vertex) == 6 * sizeof(float), "RHI vertex layout must be packed floats");

Executor::Executor()
    : vertex(resourceShader(":/librecad/rhi/triangles.vert.qsb", QShader::VertexStage)),
      fragment(resourceShader(":/librecad/rhi/triangles.frag.qsb", QShader::FragmentStage)),
      straightFragment(resourceShader(":/librecad/rhi/triangles_straight.frag.qsb", QShader::FragmentStage)) {}

void Executor::releaseTarget() {
    clearStencil.reset(); maskPipeline.reset(); unionStraightPipeline.reset(); straightPipeline.reset();
    maskedUnionPipeline.reset(); unionPipeline.reset(); pipeline.reset(); pass = nullptr;
}

void Executor::prepare(QRhi* rhi, QRhiRenderTarget* target, const Frame& frame) {
    require(!device || device == rhi, "Executor cannot cross device owners");
    device = rhi;
    const auto unions = coverageResolveCount(frame);
    const bool masked = std::any_of(frame.draws.begin(), frame.draws.end(),
        [](const auto& draw) { return draw.hasStencilMask(); });
    const std::size_t extra = needsStencilClear(frame) ? 3 : 0;
    require(frame.vertices.size() <= std::size_t(std::numeric_limits<int>::max()) / sizeof(Vertex) - extra &&
            frame.indices.size() <= std::size_t(std::numeric_limits<int>::max()) / sizeof(std::uint32_t),
            "RHI buffer size exceeds supported range");
    const int required = std::max(int(sizeof(Vertex)), int((frame.vertices.size() + extra) * sizeof(Vertex)));
    if (!vertices || vertices->size() < quint32(required)) {
        vertices.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::VertexBuffer, required));
        require(vertices && vertices->create(), "RHI vertex allocation failed");
    }
    const int indexBytes = int(frame.indices.size() * sizeof(std::uint32_t));
    if (indexBytes && (!indices || indices->size() < quint32(indexBytes))) {
        indices.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::IndexBuffer, indexBytes));
        require(indices && indices->create(), "RHI index allocation failed");
    }
    if (!uniforms) {
        uniforms.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 64));
        require(uniforms->create(), "RHI uniform allocation failed");
        bindings.reset(rhi->newShaderResourceBindings());
        bindings->setBindings({QRhiShaderResourceBinding::uniformBuffer(0,
            QRhiShaderResourceBinding::VertexStage, uniforms.get())});
        require(bindings->create(), "RHI bindings creation failed");
    }
    if (pass != target->renderPassDescriptor()) releaseTarget();
    enum class PipelineKind { Triangles, Union, MaskedUnion, Mask, ClearStencil };
    auto createPipeline = [&](PipelineKind kind, ColorEncoding encoding = ColorEncoding::Premultiplied) {
        std::unique_ptr<QRhiGraphicsPipeline> result(rhi->newGraphicsPipeline());
        require(bool(result), "RHI pipeline allocation failed");
        result->setShaderStages({{QRhiShaderStage::Vertex, vertex},
            {QRhiShaderStage::Fragment, encoding == ColorEncoding::Straight ? straightFragment : fragment}});
        QRhiVertexInputLayout layout;
        layout.setBindings({{sizeof(Vertex)}});
        layout.setAttributes({{0, 0, QRhiVertexInputAttribute::Float2, 0},
                              {0, 1, QRhiVertexInputAttribute::Float4, 2 * sizeof(float)}});
        result->setVertexInputLayout(layout);
        result->setCullMode(QRhiGraphicsPipeline::None);
        result->setDepthTest(false); result->setDepthWrite(false);
        QRhiGraphicsPipeline::TargetBlend blend;
        blend.enable = true;
        blend.srcColor = blend.srcAlpha = QRhiGraphicsPipeline::One;
        blend.dstColor = blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        if (kind == PipelineKind::Mask || kind == PipelineKind::ClearStencil)
            blend.colorWrite = QRhiGraphicsPipeline::ColorMask{};
        result->setTargetBlends({blend});
        if (kind != PipelineKind::Triangles) {
            result->setFlags(QRhiGraphicsPipeline::UsesStencilRef);
            result->setStencilTest(true);
            QRhiGraphicsPipeline::StencilOpState operation;
            operation.compareOp = kind == PipelineKind::Union ? QRhiGraphicsPipeline::NotEqual :
                (kind == PipelineKind::MaskedUnion ? QRhiGraphicsPipeline::Equal : QRhiGraphicsPipeline::Always);
            operation.passOp = kind == PipelineKind::MaskedUnion
                ? QRhiGraphicsPipeline::IncrementAndClamp : QRhiGraphicsPipeline::Replace;
            result->setStencilFront(operation); result->setStencilBack(operation);
            result->setStencilReadMask(0xff); result->setStencilWriteMask(0xff);
        }
        result->setShaderResourceBindings(bindings.get());
        result->setRenderPassDescriptor(target->renderPassDescriptor());
        result->setSampleCount(1);
        require(result->create(), "RHI pipeline creation failed");
        return result;
    };
    if (!pipeline) pipeline = createPipeline(PipelineKind::Triangles);
    if (unions && !unionPipeline) unionPipeline = createPipeline(PipelineKind::Union);
    if (masked && !maskedUnionPipeline) maskedUnionPipeline = createPipeline(PipelineKind::MaskedUnion);
    if (masked && !maskPipeline) maskPipeline = createPipeline(PipelineKind::Mask);
    const bool straight = std::any_of(frame.draws.begin(), frame.draws.end(),
        [](const auto& draw) { return draw.colorEncoding == ColorEncoding::Straight; });
    const bool straightUnion = std::any_of(frame.draws.begin(), frame.draws.end(),
        [](const auto& draw) {
            return draw.colorEncoding == ColorEncoding::Straight && resolvesCoverage(draw.coverage);
        });
    if (straight && !straightPipeline) straightPipeline = createPipeline(PipelineKind::Triangles, ColorEncoding::Straight);
    if (straightUnion && !unionStraightPipeline)
        unionStraightPipeline = createPipeline(PipelineKind::Union, ColorEncoding::Straight);
    if (extra && !clearStencil) clearStencil = createPipeline(PipelineKind::ClearStencil);
    pass = target->renderPassDescriptor();
}

Executor::Counts Executor::render(QRhiCommandBuffer* cb, QRhiRenderTarget* target, const Frame& frame) {
    Counts counts;
    auto* updates = device->nextResourceUpdateBatch();
    QMatrix4x4 matrix = device->clipSpaceCorrMatrix();
    matrix.ortho(0, float(frame.width), float(frame.height), 0, -1, 1);
    updates->updateDynamicBuffer(uniforms.get(), 0, 64, matrix.constData());
    if (!frame.vertices.empty())
        updates->updateDynamicBuffer(vertices.get(), 0, int(frame.vertices.size() * sizeof(Vertex)), frame.vertices.data());
    if (needsStencilClear(frame)) {
        // This triangle covers every pixel centre without touching color.
        const Vertex clear[] = {{0, 0, 0, 0, 0, 0}, {2.f * frame.width, 0, 0, 0, 0, 0},
                                {0, 2.f * frame.height, 0, 0, 0, 0}};
        updates->updateDynamicBuffer(vertices.get(), int(frame.vertices.size() * sizeof(Vertex)), sizeof(clear), clear);
    }
    if (!frame.indices.empty())
        updates->updateDynamicBuffer(indices.get(), 0, int(frame.indices.size() * sizeof(std::uint32_t)), frame.indices.data());
    cb->beginPass(target, QColor::fromRgbF(frame.clear[0], frame.clear[1], frame.clear[2], frame.clear[3]), {1, 0}, updates);
    cb->setGraphicsPipeline(pipeline.get()); cb->setShaderResources(bindings.get());
    cb->setViewport({0, 0, float(frame.width), float(frame.height)});
    if (!frame.vertices.empty()) {
        const QRhiCommandBuffer::VertexInput input(vertices.get(), 0);
        cb->setVertexInput(0, 1, &input, frame.indices.empty() ? nullptr : indices.get(), 0,
                           QRhiCommandBuffer::IndexUInt32);
        if (frame.draws.empty()) {
            if (frame.indices.empty()) cb->draw(quint32(frame.vertices.size()));
            else { cb->drawIndexed(quint32(frame.indices.size())); ++counts.indexed; }
            ++counts.draws;
        } else {
            unsigned reference = 0;
            for (const auto& draw : frame.draws) {
                const bool unionDraw = resolvesCoverage(draw.coverage);
                if (draw.hasStencilMask()) {
                    // Mask and ink union use private stencil values 1 and 2;
                    // clear old command coverage without touching color.
                    cb->setGraphicsPipeline(clearStencil.get()); cb->setShaderResources(bindings.get());
                    cb->setStencilRef(0); cb->draw(3, 1, quint32(frame.vertices.size()));
                    cb->setGraphicsPipeline(maskPipeline.get()); cb->setShaderResources(bindings.get());
                    cb->setStencilRef(1);
                    cb->draw(quint32(draw.stencilMask.count), 1, quint32(draw.stencilMask.first));
                    cb->setGraphicsPipeline(maskedUnionPipeline.get()); cb->setShaderResources(bindings.get());
                    cb->setStencilRef(1); reference = 2;
                } else if (unionDraw && reference == 255) {
                    cb->setGraphicsPipeline(clearStencil.get()); cb->setShaderResources(bindings.get());
                    cb->setStencilRef(0); cb->draw(3, 1, quint32(frame.vertices.size())); reference = 0;
                }
                if (!draw.hasStencilMask()) {
                    cb->setGraphicsPipeline(pipelineFor(draw)); cb->setShaderResources(bindings.get());
                    if (unionDraw) cb->setStencilRef(++reference);
                }
                if (draw.indexed) { cb->drawIndexed(quint32(draw.count), 1, quint32(draw.first)); ++counts.indexed; }
                else cb->draw(quint32(draw.count), 1, quint32(draw.first));
                ++counts.draws;
            }
        }
    }
    cb->endPass();
    return counts;
}

QByteArray Executor::shaderIdentity() const {
    return QCryptographicHash::hash(vertex.serialized() + fragment.serialized() + straightFragment.serialized(),
                                    QCryptographicHash::Sha256).toHex();
}

QRhiGraphicsPipeline* Executor::pipelineFor(const viewer::render::DrawRange& draw) const {
    const bool coverage = resolvesCoverage(draw.coverage);
    if (draw.colorEncoding == ColorEncoding::Straight)
        return coverage ? unionStraightPipeline.get() : straightPipeline.get();
    return coverage ? unionPipeline.get() : pipeline.get();
}
}}}
