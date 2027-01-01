// agent_mcp_stdio_test.cpp — WP5 spawn lcagentd and speak MCP over stdio.

#include <gtest/gtest.h>

#include "agent_test_support.h"

#include <boost/filesystem.hpp>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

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

class StdioSession {
public:
    explicit StdioSession(const std::string& exe) : exe_(exe) {}

    bool start(const std::string& root) {
#ifdef _WIN32
        SECURITY_ATTRIBUTES sa;
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = nullptr;
        sa.bInheritHandle = TRUE;
        HANDLE in_read = nullptr;
        HANDLE out_write = nullptr;
        if (!CreatePipe(&in_read, &in_write_, &sa, 0)) {
            return false;
        }
        if (!SetHandleInformation(in_write_, HANDLE_FLAG_INHERIT, 0)) {
            return false;
        }
        if (!CreatePipe(&out_read_, &out_write, &sa, 0)) {
            return false;
        }
        if (!SetHandleInformation(out_read_, HANDLE_FLAG_INHERIT, 0)) {
            return false;
        }

        STARTUPINFOA si;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = in_read;
        si.hStdOutput = out_write;
        si.hStdError = GetStdHandle(STD_ERROR_HANDLE);

        std::string command = "\"" + exe_ + "\" --root \"" + root + "\"";
        std::vector<char> mutable_command(command.begin(), command.end());
        mutable_command.push_back('\0');
        char previous_pythonpath[32767];
        const DWORD previous_len = GetEnvironmentVariableA(
            "PYTHONPATH", previous_pythonpath, sizeof(previous_pythonpath));
        const bool had_pythonpath = previous_len > 0
            || GetLastError() != ERROR_ENVVAR_NOT_FOUND;
        SetEnvironmentVariableA("PYTHONPATH", "/__librecad_python_poison__");
        ZeroMemory(&process_, sizeof(process_));
        const BOOL ok = CreateProcessA(
            nullptr,
            mutable_command.data(),
            nullptr,
            nullptr,
            TRUE,
            CREATE_NO_WINDOW,
            nullptr,
            nullptr,
            &si,
            &process_);
        if (had_pythonpath && previous_len < sizeof(previous_pythonpath)) {
            SetEnvironmentVariableA("PYTHONPATH", previous_pythonpath);
        } else {
            SetEnvironmentVariableA("PYTHONPATH", nullptr);
        }
        CloseHandle(in_read);
        CloseHandle(out_write);
        return ok == TRUE;
#else
        if (pipe(in_pipe_) != 0 || pipe(out_pipe_) != 0) {
            return false;
        }
        pid_ = fork();
        if (pid_ < 0) {
            return false;
        }
        if (pid_ == 0) {
            dup2(in_pipe_[0], STDIN_FILENO);
            dup2(out_pipe_[1], STDOUT_FILENO);
            close(in_pipe_[1]);
            close(out_pipe_[0]);
            setenv("PYTHONPATH", "/__librecad_python_poison__", 1);
            execl(exe_.c_str(), exe_.c_str(), "--root", root.c_str(), nullptr);
            _exit(127);
        }
        close(in_pipe_[0]);
        close(out_pipe_[1]);
        out_ = fdopen(out_pipe_[0], "r");
        return out_ != nullptr;
#endif
    }

    bool send(const std::string& line) {
        const std::string payload = line + "\n";
#ifdef _WIN32
        DWORD written = 0;
        return WriteFile(in_write_, payload.data(), static_cast<DWORD>(payload.size()), &written, nullptr)
            && written == payload.size();
#else
        return write(in_pipe_[1], payload.data(), payload.size())
            == static_cast<ssize_t>(payload.size());
#endif
    }

    std::string recv() {
#ifdef _WIN32
        std::string line;
        char ch = 0;
        DWORD got = 0;
        while (ReadFile(out_read_, &ch, 1, &got, nullptr) && got == 1) {
            line.push_back(ch);
            if (ch == '\n') {
                break;
            }
        }
        return line;
#else
        char* buffer = nullptr;
        size_t n = 0;
        const ssize_t got = getline(&buffer, &n, out_);
        std::string line = (got > 0 && buffer) ? buffer : "";
        free(buffer);
        return line;
#endif
    }

