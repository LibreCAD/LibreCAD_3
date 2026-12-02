#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <ostream>
#include <sstream>
#include <streambuf>
#include <vector>
// Windows headers may expose the function-like max macro before this header.
#ifdef max
#undef max
#endif
#define max(a,b) windows_max_macro_must_not_expand(a,b)
#include "luacmdinterface/tga.h"
#undef max

namespace {
class LimitedBuffer : public std::streambuf {
public:
    explicit LimitedBuffer(std::size_t limit, bool failFlush=false) : remaining(limit), badFlush(failFlush) {}
protected:
    std::streamsize xsputn(const char*, std::streamsize n) override {
        const auto count=std::min<std::size_t>(remaining,std::size_t(n));remaining-=count;
        return std::streamsize(count);
    }
    int sync() override { return badFlush ? -1 : 0; }
private:
    std::size_t remaining;
    bool badFlush;
};
}
TEST(CliTgaTest, OutputTypeSelectionIsExplicitAndCaseInsensitive) {
    using lc::cli::acceptsTga;
    EXPECT_TRUE(acceptsTga("", ""));EXPECT_TRUE(acceptsTga("", ".tga"));
    EXPECT_TRUE(acceptsTga("", ".TgA"));EXPECT_TRUE(acceptsTga("TGA", ".png"));
    EXPECT_TRUE(acceptsTga(".tGa", ".png"));EXPECT_FALSE(acceptsTga("", ".png"));
    EXPECT_FALSE(acceptsTga("png", ".tga"));EXPECT_FALSE(acceptsTga("tga ", ""));
    EXPECT_FALSE(acceptsTga(std::string(1,char(0xff)), ""));EXPECT_FALSE(acceptsTga("", "."));
}
TEST(CliTgaTest, FramebufferMustCoverRequestedPixels) {
    using lc::cli::framebufferFits;
    EXPECT_TRUE(framebufferFits(101,80,101,80));
    EXPECT_TRUE(framebufferFits(101,80,202,160));
    EXPECT_FALSE(framebufferFits(101,80,100,80));
    EXPECT_FALSE(framebufferFits(101,80,101,79));
    EXPECT_FALSE(framebufferFits(101,80,0,0));
    EXPECT_FALSE(framebufferFits(0,80,101,80));
    EXPECT_FALSE(framebufferFits(101,-1,101,80));
}
TEST(CliTgaTest, OddWidthsHaveTightBottomLeftBgrRowsAndExplicitHeader) {
    for (int width:{1,3,5}) {
        const int height=2;
        std::vector<std::uint8_t> pixels;
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            pixels.push_back(std::uint8_t(10+y)); // blue
            pixels.push_back(std::uint8_t(20+x)); // green
            pixels.push_back(std::uint8_t(30+y+x)); // red
        }
        std::ostringstream stream(std::ios::out|std::ios::binary);
        ASSERT_TRUE(lc::cli::writeTga(stream,width,height,pixels));
        const auto data=stream.str();ASSERT_EQ(18u+pixels.size(),data.size());
        const std::vector<std::uint8_t> header={0,0,2,0,0,0,0,0,0,0,0,0,
            std::uint8_t(width),0,2,0,24,0};
        EXPECT_TRUE(std::equal(header.begin(),header.end(),data.begin(),
            [](std::uint8_t a,char b){return a==std::uint8_t(b);}));
        EXPECT_TRUE(std::equal(pixels.begin(),pixels.end(),data.begin()+18,
            [](std::uint8_t a,char b){return a==std::uint8_t(b);}));
    }
}
TEST(CliTgaTest, DimensionsAndPayloadAreValidatedBeforeWriting) {
    std::size_t bytes=123;
    for (const auto& size: {std::pair<int,int>{0,1},{1,0},{-1,1},{1,-1},{65536,1},{1,65536},
                           {std::numeric_limits<int>::max(),std::numeric_limits<int>::max()}}) {
        EXPECT_FALSE(lc::cli::tgaByteCount(size.first,size.second,bytes));EXPECT_EQ(123u,bytes);
    }
    ASSERT_TRUE(lc::cli::tgaByteCount(65535,1,bytes));EXPECT_EQ(196605u,bytes);
    std::ostringstream stream(std::ios::out|std::ios::binary);
    EXPECT_FALSE(lc::cli::writeTga(stream,3,2,std::vector<std::uint8_t>(17)));
    EXPECT_TRUE(stream.str().empty());
}
TEST(CliTgaTest, DimensionsAreEncodedInLittleEndian) {
    std::ostringstream stream(std::ios::out|std::ios::binary);
    ASSERT_TRUE(lc::cli::writeTga(stream,258,257,std::vector<std::uint8_t>(258*257*3)));
    const auto data=stream.str();ASSERT_EQ(18u+258u*257u*3u,data.size());
    EXPECT_EQ(2,std::uint8_t(data[12]));EXPECT_EQ(1,std::uint8_t(data[13]));
    EXPECT_EQ(1,std::uint8_t(data[14]));EXPECT_EQ(1,std::uint8_t(data[15]));
    EXPECT_EQ(24,std::uint8_t(data[16]));EXPECT_EQ(0,std::uint8_t(data[17]));
}
TEST(CliTgaTest, ShortHeaderPayloadAndFlushFailuresPropagate) {
    const std::vector<std::uint8_t> pixels(18,42);
    for (std::size_t limit:{0u,17u,18u,35u}) {
        LimitedBuffer buffer(limit);std::ostream stream(&buffer);
        EXPECT_FALSE(lc::cli::writeTga(stream,3,2,pixels)) << limit;
    }
    LimitedBuffer buffer(36,true);std::ostream stream(&buffer);
    EXPECT_FALSE(lc::cli::writeTga(stream,3,2,pixels));
}
