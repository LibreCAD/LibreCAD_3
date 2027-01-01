#pragma once

#include <lcpython.h>
#include <pybind11/stl.h>

#include <cad/storage/documentimpl.h>
#include <cad/storage/storagemanagerimpl.h>
#include <cad/storage/undomanagerimpl.h>

#include <boost/filesystem.hpp>
#include <memory>
#include <string>
#include <vector>

#ifndef LCAGENT_RUNTIME_DIR
#define LCAGENT_RUNTIME_DIR ""
#endif

#ifndef LCAGENTD_EXECUTABLE
#define LCAGENTD_EXECUTABLE ""
#endif

#ifndef LC_UNITTEST_RES_DIR
#define LC_UNITTEST_RES_DIR ""
#endif

namespace lc {
namespace agent_test {

inline std::string runtimeDir() {
    return LCAGENT_RUNTIME_DIR;
}

inline std::string lcagentdPath() {
    return LCAGENTD_EXECUTABLE;
}

struct AgentSession {
    std::shared_ptr<lc::storage::StorageManagerImpl> storage;
    std::shared_ptr<lc::storage::DocumentImpl> document;
    std::shared_ptr<lc::storage::UndoManagerImpl> undo;
    lc::python::LCPython python;
    lc::python::PyNamespace ns;

    AgentSession()
        : storage(std::make_shared<lc::storage::StorageManagerImpl>()),
          document(std::make_shared<lc::storage::DocumentImpl>(storage)),
          undo(std::make_shared<lc::storage::UndoManagerImpl>(20)),
          ns(python.makeNamespace()) {
        document->commitProcessEvent().connect<lc::storage::UndoManagerImpl,
            &lc::storage::UndoManagerImpl::on_CommitProcessEvent>(undo.get());
        python.setDocument(ns, document);
        ns.set("undo_manager", undo);
        ns.set("lcagent_parent", runtimeDir());
        const auto sourceRoot = boost::filesystem::path(LC_UNITTEST_RES_DIR).parent_path();
        ns.set("lc_stubs_dir", (sourceRoot / "lcadpythonscript" / "stubs").string());
        const std::string temp = boost::filesystem::temp_directory_path().string();
        std::vector<std::string> roots{temp};
        ns.set("lcagent_roots", roots);
        ns.set("lcagent_unrestricted", false);
    }

    ~AgentSession() {
        // Insert entities keep a Document shared_ptr, and the document stores
        // those inserts. Drop runtime refs, undo history, and entities so the
        // document can leave DocumentList before later GUI plugin replay.
        python.runString(
            "import sys\n"
            "runtime = sys.modules.get('lcagent.runtime')\n"
            "if runtime is not None and hasattr(runtime, 'release_host_state'):\n"
            "    runtime.release_host_state()\n",
            ns);
        if (undo) {
            undo->removeUndoables();
        }
        if (document) {
            const auto entities = document->entityContainer().asVector();
            for (const auto& entity : entities) {
                document->removeEntity(entity);
            }
        }
    }

    std::string injectAndImport() {
        return python.runString(
            "import sys\n"
            "parent = lcagent_parent\n"
            "if parent in sys.path:\n"
            "    sys.path.remove(parent)\n"
            "sys.path.insert(0, parent)\n"
            "import lcagent\n"
            "import lcagent.runtime as runtime\n"
            "runtime.configure(document=document, undo_manager=undo_manager,\n"
            "                  roots=list(lcagent_roots), unrestricted=False)\n",
            ns);
    }
};

} // namespace agent_test
} // namespace lc