    void stop() {
#ifdef _WIN32
        if (in_write_) {
            CloseHandle(in_write_);
            in_write_ = nullptr;
        }
        if (process_.hProcess) {
            WaitForSingleObject(process_.hProcess, 2000);
            TerminateProcess(process_.hProcess, 0);
            WaitForSingleObject(process_.hProcess, 2000);
            CloseHandle(process_.hProcess);
            CloseHandle(process_.hThread);
            process_.hProcess = nullptr;
            process_.hThread = nullptr;
        }
        if (out_read_) {
            CloseHandle(out_read_);
            out_read_ = nullptr;
        }
#else
        if (in_pipe_[1] >= 0) {
            close(in_pipe_[1]);
            in_pipe_[1] = -1;
        }
        if (out_) {
            fclose(out_);
            out_ = nullptr;
            out_pipe_[0] = -1;
        }
        if (pid_ > 0) {
            kill(pid_, SIGTERM);
            int status = 0;
            waitpid(pid_, &status, 0);
            pid_ = -1;
        }
#endif
    }

    ~StdioSession() { stop(); }

private:
    std::string exe_;
#ifdef _WIN32
    HANDLE in_write_ = nullptr;
    HANDLE out_read_ = nullptr;
    PROCESS_INFORMATION process_{};
#else
    int in_pipe_[2] = {-1, -1};
    int out_pipe_[2] = {-1, -1};
    pid_t pid_ = -1;
    FILE* out_ = nullptr;
#endif
};

std::string outsideSandboxPath() {
#ifdef _WIN32
    return "C:\\Windows\\win.ini";
#else
    return "/etc/passwd";
#endif
}

} // namespace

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

TEST(AgentMcpStdioTest, StdioSessionCreatesSnapshotsAndRejectsEscapes) {
    const std::string exe = lc::agent_test::lcagentdPath();
    ASSERT_TRUE(boost::filesystem::exists(exe));

    const auto temp = boost::filesystem::temp_directory_path()
        / boost::filesystem::unique_path("lcagentd-%%%%-%%%%");
    boost::filesystem::create_directories(temp);

    StdioSession session(exe);
    ASSERT_TRUE(session.start(temp.string()));

    auto expect_json = [](const std::string& line) {
        EXPECT_FALSE(line.empty());
        EXPECT_EQ(line.empty() ? ' ' : line[0], '{') << line;
    };

    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"test","version":"0"}}})"));
    const std::string init = session.recv();
    expect_json(init);
    EXPECT_NE(init.find("\"jsonrpc\""), std::string::npos);
    EXPECT_NE(init.find("lcagentd"), std::string::npos);
    EXPECT_NE(init.find("2025-11-25"), std::string::npos);

    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","method":"notifications/initialized"})"));
    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","id":2,"method":"tools/list","params":{}})"));
    const std::string tools = session.recv();
    expect_json(tools);
    EXPECT_NE(tools.find("create_entity"), std::string::npos);
    EXPECT_NE(tools.find("manifest"), std::string::npos);

    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"create_entity","arguments":{"entity":{"type":"Line","layer":"0","start":{"x":0,"y":0,"z":0},"end":{"x":3,"y":4,"z":0}}}}})"));
    const std::string created = session.recv();
    expect_json(created);
    EXPECT_NE(created.find("Line"), std::string::npos);

    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","id":30,"method":"tools/call","params":{"name":"create_entity","arguments":{"entity":{"type":"Circle","layer":"0","center":{"x":1,"y":2,"z":0},"radius":5}}}})"));
    const std::string created_circle = session.recv();
    expect_json(created_circle);
    EXPECT_NE(created_circle.find("Circle"), std::string::npos);

    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","id":31,"method":"tools/call","params":{"name":"create_entity","arguments":{"entity":{"type":"Arc","layer":"0","center":{"x":0,"y":0,"z":0},"radius":2,"startAngle":0,"endAngle":3.141592653589793,"CCW":true}}}})"));
    const std::string created_arc = session.recv();
    expect_json(created_arc);
    EXPECT_NE(created_arc.find("Arc"), std::string::npos);

    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"snapshot","arguments":{}}})"));
    const std::string snap = session.recv();
    expect_json(snap);
    EXPECT_NE(snap.find("entities"), std::string::npos);

    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","id":5,"method":"tools/call","params":{"name":"restore","arguments":{"snapshot":{"layers":[{"name":"0","frozen":false,"color":{"r":255,"g":255,"b":255,"a":255},"lineWidth":1.0}],"blocks":[],"linePatterns":[],"entities":[{"type":"Line","layer":"0","id":1,"start":{"x":0,"y":0,"z":0},"end":{"x":3,"y":4,"z":0}},{"type":"Circle","layer":"0","id":2,"center":{"x":1,"y":2,"z":0},"radius":5},{"type":"Arc","layer":"0","id":3,"center":{"x":0,"y":0,"z":0},"radius":2,"startAngle":0,"endAngle":3.141592653589793,"CCW":true}]}}}})"));
    const std::string restored = session.recv();
    expect_json(restored);
    EXPECT_EQ(restored.find("\"isError\":true"), std::string::npos) << restored;

    const std::string denied_path = jsonEscape(outsideSandboxPath());
    ASSERT_TRUE(session.send(std::string("{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"load_document\",\"arguments\":{\"path\":\"")
                             + denied_path + "\"}}}"));
    const std::string denied = session.recv();
    expect_json(denied);
    EXPECT_NE(denied.find("LcPathDenied"), std::string::npos) << denied;

