#include <gtest/gtest.h>
#include "painters/opengl/checkedglew_p.h"
#include <vector>

TEST(CheckedGlewTest, RejectsPriorAndUnexpectedErrorsAndOnlyToleratesProbeEnum) {
    using namespace lc::viewer::detail;
    const auto run=[](std::vector<unsigned> errors, unsigned status, int expectedInit, int expectedReads) {
        int calls=0; std::size_t index=0;
        const auto result=checkedGlew([&] { ++calls; return status; }, [&] {
            EXPECT_LT(index,errors.size()); return index<errors.size() ? errors[index++] : GlNoError;
        });
        EXPECT_EQ(expectedInit,calls);EXPECT_EQ(std::size_t(expectedReads),index);
        return result;
    };
    EXPECT_EQ(GlewBoundary::Ok,run({GlNoError,GlNoError,GlNoError},GlewOk,1,3));
    EXPECT_EQ(GlewBoundary::Ok,run({GlNoError,GlInvalidEnum,GlNoError},GlewOk,1,3));
    EXPECT_EQ(GlewBoundary::PriorError,run({GlInvalidEnum},GlewOk,0,1));
    EXPECT_EQ(GlewBoundary::PriorError,run({0x0502u},GlewOk,0,1));
    EXPECT_EQ(GlewBoundary::InitFailure,run({GlNoError},1u,1,1));
    EXPECT_EQ(GlewBoundary::ProbeError,run({GlNoError,0x0502u,GlNoError},GlewOk,1,3));
    EXPECT_EQ(GlewBoundary::ProbeError,run({GlNoError,GlInvalidEnum,0x0502u},GlewOk,1,3));
    EXPECT_EQ(GlewBoundary::ProbeError,run({GlNoError,GlNoError,0x0502u},GlewOk,1,3));
}
