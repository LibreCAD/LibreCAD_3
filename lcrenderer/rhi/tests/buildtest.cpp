#include "renderer.h"
#include "shader_p.h"
#include "device_p.h"
#include "faults_p.h"
#include "painters/pathrecorder.h"
#include "painters/pathfill.h"
#include "painters/pathgradient.h"
#include "painters/pathhatchtile.h"
#include "painters/pathstroke.h"
#include "painters/pathframe.h"
#include <QFile>
#include <QGuiApplication>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QtGui/private/qshaderdescription_p.h>
#include <gtest/gtest.h>
#include <cmath>
#include <cstdlib>
#include <future>
#include <limits>
#include <algorithm>
#include <QFileInfo>
#include <QSet>
#include <QSysInfo>
#ifdef Q_OS_MACOS
#include <mach-o/dyld.h>
#elif defined(Q_OS_WIN)
#include <QtCore/qt_windows.h>
#endif

namespace {
using lc::rhi::Api;
using lc::viewer::render::Frame;
using lc::viewer::render::Snapshot;
using lc::viewer::render::Coverage;
std::unique_ptr<QGuiApplication> app;
int appArgc = 1;
char appName[] = "lcrenderertest";
char* appArgv[] = {appName, nullptr};
#ifdef Q_OS_MACOS
const auto nativeApi = Api::Metal;
const char* apiName = "metal";
#else
const auto nativeApi = Api::Vulkan;
const char* apiName = "vulkan";
#endif
Frame ordinary(int width = 65, int height = 49) {
    Frame f; f.width = width; f.height = height; f.clear = {{0, 0, 1, 1}};
    f.vertices = {{4, 4, 1, 0, 0, 1}, {float(width - 4), 4, 1, 0, 0, 1},
                   {4, float(height - 4), 1, 0, 0, 1}};
    return f;
}
void pixel(const Snapshot& s, int x, int y, std::array<int, 4> expected) {
    ASSERT_EQ(std::size_t(s.width) * s.height * 4, s.rgba.size());
    for (int c = 0; c < 4; ++c)
        EXPECT_NEAR(expected[c], s.rgba[(std::size_t(y) * s.width + x) * 4 + c], 2) << x << ',' << y << ',' << c;
}
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
#include "provenance.h"
QByteArray contractBytes(const QString& path) {
    QFile file(path);
    check(file.open(QIODevice::ReadOnly) && file.size() > 0 && file.size() <= 2 * 1024 * 1024,
          "Missing/oversized R1 contract fixture");
    return file.readAll();
}
QJsonObject checkedContracts(const QByteArray& bytes) {
    check(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() == LC_RENDERER_CONTRACT_SHA256,
          "R1 contract fixture differs from the compiled input");
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    check(error.error == QJsonParseError::NoError && document.isObject(), "Invalid R1 contract JSON");
    const auto root = document.object();
    check(root.value("schema_version").toInt() == 1 && root.value("evidence_kind") == "renderer-contract-inputs" &&
          root.value("datasets").isObject(), "Invalid R1 contract header");
    const auto datasets = root.value("datasets").toObject();
    check(datasets.value("rhi-build-options").isObject(), "Missing R1 RHI dataset");
    return datasets;
}
QJsonObject contractDataset(const char* name) {
    const auto overridePath = qgetenv("LC_RENDERER_CONTRACT_PATH");
    return checkedContracts(contractBytes(overridePath.isEmpty() ? QString::fromUtf8(LC_RENDERER_CONTRACT_PATH)
                                                                 : QString::fromUtf8(overridePath))).value(name).toObject();
}
QJsonObject contracts() { return contractDataset("rhi-build-options"); }
QJsonValue typed(const QJsonValue& value, const char* type, const char* unit) {
    check(value.isObject(), "Missing typed R1 value");
    const auto object = value.toObject();
    check(object.keys() == QStringList({"type", "unit", "value"}) && object.value("type") == type &&
          object.value("unit") == unit, "Wrong R1 value type/unit");
    return object.value("value");
}
int integer(const QJsonValue& value, int minimum = 0, int maximum = lc::viewer::render::MaxFrameDimension) {
    const double v = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    check(value.isDouble() && std::isfinite(v) && std::floor(v) == v && v >= minimum && v <= maximum,
          "Invalid bounded R1 integer");
    return int(v);
}
class FixtureCase {
public:
    FixtureCase(const QJsonObject& dataset, const char* variant) : body(dataset.value(variant).toObject()) {
        check(body.value("inputs").isObject() && body.value("assertions").isArray(), "Invalid renderer fixture case");
    }
    void keys(QStringList expected) const {
        std::sort(expected.begin(), expected.end());
        check(body.value("inputs").toObject().keys() == expected, "Unconsumed/unknown R1 input");
    }
    QJsonValue input(const char* key, const char* type, const char* unit) const {
        return typed(body.value("inputs").toObject().value(key), type, unit);
    }
    QJsonValue expected(const char* key, const char* type, const char* unit) const {
        for (const auto& assertion : body.value("assertions").toArray()) {
            const auto object = assertion.toObject();
            if (object.value("observed") == key) return typed(object.value("expected"), type, unit);
        }
        throw std::runtime_error("Missing R1 assertion");
    }
    Frame frame() const {
        const auto size = input("size", "integers", "physical-pixel").toArray();
        check(size.size() == 2, "R1 target requires width/height");
        Frame f; f.width = integer(size[0]); f.height = integer(size[1]);
        return f;
    }
    Frame quad() const {
        keys({"size", "vertices", "indices", "rgba", "operations", "sample-count", "format",
              "background-rgba", "output-origin", "dpr"});
        check(input("operations", "strings", "none").toArray() == QJsonArray({"create-qualified-rhi",
              "clear-black", "upload-quad", "draw-indexed", "completed-readback"}), "Unsupported R1 operation sequence");
        check(integer(input("sample-count", "integer", "count")) == 1 &&
              input("format", "text", "none") == "RGBA8" &&
              input("output-origin", "text", "none") == "top-left" &&
              input("dpr", "number", "ratio").isDouble() &&
              input("dpr", "number", "ratio").toDouble() == 1, "Unsupported R1 target convention");
        auto f = frame();
        const auto rgba = input("rgba", "bytes", "8bit-channel").toArray();
        const auto background = input("background-rgba", "bytes", "8bit-channel").toArray();
        check(rgba.size() == 4 && background == QJsonArray({0, 0, 0, 255}), "Invalid R1 clear/color");
        std::array<float, 4> color;
        for (int c = 0; c < 4; ++c) {
            color[c] = integer(rgba[c], 0, 255) / 255.0f;
            f.clear[c] = integer(background[c], 0, 255) / 255.0f;
        }
        const auto points = input("vertices", "points2", "physical-pixel").toArray();
        check(points.size() == 4, "R1 quad requires four vertices");
        for (const auto& point : points) {
            const auto xy = point.toArray();
            check(xy.size() == 2 && xy[0].isDouble() && xy[1].isDouble(), "Invalid R1 vertex");
            const double x = xy[0].toDouble(), y = xy[1].toDouble();
            check(std::isfinite(x) && std::isfinite(y) && std::abs(x) <= 1e8 && std::abs(y) <= 1e8,
                  "Invalid R1 coordinate");
            f.vertices.push_back({float(x), float(y), color[0], color[1], color[2], color[3]});
        }
        const auto indices = input("indices", "integers", "count").toArray();
        check(indices.size() == 6, "R1 quad requires six indices");
        for (const auto& index : indices) f.indices.push_back(std::uint32_t(integer(index, 0, 3)));
        lc::viewer::render::validateFrame(f);
        return f;
    }
    int policyLimit() const {
        keys({"texture-limit", "requested-width", "limit-kind"});
        check(input("limit-kind", "text", "none") == "injected-renderer-policy", "Wrong R1 limit kind");
        return integer(input("texture-limit", "integer", "physical-pixel"), 1);
    }
private:
    QJsonObject body;
};
void recordR1Case(const char* variant, QJsonObject observations) {
    ::testing::Test::RecordProperty("rhi_case", std::string("rhi-build-options.") + variant);
    ::testing::Test::RecordProperty("rhi_observations",
        QJsonDocument(observations).toJson(QJsonDocument::Compact).toStdString());
}
QJsonArray bytes(const Snapshot& snapshot) {
    QJsonArray result;
    for (auto value : snapshot.rgba) result.append(int(value));
    return result;
}
QByteArray vertexBytes() {
    lc::rhi::detail::initializeResources();
    QFile file(":/librecad/rhi/triangles.vert.qsb");
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Missing test shader resource");
    return file.readAll();
}
class RenderBuildTest : public ::testing::Test {
protected:
    std::unique_ptr<lc::rhi::OffscreenRenderer> renderer;
    QJsonObject dataset;
    lc::rhi::DeviceInfo info;
    void SetUp() override {
        const char* expectedApi = std::getenv("LC_RENDERER_EXPECT_API");
        const char* expectedDevice = std::getenv("LC_RENDERER_EXPECT_DEVICE");
        ASSERT_NE(nullptr, expectedApi) << "Explicit qualification API is required";
        ASSERT_NE(nullptr, expectedDevice) << "Explicit software/hardware/verified-virtual classification is required";
        ASSERT_STREQ(apiName, expectedApi);
        ASSERT_TRUE(std::string(expectedDevice) == "software" || std::string(expectedDevice) == "hardware" ||
                    std::string(expectedDevice) == "virtual");
        dataset = contracts(); // Reject missing/changed fixture bytes before native device creation.
        const std::string test = ::testing::UnitTest::GetInstance()->current_test_info()->name();
        const int limit = test == "RhiLimit" || test == "TexturePolicyRecovery"
            ? FixtureCase(dataset, "limit").policyLimit() : lc::viewer::render::MaxFrameDimension;
        if (!app) app.reset(new QGuiApplication(appArgc, appArgv));
        renderer = lc::rhi::createOffscreenRenderer(nativeApi, limit);
        info = renderer->deviceInfo();
        ASSERT_EQ(nativeApi, info.api);
        ASSERT_EQ(expectedDevice, info.deviceClass) << "Metal/Vulkan adapter: " << info.name;
        ASSERT_FALSE(info.name.empty());
#ifdef Q_OS_MACOS
        ASSERT_FALSE(info.metalRegistryId.empty());
        ASSERT_FALSE(info.metalRegistryClass.empty());
#endif
        ASSERT_EQ(64u, info.shaderHash.size());
        RecordProperty("rhi_api", apiName); RecordProperty("rhi_device", info.name);
        RecordProperty("rhi_device_class", info.deviceClass); RecordProperty("rhi_qt", info.qtVersion);
        RecordProperty("rhi_qrhi_device_type", info.qrhiDeviceType);
        RecordProperty("rhi_metal_registry_id", info.metalRegistryId);
        RecordProperty("rhi_metal_registry_class", info.metalRegistryClass);
        RecordProperty("rhi_shader_sha256", info.shaderHash);
        RecordProperty("rhi_fixture_sha256", LC_RENDERER_CONTRACT_SHA256);
        RecordProperty("rhi_texture_limit", info.textureLimit);
        RecordProperty("rhi_texture_size_min", info.textureSizeMin);
        RecordProperty("rhi_texture_size_max", info.textureSizeMax);
        RecordProperty("rhi_qpa", QGuiApplication::platformName().toStdString());
        RecordProperty("rhi_arch", QSysInfo::currentCpuArchitecture().toStdString());
        RecordProperty("rhi_build_arch", QSysInfo::buildCpuArchitecture().toStdString());
        RecordProperty("rhi_qt_modules", QJsonDocument(rhiQtModules()).toJson(QJsonDocument::Compact).toStdString());
        QFile build(":/librecad/rhi/test-build.json");
        ASSERT_TRUE(build.open(QIODevice::ReadOnly));
        RecordProperty("rhi_build", build.readAll().toStdString());
    }
};
TEST_F(RenderBuildTest, RhiOrdinary) {
    const FixtureCase c(dataset, "ordinary");
    const auto frame = c.quad();
    const auto result = renderer->render(frame);
    ASSERT_EQ(frame.width, result.width); ASSERT_EQ(frame.height, result.height);
    ASSERT_TRUE(result.targetReady);
    EXPECT_EQ(integer(c.expected("draw-count", "integer", "count")), int(result.drawCount));
    EXPECT_EQ(1u, result.indexedDrawCount);
    EXPECT_EQ(c.expected("normalized-rgba", "bytes", "8bit-channel"), bytes(result));
    EXPECT_EQ("backend", c.expected("actual-backend", "configuration", "none"));
    RecordProperty("rhi_indexed_draw_count", result.indexedDrawCount);
    recordR1Case("ordinary",
        {{"normalized-rgba", bytes(result)}, {"draw-count", int(result.drawCount)},
         {"actual-backend", info.api == Api::Metal ? "metal" : "vulkan"}});
}
TEST_F(RenderBuildTest, RhiEmpty) {
    const FixtureCase c(dataset, "empty");
    c.keys({"size"});
    const auto result = renderer->render(c.frame());
    EXPECT_EQ(integer(c.expected("draw-count", "integer", "count")), int(result.drawCount));
    const auto ready = c.expected("target-ready", "boolean", "none");
    ASSERT_TRUE(ready.isBool());
    EXPECT_EQ(ready.toBool(), result.targetReady);
    EXPECT_TRUE(result.rgba.empty());
    EXPECT_EQ(0u, result.indexedDrawCount);
    recordR1Case("empty",
        {{"draw-count", int(result.drawCount)}, {"target-ready", result.targetReady}});
}
TEST_F(RenderBuildTest, RhiLimit) {
    const FixtureCase c(dataset, "limit");
    const int limit = c.policyLimit();
    ASSERT_EQ(limit, info.textureLimit);
    ASSERT_GT(info.textureSizeMax, limit); // Exercise policy, not physical allocation exhaustion.
    Frame f; f.width = integer(c.input("requested-width", "integer", "physical-pixel"), 1); f.height = 1;
    int accepted = 0;
    std::string diagnostic;
    try {
        const auto result = renderer->render(f);
        if (result.targetReady && !result.rgba.empty()) ++accepted;
        ADD_FAILURE() << "Over-budget frame was not rejected";
    } catch (const lc::rhi::TextureSizeLimitError& error) {
        diagnostic = error.code();
        EXPECT_EQ(limit, error.maximum());
    }
    EXPECT_EQ(c.expected("diagnostic", "text", "none").toString().toStdString(), diagnostic);
    EXPECT_EQ(integer(c.expected("accepted-output-count", "integer", "count")), accepted);
    recordR1Case("limit",
        {{"diagnostic", QString::fromStdString(diagnostic)}, {"accepted-output-count", accepted}});
}
// Preserve the nonuniform orientation check separately from the fixture's full quad.
TEST_F(RenderBuildTest, TriangleOrientation) {
    const auto result = renderer->render(ordinary());
    ASSERT_EQ(65, result.width); ASSERT_EQ(49, result.height);
    pixel(result, 10, 10, {{255, 0, 0, 255}});
    pixel(result, 1, 1, {{0, 0, 255, 255}});
    pixel(result, 60, 44, {{0, 0, 255, 255}});
}
TEST_F(RenderBuildTest, SuspendAndResume) {
    const auto old = renderer->render(ordinary());
    auto suspended = renderer->render(Frame{});
    EXPECT_FALSE(suspended.targetReady);
    EXPECT_TRUE(suspended.rgba.empty());
    EXPECT_EQ(0u, suspended.drawCount);
    EXPECT_EQ(0u, suspended.indexedDrawCount);
    pixel(old, 10, 10, {{255, 0, 0, 255}});
    pixel(renderer->render(ordinary(97, 73)), 10, 10, {{255, 0, 0, 255}});
    suspended = renderer->render(Frame{});
    EXPECT_FALSE(suspended.targetReady);
    EXPECT_TRUE(suspended.rgba.empty());
    pixel(renderer->render(ordinary()), 10, 10, {{255, 0, 0, 255}});
    pixel(renderer->render(ordinary(97, 73)), 10, 10, {{255, 0, 0, 255}});
}
TEST_F(RenderBuildTest, IndexedBufferReuse) {
    renderer->render(ordinary());
    auto quad = FixtureCase(dataset, "ordinary").quad();
    auto result = renderer->render(quad);
    EXPECT_EQ(1u, result.indexedDrawCount);
    pixel(result, 1, 1, {{255, 0, 0, 255}});
    const auto vertices = quad.vertices;
    quad.vertices.insert(quad.vertices.end(), vertices.begin(), vertices.end());
    const auto indices = quad.indices;
    for (auto i : indices) quad.indices.push_back(i + 4);
    result = renderer->render(quad); // Grow vertex and index allocations without reordering.
    EXPECT_EQ(1u, result.drawCount); EXPECT_EQ(1u, result.indexedDrawCount);
    pixel(result, 1, 1, {{255, 0, 0, 255}});
    result = renderer->render(ordinary()); // Clear the old index binding.
    EXPECT_EQ(0u, result.indexedDrawCount);
    pixel(result, 1, 1, {{0, 0, 255, 255}});
    quad.vertices[0].r = 0; quad.vertices[0].g = 1;
    EXPECT_TRUE(renderer->render(quad).targetReady); // Reuse both larger buffers.
}
TEST_F(RenderBuildTest, InvalidIndexRecovery) {
    auto quad = FixtureCase(dataset, "ordinary").quad();
    quad.indices[0] = std::numeric_limits<std::uint32_t>::max();
    EXPECT_THROW(renderer->render(quad), std::invalid_argument);
    quad.indices[0] = 0;
    pixel(renderer->render(quad), 1, 1, {{255, 0, 0, 255}});
}
TEST_F(RenderBuildTest, TexturePolicyRecovery) {
    Frame f; f.width = info.textureLimit + 1; f.height = 1;
    EXPECT_THROW(renderer->render(f), lc::rhi::TextureSizeLimitError);
    try {
        renderer->render(f);
        ADD_FAILURE() << "Over-budget frame was not rejected";
    } catch (const lc::rhi::TextureSizeLimitError& error) {
        EXPECT_EQ(info.textureSizeMin, error.minimum());
        EXPECT_EQ(info.textureLimit, error.maximum());
        EXPECT_STREQ(lc::rhi::TextureSizeLimitError::code(), error.what());
    }
    const lc::rhi::TextureSizeLimitError legacy(7);
    EXPECT_EQ(1, legacy.minimum());
    EXPECT_EQ(7, legacy.maximum());
    EXPECT_STREQ(lc::rhi::TextureSizeLimitError::code(), legacy.what());
    const lc::rhi::TextureSizeLimitError bounded(7, 3);
    EXPECT_EQ(3, bounded.minimum());
    EXPECT_EQ(7, bounded.maximum());
    pixel(renderer->render(FixtureCase(dataset, "ordinary").quad()), 1, 1, {{255, 0, 0, 255}});
}
TEST_F(RenderBuildTest, ClearOnly) {
    Frame f; f.width = 5; f.height = 3; f.clear = {{0, 0, 1, 1}};
    const auto result = renderer->render(f);
    EXPECT_TRUE(result.targetReady);
    EXPECT_EQ(0u, result.drawCount); EXPECT_EQ(0u, result.indexedDrawCount);
    pixel(result, 2, 1, {{0, 0, 255, 255}});
}
TEST_F(RenderBuildTest, ResizeAndSnapshotLifetime) {
    const auto old = renderer->render(ordinary());
    auto resized = renderer->render(ordinary(97, 73));
    renderer.reset();
    pixel(old, 10, 10, {{255, 0, 0, 255}});
    pixel(resized, 10, 10, {{255, 0, 0, 255}});
    pixel(resized, 92, 68, {{0, 0, 255, 255}});
}
TEST_F(RenderBuildTest, PremultipliedAlpha) {
    auto f = ordinary(); f.clear = {{0, 0, 0.5f, 0.5f}};
    for (auto& v : f.vertices) { v.r = 0.5f; v.a = 0.5f; }
    const auto result = renderer->render(f);
    pixel(result, 10, 10, {{128, 0, 64, 191}});
    pixel(result, 1, 1, {{0, 0, 128, 128}});
}
TEST_F(RenderBuildTest, UnionCoverageBlendsOnceAndPreservesDrawOrder) {
    Frame f; f.width = f.height = 16; f.clear = {{0, 0, 0, 0}};
    const std::array<lc::viewer::render::Vertex, 3> red{{
        {1, 1, .5f, 0, 0, .5f}, {15, 1, .5f, 0, 0, .5f}, {1, 15, .5f, 0, 0, .5f}}};
    f.vertices.insert(f.vertices.end(), red.begin(), red.end());
    f.vertices.insert(f.vertices.end(), red.begin(), red.end());
    for (auto v : red) { v.r = 0; v.b = .5f; f.vertices.push_back(v); }
    f.draws = {{0, 6, false, Coverage::Union}, {6, 3, false, Coverage::Triangles}};
    auto once = renderer->render(f);
    EXPECT_EQ(2u, once.drawCount); EXPECT_EQ(0u, once.indexedDrawCount);
    pixel(once, 3, 3, {{64, 0, 128, 191}});
    f.draws = {{0, 3, false, Coverage::Union}, {3, 3, false, Coverage::Union},
               {6, 3, false, Coverage::Triangles}};
    auto separate = renderer->render(f);
    EXPECT_EQ(3u, separate.drawCount);
    pixel(separate, 3, 3, {{96, 0, 128, 223}});
    pixel(once, 3, 3, {{64, 0, 128, 191}}); // Prior snapshots stay owned.
}
TEST_F(RenderBuildTest, RecordedStrokePreparationRendersEachCommandOnceInOrder) {
    using namespace lc::viewer::render;
    PathRecorder recorder; recorder.antialias(false); recorder.lineWidth(6);
    const auto duplicate = [&] {
        recorder.moveTo({2,8}); recorder.lineTo({14,8});
        recorder.moveTo({2,8}); recorder.lineTo({14,8}); recorder.stroke();
    };
    recorder.source(1,0,0,.5); duplicate();
    recorder.source(0,0,1,.5); duplicate();
    ASSERT_EQ(2u, recorder.commands().size());
    PreparedFrameBuilder builder(16,16,{{0,0,0,0}});
    builder.append(prepareStroke(recorder.commands()[0]));
    builder.append(prepareStroke(recorder.commands()[1]));
    auto frame = std::move(builder).finish();
    ASSERT_EQ(2u, frame.draws.size());
    const auto result = renderer->render(frame);
    EXPECT_EQ(2u, result.drawCount);
    pixel(result, 5, 8, {{64,0,128,191}});
    // A normal triangle draw exposes the overdraw that coverage union prevents.
    frame.draws[0].coverage = Coverage::Triangles;
    pixel(renderer->render(frame), 5, 8, {{96,0,128,223}});
}
TEST_F(RenderBuildTest, RecordedFillAndStrokePreserveHoleAndOrder) {
    using namespace lc::viewer::render;
    PathRecorder recorder; recorder.antialias(false);
    recorder.source(1,0,0,.5);
    recorder.rectangle({2,2},12,12); recorder.rectangle({6,6},4,4); recorder.fill();
    recorder.source(0,0,1,.5); recorder.lineWidth(2);
    recorder.moveTo({1,8}); recorder.lineTo({15,8}); recorder.stroke();
    ASSERT_EQ(2u, recorder.commands().size());
    const auto fill = prepareFill(recorder.commands()[0], FillRule::EvenOdd);
    const auto stroke = prepareStroke(recorder.commands()[1]);
    ASSERT_FALSE(fill.triangles.empty()); ASSERT_FALSE(stroke.triangles.empty());
    PreparedFrameBuilder fillFirst(16,16,{{0,0,0,0}});
    fillFirst.append(fill); fillFirst.append(stroke);
    const auto first = renderer->render(std::move(fillFirst).finish());
    EXPECT_EQ(2u, first.drawCount);
    pixel(first, 4, 8, {{64,0,128,191}}); // Stroke over fill.
    pixel(first, 8, 8, {{0,0,128,128}});  // Stroke through the hole.
    pixel(first, 4, 4, {{128,0,0,128}});  // Fill without stroke.
    pixel(first, 0, 0, {{0,0,0,0}});      // Outside both.
    PreparedFrameBuilder strokeFirst(16,16,{{0,0,0,0}});
    strokeFirst.append(stroke); strokeFirst.append(fill);
    const auto second = renderer->render(std::move(strokeFirst).finish());
    EXPECT_EQ(2u, second.drawCount);
    pixel(second, 4, 8, {{128,0,64,191}}); // Fill over stroke.
    pixel(second, 8, 8, {{0,0,128,128}});
    pixel(second, 4, 4, {{128,0,0,128}});
    pixel(second, 0, 0, {{0,0,0,0}});
    pixel(first, 4, 8, {{64,0,128,191}}); // The previous snapshot remains owned.
}
TEST_F(RenderBuildTest, GradientFillUsesStraightAlphaInterpolation) {
    using namespace lc::viewer::render;
    PathRecorder recorder;recorder.antialias(false);recorder.rectangle({1,1},14,6);recorder.fill();
    LinearGradient gradient;gradient.start={0,0};gradient.end={16,0};
    gradient.stops={{0,{{1,0,0,0}}},{1,{{0,0,1,1}}}};
    PreparedFrameBuilder builder(16,8,{{0,0,0,0}});
    builder.append(prepareGradientFill(recorder.commands()[0],gradient));
    const auto frame=std::move(builder).finish();
    ASSERT_EQ(1u,frame.draws.size());
    EXPECT_EQ(Coverage::PartitionedUnion,frame.draws[0].coverage);
    EXPECT_EQ(ColorEncoding::Straight,frame.draws[0].colorEncoding);
    const auto result=renderer->render(frame);
    ASSERT_EQ(1u,result.drawCount);
    pixel(result,4,4,{{52,0,20,72}});
    pixel(result,8,4,{{64,0,72,136}});
}
void verifyHatchMask(lc::rhi::OffscreenRenderer& renderer, const FixtureCase& c);
TEST_F(RenderBuildTest, HatchMaskClipsAndResolvesCoverage) {
    const FixtureCase c(contractDataset("rhi-hatch-mask"), "ordinary");
    verifyHatchMask(*renderer, c);
}
TEST_F(RenderBuildTest, HatchMaskConcaveHoleUsesActualIntersection) {
    const FixtureCase c(contractDataset("rhi-hatch-mask"), "concave");
    verifyHatchMask(*renderer, c);
}
void verifyHatchMask(lc::rhi::OffscreenRenderer& renderer, const FixtureCase& c) {
    using namespace lc::viewer::render;
    c.keys({"size", "outer", "hole", "line", "line-width", "rgba", "duplicate-lines",
            "inside-probe", "hole-probe", "outside-probe", "operations"});
    check(c.input("operations", "strings", "none").toArray() == QJsonArray({
              "clear-transparent", "write-mask-stencil", "resolve-overlap-union", "apply-ink-once", "completed-readback"}),
          "Unsupported hatch-mask operation sequence");
    const auto size = c.input("size", "integers", "physical-pixel").toArray();
    check(size.size() == 2, "Invalid hatch-mask size");
    auto point = [&](const char* key) {
        const auto xy = c.input(key, "vec2", "physical-pixel").toArray();
        check(xy.size() == 2, "Invalid hatch-mask point");
        return Point{xy[0].toDouble(), xy[1].toDouble()};
    };
    auto points = [&](const char* key) {
        const auto values = c.input(key, "points2", "physical-pixel").toArray();
        std::vector<Point> result;
        for (const auto& value : values) {
            const auto xy = value.toArray();
            check(xy.size() == 2, "Invalid hatch-mask point");
            result.push_back({xy[0].toDouble(), xy[1].toDouble()});
        }
        check(result.size() >= 2, "Invalid hatch-mask contour");
        return result;
    };
    const int width = integer(size[0]), height = integer(size[1]);
    const auto outer = points("outer"), hole = points("hole"), line = points("line");
    check(line.size() == 2, "Invalid hatch-mask line");
    const auto rgba = c.input("rgba", "bytes", "8bit-channel").toArray();
    check(rgba.size() == 4, "Invalid hatch-mask color");
    PathRecorder maskRecorder; maskRecorder.antialias(false);
    auto contour = [&](const std::vector<Point>& vertices) {
        check(vertices.size() >= 3, "Invalid hatch-mask polygon");
        maskRecorder.moveTo(vertices.front());
        for (std::size_t i = 1; i < vertices.size(); ++i) maskRecorder.lineTo(vertices[i]);
        maskRecorder.closePath();
    };
    auto shape = [&](const std::vector<Point>& vertices) {
        if (vertices.size() == 2)
            maskRecorder.rectangle(vertices[0], vertices[1].x - vertices[0].x,
                                   vertices[1].y - vertices[0].y);
        else contour(vertices);
    };
    shape(outer); shape(hole);
    maskRecorder.fill();
    const auto mask = prepareFill(maskRecorder.commands().at(0), FillRule::EvenOdd);
    PathRecorder inkRecorder; inkRecorder.antialias(false);
    inkRecorder.source(rgba[0].toDouble() / 255, rgba[1].toDouble() / 255,
                       rgba[2].toDouble() / 255, rgba[3].toDouble() / 255);
    inkRecorder.lineWidth(c.input("line-width", "number", "physical-pixel").toDouble());
    for (int i = 0; i < integer(c.input("duplicate-lines", "integer", "count")); ++i) {
        inkRecorder.moveTo(line[0]); inkRecorder.lineTo(line[1]);
    }
    inkRecorder.stroke();
    PreparedTiledHatch hatch;
    hatch.mask = mask; hatch.ink = prepareStroke(inkRecorder.commands().at(0));
    hatch.positionBound = mask.positionBound + hatch.ink.positionBound;
    PreparedFrameBuilder builder(width, height, {{0,0,0,0}});
    builder.append(hatch);
    const auto frame = std::move(builder).finish();
    ASSERT_EQ(1u, frame.draws.size());
    ASSERT_TRUE(frame.draws[0].hasStencilMask());
    const auto result = renderer.render(frame);
    EXPECT_EQ(integer(c.expected("draw-count", "integer", "count")), int(result.drawCount));
    const auto readPixel = [&](const char* key) {
        const Point p = point(key);
        const auto offset = (std::size_t(p.y) * result.width + std::size_t(p.x)) * 4;
        check(offset + 4 <= result.rgba.size(), "Hatch-mask probe is outside the snapshot");
        return QJsonArray{int(result.rgba[offset]), int(result.rgba[offset+1]),
                          int(result.rgba[offset+2]), int(result.rgba[offset+3])};
    };
    EXPECT_EQ(c.expected("inside-rgba", "bytes", "8bit-channel").toArray(), readPixel("inside-probe"));
    EXPECT_EQ(c.expected("hole-rgba", "bytes", "8bit-channel").toArray(), readPixel("hole-probe"));
    EXPECT_EQ(c.expected("outside-rgba", "bytes", "8bit-channel").toArray(), readPixel("outside-probe"));
}
TEST_F(RenderBuildTest, HatchMaskEmptyIsNoOp) {
    using namespace lc::viewer::render;
    const FixtureCase c(contractDataset("rhi-hatch-mask"), "empty");
    c.keys({"size", "operations"});
    check(c.input("operations", "strings", "none").toArray() == QJsonArray({"clear-transparent", "empty-mask", "empty-ink"}),
          "Unsupported empty hatch-mask operation sequence");
    const auto size = c.input("size", "integers", "physical-pixel").toArray();
    check(size.size() == 2, "Invalid empty hatch-mask size");
    PreparedFrameBuilder builder(integer(size[0]), integer(size[1]), {{0,0,0,0}});
    builder.append(PreparedTiledHatch{});
    const auto result = renderer->render(std::move(builder).finish());
    EXPECT_EQ(integer(c.expected("draw-count", "integer", "count")), int(result.drawCount));
    EXPECT_EQ(c.expected("target-ready", "boolean", "none").toBool(), result.targetReady);
}
TEST(RenderFrameContractTest, HatchMaskLimitFailsAtomically) {
    using namespace lc::viewer::render;
    const FixtureCase c(contractDataset("rhi-hatch-mask"), "limit");
    c.keys({"max-mask-vertices", "requested-mask-triangles"});
    check(integer(c.input("max-mask-vertices", "integer", "count"), 0, int(MaxFrameElements)) == int(MaxFrameElements),
          "Changed hatch-mask vertex budget");
    PreparedTiledHatch hatch;
    hatch.ink.state.antialias = false;
    hatch.mask.triangles.resize(std::size_t(integer(
        c.input("requested-mask-triangles", "integer", "count"), 0, int(MaxFrameElements))));
    PreparedFrameBuilder builder(1,1,{{0,0,0,0}});
    std::string diagnostic;
    try { builder.append(hatch); }
    catch (const std::invalid_argument& error) { diagnostic = error.what(); }
    EXPECT_EQ(c.expected("diagnostic", "text", "none").toString().toStdString(), diagnostic);
    const auto frame = std::move(builder).finish();
    EXPECT_TRUE(frame.vertices.empty()); EXPECT_TRUE(frame.draws.empty());
    EXPECT_EQ(integer(c.expected("accepted-output-count", "integer", "count")), int(frame.vertices.size()));
}
TEST_F(RenderBuildTest, OrderedCoverageAllowsMixedIndexedAndNonIndexedRanges) {
    Frame f; f.width = f.height = 16; f.clear = {{0, 0, 0, 0}};
    f.vertices = {{1,1,0,.5f,0,.5f}, {15,1,0,.5f,0,.5f}, {15,15,0,.5f,0,.5f}, {1,15,0,.5f,0,.5f},
                  {2,2,0,0,.5f,.5f}, {14,2,0,0,.5f,.5f}, {2,14,0,0,.5f,.5f}};
    f.indices = {0, 0,1,2, 0,2,3}; // A valid indexed range need not start at a multiple of three.
    f.draws = {{1,6,true,Coverage::Union}, {4,3,false,Coverage::Union}};
    const auto result = renderer->render(f);
    EXPECT_EQ(2u, result.drawCount); EXPECT_EQ(1u, result.indexedDrawCount);
    pixel(result, 3, 3, {{0, 64, 128, 191}});
    pixel(result, 12, 12, {{0, 128, 0, 128}});
}
TEST_F(RenderBuildTest, UnionCoverageRecyclesStencilWithoutErasingColor) {
    Frame f; f.width = f.height = 16; f.clear = {{0, .2f, 0, .2f}};
    f.vertices = {{1,1,0,0,0,0}, {15,1,0,0,0,0}, {1,15,0,0,0,0},
                  {1,1,.5f,0,0,.5f}, {15,1,.5f,0,0,.5f}, {1,15,.5f,0,0,.5f},
                  {1,1,.5f,0,0,.5f}, {15,1,.5f,0,0,.5f}, {1,15,.5f,0,0,.5f}};
    for (int i = 0; i < 511; ++i) f.draws.push_back({0,3,false,Coverage::Union});
    f.draws.push_back({3,6,false,Coverage::Union});
    const auto result = renderer->render(f);
    EXPECT_EQ(512u, result.drawCount);
    pixel(result, 3, 3, {{128, 26, 0, 153}});
    pixel(result, 14, 14, {{0, 51, 0, 51}});
}
TEST_F(RenderBuildTest, CoverageTargetRecreationAndLegacyRecovery) {
    const auto legacy = renderer->render(ordinary());
    Frame f; f.width = 65; f.height = 49; f.clear = {{0,0,0,0}};
    f.vertices = {{1,1,.5f,0,0,.5f}, {15,1,.5f,0,0,.5f}, {1,15,.5f,0,0,.5f},
                  {1,1,.5f,0,0,.5f}, {15,1,.5f,0,0,.5f}, {1,15,.5f,0,0,.5f}};
    f.draws = {{0,6,false,Coverage::Union}};
    pixel(renderer->render(f), 3, 3, {{128,0,0,128}}); // Upgrade color-only target.
    f.width = 97; f.height = 73;
    pixel(renderer->render(f), 3, 3, {{128,0,0,128}}); // Recreate stencil on resize.
    EXPECT_FALSE(renderer->render(Frame{}).targetReady);
    pixel(renderer->render(f), 3, 3, {{128,0,0,128}}); // Recreate after suspension.
    pixel(renderer->render(ordinary()), 10, 10, {{255,0,0,255}});
    pixel(legacy, 10, 10, {{255,0,0,255}});
}
TEST_F(RenderBuildTest, RejectsInvalidThenRecovers) {
    auto f = ordinary(); f.vertices[0].x = std::numeric_limits<float>::infinity();
    EXPECT_THROW(renderer->render(f), std::invalid_argument);
    pixel(renderer->render(ordinary()), 10, 10, {{255, 0, 0, 255}});
}
TEST_F(RenderBuildTest, TerminalFailuresReleaseAndRecreate) {
    using lc::rhi::test::Fault;
    struct Reset { ~Reset() { lc::rhi::test::setFault(Fault::None); } } reset;
    struct Case { Fault fault; const char* message; bool readbackQueued; };
    const Case cases[] = {
        {Fault::Begin, "RHI begin frame failed", false},
        {Fault::AfterBegin, "Injected failure after RHI begin", false},
        {Fault::QueuedReadback, "Injected failure after RHI readback queue", true},
        {Fault::Submit, "RHI submit failed", true},
        {Fault::IncompleteReadback, "Incomplete or invalid RHI readback", true},
    };
    for (const auto& c : cases) {
        SCOPED_TRACE(c.message);
        lc::rhi::test::setFault(c.fault);
        try { renderer->render(ordinary()); FAIL() << "Failure was not injected"; }
        catch (const std::runtime_error& e) { EXPECT_STREQ(c.message, e.what()); }
        EXPECT_EQ(c.readbackQueued ? 1u : 0u, lc::rhi::test::callbackCount());
        try { renderer->render(ordinary()); FAIL() << "Failed host was reused"; }
        catch (const std::runtime_error& e) { EXPECT_STREQ("RHI host has a latched terminal failure", e.what()); }
        renderer.reset();
        lc::rhi::test::setFault(Fault::None);
        renderer = lc::rhi::createOffscreenRenderer(nativeApi);
        pixel(renderer->render(ordinary()), 10, 10, {{255, 0, 0, 255}});
    }
}
TEST_F(RenderBuildTest, OwnerThread) {
    auto other = std::async(std::launch::async, [&] {
        EXPECT_THROW(renderer->render(ordinary()), std::logic_error);
    });
    other.get();
    pixel(renderer->render(ordinary()), 10, 10, {{255, 0, 0, 255}});
}
TEST_F(RenderBuildTest, WrongBackendDoesNotFallback) {
    const auto wrong = nativeApi == Api::Metal ? Api::Vulkan : Api::Metal;
    EXPECT_THROW(lc::rhi::createOffscreenRenderer(wrong), std::invalid_argument);
    pixel(renderer->render(ordinary()), 10, 10, {{255, 0, 0, 255}});
}
TEST(RenderDeviceClassificationTest, RequiresVerifiedPlatformAndIdentity) {
    using D = QRhiDriverInfo;
    using lc::rhi::detail::deviceClass;
    using lc::rhi::detail::MetalPlatform;
    const lc::rhi::detail::MetalIdentity verified{1, "AppleParavirtAccelerator"};
    for (const auto type : {D::UnknownDevice, D::VirtualDevice, D::IntegratedDevice, D::DiscreteDevice,
                           D::ExternalDevice, D::CpuDevice}) {
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::None, {1, "AppleParavirtGPU"}));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Intel, {1, "AppleParavirtGPU"}));
        EXPECT_EQ(type == D::IntegratedDevice ? "virtual" : "unknown",
                  deviceClass(type, MetalPlatform::Arm64, {1, "AppleParavirtGPU"}));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Arm64, {0, "AppleParavirtGPU"}));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::None, {1, "AppleParavirtAccelerator"}));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Arm64, {1, "AppleParavirtAccelerator"}));
    }
    for (const auto* name : {"", "Apple Paravirtual device", "AppleParavirtGPUSpoof", "AppleParavirtAccelerator"})
        EXPECT_NE("virtual", deviceClass(D::IntegratedDevice, MetalPlatform::Arm64, {1, name}));
    for (const auto type : {D::UnknownDevice, D::VirtualDevice}) {
        EXPECT_EQ("virtual", deviceClass(type, MetalPlatform::Intel, verified));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Arm64, verified));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::None, verified));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Intel, {}));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Intel, {0, verified.registryClass}));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Intel, {1, "Apple Paravirtual device"}));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Intel, {1, "AppleParavirtAcceleratorSpoof"}));
    }
    for (const auto type : {D::IntegratedDevice, D::DiscreteDevice, D::ExternalDevice}) {
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::Intel, verified));
        EXPECT_EQ("unknown", deviceClass(type, MetalPlatform::None, verified));
        EXPECT_EQ("hardware", deviceClass(type, MetalPlatform::Intel, {}));
    }
    EXPECT_EQ("unknown", deviceClass(D::CpuDevice, MetalPlatform::Intel, verified));
    EXPECT_EQ("software", deviceClass(D::CpuDevice, MetalPlatform::Intel, {}));
}
TEST(RenderFactoryTest, RejectsInvalidTexturePolicyBeforeDeviceCreation) {
    for (int limit : {-1, 0, lc::viewer::render::MaxFrameDimension + 1})
        EXPECT_THROW(lc::rhi::createOffscreenRenderer(nativeApi, limit), std::invalid_argument);
}
TEST(RenderContractTest, MissingOrChangedInput) {
    EXPECT_THROW(contractBytes(QStringLiteral("/missing-librecad-contract.json")), std::runtime_error);
    const auto bytes = contractBytes(QString::fromUtf8(LC_RENDERER_CONTRACT_PATH));
    EXPECT_NO_THROW(checkedContracts(bytes));
    EXPECT_THROW(checkedContracts(bytes + QByteArray(" ")), std::runtime_error);
}
TEST(RenderShaderTest, EmbeddedVariantsAndRegistration) {
    EXPECT_NO_THROW(lc::rhi::detail::checkedShader(vertexBytes(), QShader::VertexStage));
    EXPECT_NO_THROW(lc::rhi::detail::resourceShader(":/librecad/rhi/triangles.frag.qsb", QShader::FragmentStage));
    EXPECT_NO_THROW(lc::rhi::detail::resourceShader(":/librecad/rhi/triangles_straight.frag.qsb", QShader::FragmentStage));
}
TEST(RenderShaderTest, MissingAndCorrupt) {
    EXPECT_THROW(lc::rhi::detail::resourceShader(":/librecad/rhi/missing.qsb", QShader::VertexStage), std::runtime_error);
    EXPECT_THROW(lc::rhi::detail::checkedShader(QByteArray(), QShader::VertexStage), std::runtime_error);
    EXPECT_THROW(lc::rhi::detail::checkedShader(vertexBytes().left(8), QShader::VertexStage), std::runtime_error);
}
TEST(RenderShaderTest, WrongStage) {
    EXPECT_THROW(lc::rhi::detail::checkedShader(vertexBytes(), QShader::FragmentStage), std::runtime_error);
}
TEST(RenderShaderTest, MissingBackendVariant) {
    auto shader = QShader::fromSerialized(vertexBytes());
    shader.removeShader(QShaderKey(QShader::MslShader, QShaderVersion(12)));
    EXPECT_THROW(lc::rhi::detail::checkedShader(shader.serialized(), QShader::VertexStage), std::runtime_error);
}
TEST(RenderShaderTest, UnexpectedVariant) {
    auto shader = QShader::fromSerialized(vertexBytes());
    shader.setShader(QShaderKey(QShader::GlslShader, QShaderVersion(440)),
                     QShaderCode(QByteArray("not a permitted backend"), QByteArray("main")));
    EXPECT_THROW(lc::rhi::detail::checkedShader(shader.serialized(), QShader::VertexStage), std::runtime_error);
}
TEST(RenderShaderTest, ReflectionMismatch) {
    auto shader = QShader::fromSerialized(vertexBytes());
    auto description = shader.description();
    QShaderDescriptionPrivate::get(&description)->uniformBlocks[0].size = 60;
    shader.setDescription(description);
    EXPECT_THROW(lc::rhi::detail::checkedShader(shader.serialized(), QShader::VertexStage), std::runtime_error);
}
}
int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    const int status = RUN_ALL_TESTS();
    app.reset(); // All owned renderers/test fixtures are already destroyed.
    return status;
}
