// lcagentd — headless MCP host for LibreCAD 3.
//
// One process, one interpreter, one current document, one in-flight mutating
// tool. No Qt, GLFW, or OpenGL. stdout is reserved for MCP JSON-RPC; logs and
// --help go to stderr.
//
// Startup:
//   1. configureForApplication
//   2. StorageManagerImpl + DocumentImpl
//   3. UndoManagerImpl connected to commitProcessEvent
//   4. LCPython namespace + setDocument
//   5. inject undo_manager and sandbox roots
//   6. sys.path insert of the lcagent parent
//   7. import lcagent and enter mcp_stdio.serve()

#include <lcpython.h>

#include <cad/storage/documentimpl.h>
#include <cad/storage/storagemanagerimpl.h>
#include <cad/storage/undomanagerimpl.h>

#include <pybind11/embed.h>
#include <pybind11/stl.h>

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#include <limits.h>
#include <unistd.h>
#else
#include <limits.h>
#include <unistd.h>
#endif

namespace py = pybind11;
namespace fs = std::filesystem;

namespace {

struct HostState {
    lc::storage::Document_SPtr document;
    lc::storage::UndoManagerImpl_SPtr undoManager;
    lc::python::PyNamespace* ns = nullptr;
};

std::string executableDirectory(const char* argv0) {
#ifdef _WIN32
    char buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
        std::error_code ec;
        const fs::path resolved = fs::weakly_canonical(buffer, ec);
        if (!ec) {
            return resolved.parent_path().string();
        }
        return fs::path(buffer).parent_path().string();
    }
#elif defined(__APPLE__)
    char buffer[PATH_MAX];
    uint32_t size = sizeof(buffer);
    if (_NSGetExecutablePath(buffer, &size) == 0) {
        std::error_code ec;
        const fs::path resolved = fs::weakly_canonical(buffer, ec);
        if (!ec) {
            return resolved.parent_path().string();
        }
        return fs::path(buffer).parent_path().string();
    }
#else
    char buffer[PATH_MAX];
    const ssize_t length = readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
    if (length > 0) {
        buffer[length] = '\0';
        std::error_code ec;
        const fs::path resolved = fs::weakly_canonical(buffer, ec);
        if (!ec) {
            return resolved.parent_path().string();
        }
        return fs::path(buffer).parent_path().string();
    }
#endif
    fs::path candidate(argv0 ? argv0 : "");
    if (candidate.is_relative()) {
        candidate = fs::absolute(candidate);
    }
    return candidate.parent_path().string();
}

bool isPackageRoot(const fs::path& root) {
    return fs::is_regular_file(root / "__init__.py");
}

fs::path resolveLcagentRoot(const std::string& applicationDirectory) {
    const std::vector<fs::path> candidates = {
        fs::path(applicationDirectory) / "lcagent",
        fs::path(applicationDirectory) / ".." / "lcagent",
        fs::path(applicationDirectory) / ".." / "share" / "librecad" / "lcagent",
        fs::path(applicationDirectory) / ".." / "Resources" / "lcagent",
        fs::path(applicationDirectory) / ".." / "Resources" / "librecad" / "lcagent",
    };
    for (const auto& candidate : candidates) {
        std::error_code ec;
        const fs::path normalized = fs::weakly_canonical(candidate, ec);
        const fs::path check = ec ? candidate : normalized;
        if (isPackageRoot(check)) {
            return check;
        }
    }
    return {};
}

void printHelp() {
    std::cerr
        << "lcagentd — headless LibreCAD 3 MCP host\n"
        << "\n"
        << "Usage: lcagentd [--root DIR]... [--unrestricted] [--help]\n"
        << "\n"
        << "Speaks MCP JSON-RPC on stdio. stdout is reserved for protocol\n"
        << "messages; diagnostics go to stderr.\n"
        << "\n"
        << "  --root DIR        Allow load/save only inside DIR (repeatable).\n"
        << "                    Defaults to the process working directory.\n"
        << "  --unrestricted    Disable the path sandbox (not for client configs).\n"
        << "  --help            Print this help to stderr and exit.\n"
        << "\n"
        << "luacmdinterface is a renderer CLI and is not an MCP host.\n";
}

void connectUndo(HostState& state) {
    if (!state.document || !state.undoManager) {
        return;
    }
    state.document->commitProcessEvent().connect<lc::storage::UndoManagerImpl,
        &lc::storage::UndoManagerImpl::on_CommitProcessEvent>(state.undoManager.get());
}

void disconnectUndo(HostState& state) {
    if (!state.document || !state.undoManager) {
        return;
    }
    state.document->commitProcessEvent().disconnect<lc::storage::UndoManagerImpl,
        &lc::storage::UndoManagerImpl::on_CommitProcessEvent>(state.undoManager.get());
}

