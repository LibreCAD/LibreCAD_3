// agent_error_test.cpp — WP1 structured errors and runStringEx.

#include <gtest/gtest.h>

#include <lcpython.h>

#include "agent_test_support.h"

TEST(AgentErrorTest, RunStringExCapturesZeroDivision) {
    lc::python::LCPython python;
    auto ns = python.makeNamespace();
    const auto result = python.runStringEx("1/0", ns);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error_type, "ZeroDivisionError");
    EXPECT_FALSE(result.message.empty());
    EXPECT_NE(result.traceback.find("ZeroDivisionError"), std::string::npos);
    // Existing Lua-parity contract stays in place.
    const std::string legacy = python.runString("1/0", ns);
    EXPECT_NE(legacy.find("ZeroDivisionError"), std::string::npos);
}

TEST(AgentErrorTest, DistinctAgentErrorCodes) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string err = session.python.runString(
        "from lcagent.errors import (\n"
        "    LcPersistenceNotAvailable, LcGuiNotAvailable, LcNotFoundError,\n"
        "    LcPathDenied, error_from_run_result)\n"
        "from lcagent import tools, runtime\n"
        "codes = set()\n"
        "try:\n"
        "    runtime.resolve_sandboxed_path('/definitely/outside/root.dxf')\n"
        "except LcPathDenied as exc:\n"
        "    codes.add(exc.to_dict()['code'])\n"
        "try:\n"
        "    tools.tool_get_entity({'id': 999999})\n"
        "except LcNotFoundError as exc:\n"
        "    codes.add(exc.to_dict()['code'])\n"
        "codes.add(LcGuiNotAvailable('no gui').to_dict()['code'])\n"
        "import lc\n"
        "if not hasattr(lc, 'persistence'):\n"
        "    try:\n"
        "        tools.tool_load_document({'path': 'x.dxf'})\n"
        "    except LcPersistenceNotAvailable as exc:\n"
        "        codes.add(exc.to_dict()['code'])\n"
        "else:\n"
        "    codes.add(LcPersistenceNotAvailable('gated').to_dict()['code'])\n"
        "wrapped = error_from_run_result({\n"
        "    'ok': False,\n"
        "    'error_type': 'ZeroDivisionError',\n"
        "    'message': 'division by zero',\n"
        "    'traceback': 'ZeroDivisionError: division by zero',\n"
        "})\n"
        "assert wrapped['code'] == 'ZeroDivisionError'\n"
        "assert 'traceback' in wrapped['data']\n"
        "assert 'ZeroDivisionError' not in wrapped['message'] or wrapped['message'] == 'division by zero'\n"
        "assert 'LcPathDenied' in codes\n"
        "assert 'LcNotFoundError' in codes\n"
        "assert 'LcGuiNotAvailable' in codes\n"
        "assert 'LcPersistenceNotAvailable' in codes\n"
        "ops = tools.tool_list_operations({})\n"
        "assert 'count' in ops and 'operations' in ops\n"
        "assert ops['count'] == len(ops['operations'])\n"
        "from lcagent.schema import manifest\n"
        "import importlib.util\n"
        "assert ops['gui'] == manifest()['gates']['gui']\n"
        "assert ops['gui'] is (importlib.util.find_spec('lcgui') is not None)\n"
        "assert ops['count'] == 0\n"
        "assert ops['operations'] == []\n",
        session.ns);
    ASSERT_EQ(err, "") << err;
}

TEST(AgentErrorTest, PersistenceGateMatchesBuild) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
#if USE_PERSISTENCE
    const std::string script =
        "import lc\n"
        "from lcagent.schema import manifest\n"
        "assert hasattr(lc, 'persistence') == True\n"
        "assert manifest()['gates']['persistence'] == True\n";
#else
    const std::string script =
        "import lc\n"
        "from lcagent.schema import manifest\n"
        "from lcagent.errors import LcPersistenceNotAvailable\n"
        "from lcagent import tools\n"
        "assert hasattr(lc, 'persistence') == False\n"
        "assert manifest()['gates']['persistence'] == False\n"
        "raised = False\n"
        "try:\n"
        "    tools.tool_save_document({'path': 'out.dxf'})\n"
        "except LcPersistenceNotAvailable:\n"
        "    raised = True\n"
        "assert raised\n";
#endif
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}
