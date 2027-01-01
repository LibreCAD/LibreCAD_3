// agent_mcp_stdio_test.cpp — WP5 spawn lcagentd and speak MCP over stdio.

#include <gtest/gtest.h>

#include "agent_test_support.h"

#include <boost/filesystem.hpp>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#if USE_PERSISTENCE
namespace {

std::string jsonEscape(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
        }
        out.push_back(c);
    }
    return out;
}

} // namespace
#endif

TEST(AgentMcpStdioTest, HelpWritesToStderr) {
    const std::string exe = lc::agent_test::lcagentdPath();
    ASSERT_FALSE(exe.empty());
    ASSERT_TRUE(boost::filesystem::exists(exe)) << exe;
    const auto outPath = boost::filesystem::temp_directory_path() / "lcagentd-help-stdout.txt";
    const auto errPath = boost::filesystem::temp_directory_path() / "lcagentd-help-stderr.txt";
    const std::string command = "\"" + exe + "\" --help >\"" + outPath.string()
        + "\" 2>\"" + errPath.string() + "\"";
    const int rc = std::system(command.c_str());
    EXPECT_EQ(rc, 0);
    std::ifstream out(outPath.string());
    std::stringstream outBuf;
    outBuf << out.rdbuf();
    EXPECT_TRUE(outBuf.str().empty());
    std::ifstream err(errPath.string());
    std::stringstream errBuf;
    errBuf << err.rdbuf();
    EXPECT_NE(errBuf.str().find("lcagentd"), std::string::npos);
    boost::filesystem::remove(outPath);
    boost::filesystem::remove(errPath);
}

#ifndef _WIN32
TEST(AgentMcpStdioTest, StdioSessionCreatesSnapshotsAndRejectsEscapes) {
    const std::string exe = lc::agent_test::lcagentdPath();
    ASSERT_TRUE(boost::filesystem::exists(exe));

    const auto temp = boost::filesystem::temp_directory_path()
        / boost::filesystem::unique_path("lcagentd-%%%%-%%%%");
    boost::filesystem::create_directories(temp);

    int inPipe[2];
    int outPipe[2];
    ASSERT_EQ(pipe(inPipe), 0);
    ASSERT_EQ(pipe(outPipe), 0);

    const pid_t pid = fork();
    ASSERT_GE(pid, 0);
    if (pid == 0) {
        dup2(inPipe[0], STDIN_FILENO);
        dup2(outPipe[1], STDOUT_FILENO);
        close(inPipe[1]);
        close(outPipe[0]);
        setenv("PYTHONPATH", "/__librecad_python_poison__", 1);
        execl(exe.c_str(), exe.c_str(), "--root", temp.string().c_str(), nullptr);
        _exit(127);
    }

    close(inPipe[0]);
    close(outPipe[1]);
    FILE* out = fdopen(outPipe[0], "r");
    ASSERT_NE(out, nullptr);

    auto send = [&](const std::string& line) {
        const std::string payload = line + "\n";
        ASSERT_EQ(write(inPipe[1], payload.data(), payload.size()),
                  static_cast<ssize_t>(payload.size()));
    };
    auto recv = [&]() {
        char* buffer = nullptr;
        size_t n = 0;
        const ssize_t got = getline(&buffer, &n, out);
        EXPECT_GT(got, 0);
        std::string line = buffer ? buffer : "";
        free(buffer);
        return line;
    };

    send(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"test","version":"0"}}})");
    const std::string init = recv();
    EXPECT_EQ(init[0], '{');
    EXPECT_NE(init.find("\"jsonrpc\""), std::string::npos);
    EXPECT_NE(init.find("lcagentd"), std::string::npos);
    EXPECT_NE(init.find("2025-11-25"), std::string::npos);

    send(R"({"jsonrpc":"2.0","method":"notifications/initialized"})");
    send(R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})");
    const std::string tools = recv();
    EXPECT_NE(tools.find("create_entity"), std::string::npos);
    EXPECT_NE(tools.find("manifest"), std::string::npos);

    send(R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"create_entity","arguments":{"entity":{"type":"Line","layer":"0","start":{"x":0,"y":0,"z":0},"end":{"x":3,"y":4,"z":0}}}}})");
    const std::string created = recv();
    EXPECT_NE(created.find("Line"), std::string::npos);

    send(R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"snapshot","arguments":{}}})");
    const std::string snap = recv();
    EXPECT_NE(snap.find("entities"), std::string::npos);

    send(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"restore","arguments":{"snapshot":{"layers":[{"name":"0","frozen":false,"color":{"r":255,"g":255,"b":255,"a":255},"lineWidth":1.0}],"blocks":[],"linePatterns":[],"entities":[{"type":"Line","layer":"0","id":1,"start":{"x":0,"y":0,"z":0},"end":{"x":3,"y":4,"z":0}}]}}}})");
    const std::string restored = recv();
    EXPECT_EQ(restored.find("\"isError\":true"), std::string::npos) << restored;

    send(R"({"jsonrpc":"2.0","id":6,"method":"tools/call","params":{"name":"load_document","arguments":{"path":"/etc/passwd"}}})");
    const std::string denied = recv();
    EXPECT_NE(denied.find("LcPathDenied"), std::string::npos) << denied;

#if USE_PERSISTENCE
    const auto dxf = temp / "roundtrip.dxf";
    send(std::string("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"save_document\",\"arguments\":{\"path\":\"")
         + jsonEscape(dxf.string()) + "\"}}}");
    const std::string saved = recv();
    EXPECT_EQ(saved.empty() ? ' ' : saved[0], '{') << saved;
    EXPECT_EQ(saved.find("\"isError\":true"), std::string::npos) << saved;
    EXPECT_TRUE(boost::filesystem::exists(dxf));
    send(R"({"jsonrpc":"2.0","id":8,"method":"tools/call","params":{"name":"load_document","arguments":{"path":"roundtrip.dxf"}}})");
    const std::string loaded = recv();
    EXPECT_EQ(loaded.empty() ? ' ' : loaded[0], '{') << loaded;
    EXPECT_EQ(loaded.find("\"isError\":true"), std::string::npos) << loaded;
    EXPECT_NE(loaded.find("Line"), std::string::npos) << loaded;
#else
    send(R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"save_document","arguments":{"path":"out.dxf"}}})");
    const std::string gated = recv();
    EXPECT_NE(gated.find("LcPersistenceNotAvailable"), std::string::npos) << gated;
#endif

    // stdout must stay JSON-RPC: every received line started with '{'.
    EXPECT_EQ(init.empty() ? ' ' : init[0], '{');
    EXPECT_EQ(tools.empty() ? ' ' : tools[0], '{');
    EXPECT_EQ(created.empty() ? ' ' : created[0], '{') << created;
    EXPECT_EQ(snap.empty() ? ' ' : snap[0], '{') << snap;
    EXPECT_EQ(restored.empty() ? ' ' : restored[0], '{') << restored;
    EXPECT_EQ(denied.empty() ? ' ' : denied[0], '{') << denied;

    close(inPipe[1]);
    fclose(out);
    kill(pid, SIGTERM);
    int status = 0;
    waitpid(pid, &status, 0);
    boost::filesystem::remove_all(temp);
}
#endif