// Persistence and Boost.Log write diagnostics to the process stdout. MCP
// requires that stream to carry only JSON-RPC, so keep a private copy of the
// original stdout for protocol writes and point fd 1 at stderr.
int isolateProtocolStdout() {
#ifdef _WIN32
    const int protocolFd = _dup(_fileno(stdout));
    if (protocolFd < 0 || _dup2(_fileno(stderr), _fileno(stdout)) < 0) {
        return -1;
    }
    return protocolFd;
#else
    const int protocolFd = dup(STDOUT_FILENO);
    if (protocolFd < 0 || dup2(STDERR_FILENO, STDOUT_FILENO) < 0) {
        return -1;
    }
    return protocolFd;
#endif
}

} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> roots;
    bool unrestricted = false;
    bool help = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            help = true;
        } else if (arg == "--unrestricted") {
            unrestricted = true;
        } else if (arg == "--root") {
            if (i + 1 >= argc) {
                std::cerr << "lcagentd: --root requires a directory\n";
                return 2;
            }
            roots.push_back(argv[++i]);
        } else {
            std::cerr << "lcagentd: unknown argument: " << arg << "\n";
            printHelp();
            return 2;
        }
    }

    if (help) {
        printHelp();
        return 0;
    }

    if (roots.empty()) {
        roots.push_back(fs::current_path().string());
    }

    const int protocolFd = isolateProtocolStdout();
    if (protocolFd < 0) {
        std::cerr << "lcagentd: could not isolate MCP stdout from diagnostics\n";
        return 2;
    }

    const std::string appDir = executableDirectory(argv[0]);
    try {
        lc::python::PythonInit::configureForApplication(appDir);
        lc::python::PythonInit::initialize();
    } catch (const std::exception& error) {
        std::cerr << "lcagentd: Python runtime initialization failed: "
                  << error.what() << "\n";
        return 2;
    }

    auto storage = std::make_shared<lc::storage::StorageManagerImpl>();
    HostState state;
    state.document = std::make_shared<lc::storage::DocumentImpl>(storage);
    state.undoManager = std::make_shared<lc::storage::UndoManagerImpl>(20);
    connectUndo(state);

    lc::python::LCPython python;
    auto ns = python.makeNamespace();
    state.ns = &ns;
    python.setDocument(ns, state.document);
    ns.set("undo_manager", state.undoManager);
    ns.set("lcagent_roots", roots);
    ns.set("lcagent_unrestricted", unrestricted);
    ns.set("lcagent_stdout_fd", protocolFd);

    // cpp_function allocates Python objects; the interpreter is in the
    // permanent GIL-release state after initialize(), so construct it under
    // the GIL. ns.set() cannot do that for the argument itself.
    {
        py::gil_scoped_acquire gil;
        ns.dict()["lcagent_bind_document"] = py::cpp_function(
            [&state](lc::storage::Document_SPtr document) {
                disconnectUndo(state);
                state.document = document;
                state.undoManager = std::make_shared<lc::storage::UndoManagerImpl>(20);
                connectUndo(state);
                if (state.ns != nullptr) {
                    state.ns->dict()["document"] = state.document;
                    state.ns->dict()["undo_manager"] = state.undoManager;
                }
            });
    }

    const fs::path packageRoot = resolveLcagentRoot(appDir);
    if (packageRoot.empty()) {
        std::cerr << "lcagentd: could not locate the lcagent package beside the host\n";
        return 2;
    }
    const std::string packageParent = packageRoot.parent_path().string();

    {
        py::gil_scoped_acquire gil;
        py::module_ sys = py::module_::import("sys");
        py::list path = sys.attr("path");
        path.attr("insert")(0, packageParent);
        ns.dict()["lcagent_parent"] = packageParent;
    }

    const char* boot = R"PY(
import os, sys
sys.stdout = os.fdopen(int(lcagent_stdout_fd), "w", buffering=1, closefd=False)
import lcagent.runtime as _lcagent_runtime
_lcagent_runtime._HOST_NAMESPACE = {
    "document": document,
    "undo_manager": undo_manager,
    "lcagent_roots": lcagent_roots,
    "lcagent_unrestricted": lcagent_unrestricted,
    "lcagent_bind_document": lcagent_bind_document,
}
_lcagent_runtime.configure(
    document=document,
    undo_manager=undo_manager,
    roots=list(lcagent_roots),
    unrestricted=bool(lcagent_unrestricted),
    bind_document=lcagent_bind_document,
)
import lcagent.mcp_stdio as _lcagent_mcp
_lcagent_mcp.serve()
)PY";

    const std::string error = python.runString(boot, ns);
    if (!error.empty()) {
        std::cerr << "lcagentd: MCP server failed:\n" << error << "\n";
        return 2;
    }
    return 0;
}
