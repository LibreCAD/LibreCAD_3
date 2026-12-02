#include <gtest/gtest.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "luacmdinterface/curlwrite.h"
#include "luacmdinterface/lifetime.h"
#include <limits>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <vector>

TEST(CliLifetimeTest, AcquiredResourcesReleaseOnceInReverseOrderOnExitAndException) {
    for (bool throwing : {false,true}) {
        std::vector<std::string> events;
        struct Painter { std::vector<std::string>* events; ~Painter() { events->push_back("painter"); } };
        const auto run=[&] {
            auto terminate=lc::cli::onScopeExit([&] { events.push_back("terminate"); });
            auto window=lc::cli::onScopeExit([&] { events.push_back("window"); });
            auto painter=std::unique_ptr<Painter>(new Painter{&events});
            auto detach=lc::cli::onScopeExit([&] { events.push_back("detach"); });
            if (throwing) throw std::runtime_error("injected");
        };
        if (throwing) EXPECT_THROW(run(),std::runtime_error); else EXPECT_NO_THROW(run());
        EXPECT_EQ((std::vector<std::string>{"detach","painter","window","terminate"}),events);
    }
    int calls=0;
    { auto first=lc::cli::onScopeExit([&] { ++calls; }); auto moved=std::move(first); }
    EXPECT_EQ(1,calls);
}

TEST(CliLifetimeTest, CurlCallbackHandlesChunksOverflowAndExceptions) {
    std::string output;
    auto append=[&](const char* p,std::size_t n) { output.append(p,n); };
    EXPECT_EQ(4u,lc::cli::appendCurlBytes("abcd",2,2,append));
    EXPECT_EQ(2u,lc::cli::appendCurlBytes("ef",1,2,append));
    EXPECT_EQ("abcdef",output);
    EXPECT_EQ(0u,lc::cli::appendCurlBytes("x",(std::numeric_limits<std::size_t>::max)(),2,append));
    EXPECT_EQ(0u,lc::cli::appendCurlBytes(nullptr,1,1,append));
    EXPECT_EQ(0u,lc::cli::appendCurlBytes("x",0,1,append));
    EXPECT_EQ("abcdef",output);
    EXPECT_EQ(0u,lc::cli::appendCurlBytes("x",1,1,[](const char*,std::size_t) { throw std::bad_alloc(); }));
}
