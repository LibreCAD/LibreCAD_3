#include "shader_p.h"
#include <QFile>
#include <QResource>
#include <rhi/qshaderdescription.h>
#include <algorithm>
#include <stdexcept>

// Keep the initializer at global scope (Q_INIT_RESOURCE's namespace contract).
static void initializeRhiResourceObject() { Q_INIT_RESOURCE(lc_rhi_shaders); }

namespace lc { namespace rhi { namespace detail {
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

void initializeResources() {
    static const bool initialized = [] { initializeRhiResourceObject(); return true; }();
    (void)initialized;
}

QShader checkedShader(const QByteArray& bytes, QShader::Stage stage) {
    const auto shader = QShader::fromSerialized(bytes);
    require(shader.isValid() && shader.stage() == stage,
            "Missing, corrupt or wrong-stage RHI shader package");
    require(!shader.shader(QShaderKey(QShader::SpirvShader, QShaderVersion(100))).shader().isEmpty() &&
            !shader.shader(QShaderKey(QShader::MslShader, QShaderVersion(12))).shader().isEmpty(),
            "RHI shader lacks required SPIR-V/MSL variants");
    for (const auto& key : shader.availableShaders())
        require(key.sourceVariant() == QShader::StandardShader &&
                ((key.source() == QShader::SpirvShader && key.sourceVersion() == QShaderVersion(100)) ||
                 (key.source() == QShader::MslShader && key.sourceVersion() == QShaderVersion(12))),
                "Unexpected RHI shader language/version/variant");

    const auto description = shader.description();
    require(description.isValid() && description.combinedImageSamplers().isEmpty() &&
            description.storageBlocks().isEmpty() && description.pushConstantBlocks().isEmpty() &&
            description.storageImages().isEmpty() && description.separateImages().isEmpty() &&
            description.separateSamplers().isEmpty(), "Unexpected RHI shader bindings");
    const auto variables = [](const auto& actual, std::initializer_list<QShaderDescription::VariableType> types) {
        if (actual.size() != int(types.size())) return false;
        int location = 0;
        for (auto type : types) {
            const auto it = std::find_if(actual.cbegin(), actual.cend(),
                [&](const auto& variable) { return variable.location == location; });
            if (it == actual.cend() || it->type != type || !it->arrayDims.isEmpty()) return false;
            ++location;
        }
        return true;
    };
    using D = QShaderDescription;
    require(variables(description.outputVariables(), {D::Vec4}), "RHI shader output layout mismatch");
    if (stage == QShader::VertexStage) {
        require(variables(description.inputVariables(), {D::Vec2, D::Vec4}) &&
                description.uniformBlocks().size() == 1, "RHI vertex input/uniform layout mismatch");
        const auto uniform = description.uniformBlocks().first();
        require(uniform.binding == 0 && uniform.descriptorSet == 0 && uniform.size == 64 &&
                uniform.members.size() == 1 && uniform.members.first().type == D::Mat4 &&
                uniform.members.first().offset == 0 && uniform.members.first().size == 64 &&
                uniform.members.first().matrixStride == 16 && !uniform.members.first().matrixIsRowMajor &&
                uniform.members.first().arrayDims.isEmpty() && uniform.members.first().structMembers.isEmpty(),
                "RHI uniform packing mismatch");
    } else {
        require(stage == QShader::FragmentStage && variables(description.inputVariables(), {D::Vec4}) &&
                description.uniformBlocks().isEmpty(), "RHI fragment input layout mismatch");
    }
    return shader;
}

QShader resourceShader(const char* resource, QShader::Stage stage) {
    initializeResources();
    QFile file(QString::fromUtf8(resource));
    require(file.open(QIODevice::ReadOnly), "Missing embedded RHI shader resource");
    return checkedShader(file.readAll(), stage);
}
}}}