#if USE_PERSISTENCE
    const auto dxf = temp / "roundtrip.dxf";
    ASSERT_TRUE(session.send(std::string("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/call\",\"params\":{\"name\":\"save_document\",\"arguments\":{\"path\":\"")
                             + jsonEscape(dxf.string()) + "\"}}}"));
    const std::string saved = session.recv();
    expect_json(saved);
    EXPECT_EQ(saved.find("\"isError\":true"), std::string::npos) << saved;
    EXPECT_TRUE(boost::filesystem::exists(dxf));
    session.stop();

    StdioSession reloaded(exe);
    ASSERT_TRUE(reloaded.start(temp.string()));
    ASSERT_TRUE(reloaded.send(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":"test","version":"0"}}})"));
    const std::string reinit = reloaded.recv();
    expect_json(reinit);
    ASSERT_TRUE(reloaded.send(std::string("{\"jsonrpc\":\"2.0\",\"id\":8,\"method\":\"tools/call\",\"params\":{\"name\":\"load_document\",\"arguments\":{\"path\":\"")
                             + jsonEscape(dxf.string()) + "\"}}}"));
    const std::string loaded = reloaded.recv();
    expect_json(loaded);
    EXPECT_EQ(loaded.find("\"isError\":true"), std::string::npos) << loaded;

    ASSERT_TRUE(reloaded.send(R"({"jsonrpc":"2.0","id":9,"method":"tools/call","params":{"name":"query_entities","arguments":{"type":"Line"}}})"));
    const std::string lines = reloaded.recv();
    expect_json(lines);
    EXPECT_NE(lines.find("\"count\":1"), std::string::npos) << lines;

    ASSERT_TRUE(reloaded.send(R"({"jsonrpc":"2.0","id":10,"method":"tools/call","params":{"name":"query_entities","arguments":{"type":"Circle"}}})"));
    const std::string circles = reloaded.recv();
    expect_json(circles);
    EXPECT_NE(circles.find("\"count\":1"), std::string::npos) << circles;

    ASSERT_TRUE(reloaded.send(R"({"jsonrpc":"2.0","id":11,"method":"tools/call","params":{"name":"query_entities","arguments":{"type":"Arc"}}})"));
    const std::string arcs = reloaded.recv();
    expect_json(arcs);
    EXPECT_NE(arcs.find("\"count\":1"), std::string::npos) << arcs;
    reloaded.stop();
#else
    ASSERT_TRUE(session.send(R"({"jsonrpc":"2.0","id":7,"method":"tools/call","params":{"name":"save_document","arguments":{"path":"out.dxf"}}})"));
    const std::string gated = session.recv();
    expect_json(gated);
    EXPECT_NE(gated.find("LcPersistenceNotAvailable"), std::string::npos) << gated;
    session.stop();
#endif

    boost::filesystem::remove_all(temp);
}
