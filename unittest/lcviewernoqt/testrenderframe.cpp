#include <gtest/gtest.h>
#include "painters/renderframe.h"
#include <limits>
#include <stdexcept>

namespace {
using lc::viewer::render::Frame;
using lc::viewer::render::Coverage;
using lc::viewer::render::ColorEncoding;
using lc::viewer::render::DrawRange;
using lc::viewer::render::MaxFrameElements;
using lc::viewer::render::resolvesCoverage;
using lc::viewer::render::validateFrame;
Frame triangle() {
    Frame f; f.width = 65; f.height = 49;
    f.vertices = {{4, 4, 1, 0, 0, 1}, {61, 4, 1, 0, 0, 1}, {4, 45, 1, 0, 0, 1}};
    return f;
}
}
TEST(RenderFrameTest, InvalidFrames) {
    auto f = triangle(); EXPECT_NO_THROW(validateFrame(f));
    f.width = -1; EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f = triangle(); f.width = f.height = 16384;
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f = triangle(); f.vertices.pop_back();
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f = triangle(); f.clear[0] = std::numeric_limits<float>::quiet_NaN();
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f = triangle(); f.vertices[0].a = 0;
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
}
TEST(RenderFrameTest, InvalidIndices) {
    Frame f; f.width = 3; f.height = 2;
    f.vertices = {{0, 0, 1, 0, 0, 1}, {3, 0, 1, 0, 0, 1}, {3, 2, 1, 0, 0, 1}, {0, 2, 1, 0, 0, 1}};
    f.indices = {0, 1, 2, 0, 2, 3};
    EXPECT_NO_THROW(validateFrame(f));
    f.indices.back() = 4;
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f.indices.back() = 3; f.indices.pop_back();
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f.indices.clear(); // Four vertices are not a non-indexed triangle list.
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
}
TEST(RenderFrameTest, SuspendedFramesHaveNoMesh) {
    Frame f;
    EXPECT_NO_THROW(validateFrame(f));
    f.height = 49;
    EXPECT_NO_THROW(validateFrame(f));
    f.vertices = {{0, 0, 0, 0, 0, 1}};
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
}
TEST(RenderFrameTest, OrderedRangesSupportMixedIndexedAndNonIndexedDraws) {
    Frame f; f.width = 10; f.height = 10;
    // An indexed quad can be followed by an unindexed triangle at offset 4.
    f.vertices = {{0,0,.5f,0,0,.5f}, {4,0,.5f,0,0,.5f}, {4,4,.5f,0,0,.5f}, {0,4,.5f,0,0,.5f},
                  {5,5,0,0,.75f,.75f}, {8,5,0,0,.75f,.75f}, {5,8,0,0,.75f,.75f}};
    f.indices = {0,1,2,0,2,3};
    f.draws = {{0,6,true,Coverage::Union}, {4,3,false,Coverage::Triangles}, {3,3,true,Coverage::Triangles}};
    EXPECT_NO_THROW(validateFrame(f));
    const Frame copy = f; f.vertices[0].r = 0; f.draws.clear();
    EXPECT_EQ(3u, copy.draws.size()); EXPECT_FLOAT_EQ(.5f, copy.vertices[0].r);
    EXPECT_NO_THROW(validateFrame(copy)); // The snapshot does not borrow the original arrays.
}
TEST(RenderFrameTest, UnionRequiresIdenticalColorsOnlyForReferencedVertices) {
    auto f = triangle();
    f.vertices.push_back({6,6,0,0,.5f,.5f}); // Different, but not referenced.
    f.indices = {0,1,2}; f.draws = {{0,3,true,Coverage::Union}};
    EXPECT_NO_THROW(validateFrame(f));
    f.indices[2] = 3;
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f.indices[2] = 2; f.draws = {{0,3,false,Coverage::Union}};
    EXPECT_NO_THROW(validateFrame(f));
    f.vertices[1].r = .25f; f.vertices[1].a = .5f;
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f.draws[0].coverage = Coverage::Triangles;
    EXPECT_NO_THROW(validateFrame(f)); // Ordinary triangles may interpolate color.
}
TEST(RenderFrameTest, CoverageModesDeclareWhetherTheyResolveOnce) {
    EXPECT_FALSE(resolvesCoverage(Coverage::Triangles));
    EXPECT_TRUE(resolvesCoverage(Coverage::Union));
    EXPECT_TRUE(resolvesCoverage(Coverage::PartitionedUnion));
}
TEST(RenderFrameTest, PartitionedUnionAcceptsBoundedStraightGradientColors) {
    auto f=triangle();
    f.vertices={{0,0,1,0,0,0},{8,0,0,0,1,1},{0,8,1,0,0,0}};
    f.draws={{0,3,false,Coverage::PartitionedUnion,ColorEncoding::Straight}};
    EXPECT_NO_THROW(validateFrame(f));
    f.draws[0].colorEncoding=ColorEncoding::Premultiplied;
    EXPECT_THROW(validateFrame(f),std::invalid_argument);
    f.draws[0].colorEncoding=ColorEncoding::Straight;
    f.draws[0].coverage=Coverage::Union;
    EXPECT_THROW(validateFrame(f),std::invalid_argument);
}
TEST(RenderFrameTest, MaskedUnionOwnsASeparateTriangleRange) {
    auto f = triangle();
    f.vertices.insert(f.vertices.end(), {{1,1,0,0,0,0}, {9,1,0,0,0,0}, {1,9,0,0,0,0}});
    f.draws = {{0,3,false,Coverage::Union,ColorEncoding::Premultiplied,{3,3}}};
    EXPECT_NO_THROW(validateFrame(f));
    auto invalid = [&](DrawRange draw) {
        auto candidate = f; candidate.draws[0] = draw;
        EXPECT_THROW(validateFrame(candidate), std::invalid_argument);
        EXPECT_NO_THROW(validateFrame(f));
    };
    invalid({0,3,false,Coverage::Triangles,ColorEncoding::Premultiplied,{3,3}});
    invalid({0,3,false,Coverage::Union,ColorEncoding::Straight,{3,3}});
    invalid({0,3,false,Coverage::Union,ColorEncoding::Premultiplied,{5,3}});
    invalid({0,3,false,Coverage::Union,ColorEncoding::Premultiplied,{3,2}});
    invalid({0,3,false,Coverage::Union,ColorEncoding::Premultiplied,{3,0}});
    invalid({0,3,true,Coverage::Union,ColorEncoding::Premultiplied,{3,3}});
    invalid({0,3,false,Coverage::Union,ColorEncoding::Premultiplied,{0,3}});
}
TEST(RenderFrameTest, InvalidOrderedRangesFailWithoutMutationAndRecover) {
    auto f = triangle(); f.draws = {{0,3,false,Coverage::Triangles}};
    const auto invalid = [&](DrawRange draw) {
        auto candidate = f; candidate.draws[0] = draw;
        EXPECT_THROW(validateFrame(candidate), std::invalid_argument);
        EXPECT_EQ(draw.first, candidate.draws[0].first);
        EXPECT_EQ(draw.count, candidate.draws[0].count);
        EXPECT_NO_THROW(validateFrame(f));
    };
    invalid({0,0,false,Coverage::Triangles});
    invalid({0,2,false,Coverage::Triangles});
    invalid({1,3,false,Coverage::Triangles});
    invalid({std::numeric_limits<std::size_t>::max(),3,false,Coverage::Triangles});
    invalid({0,std::numeric_limits<std::size_t>::max(),false,Coverage::Triangles});
    invalid({0,3,true,Coverage::Triangles}); // No index data.
    invalid({0,3,false,static_cast<Coverage>(99)});
    invalid({0,3,false,Coverage::Triangles,static_cast<ColorEncoding>(99)});
    f.indices = {0,1,2,0,1,2};
    f.draws = {{1,3,true,Coverage::Triangles}};
    EXPECT_NO_THROW(validateFrame(f)); // A range may start at any index offset.
    f.draws = {{0,3,false,Coverage::Triangles}};
    invalid({3,6,true,Coverage::Triangles});
    f.indices[5] = 9; // Unreferenced indices still undergo global validation.
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
    f.indices[5] = 2; EXPECT_NO_THROW(validateFrame(f));
    f.height = 0; EXPECT_THROW(validateFrame(f), std::invalid_argument);
}
TEST(RenderFrameTest, OrderedRangesHaveAnAggregateReferenceBudget) {
    auto f = triangle();
    f.draws.assign(MaxFrameElements / 3, {0,3,false,Coverage::Triangles});
    EXPECT_NO_THROW(validateFrame(f)); // 1,048,575 referenced vertices.
    f.draws.push_back({0,3,false,Coverage::Triangles});
    EXPECT_THROW(validateFrame(f), std::invalid_argument);
}
