// agent_concurrency_test.cpp — WP4 sequential mutating tools.

#include <gtest/gtest.h>

#include "agent_test_support.h"

TEST(AgentConcurrencyTest, OverlappingToolCallsStaySerialized) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
from lcagent.runtime import locked_call
from lcagent.tools import tool_create_entity, tool_query_entities

def create_line(x):
    return tool_create_entity({'entity': {
        'type': 'Line', 'layer': '0',
        'start': {'x': float(x), 'y': 0.0, 'z': 0.0},
        'end': {'x': float(x) + 1.0, 'y': 1.0, 'z': 0.0},
    }})

# v1 has no worker pool; overlapping client requests still complete through
# the process lock. Drive two creates "without waiting" by queueing both
# through the same lock the MCP server uses.
first = locked_call(create_line, 0)
second = locked_call(create_line, 2)
assert first['type'] == 'Line'
assert second['type'] == 'Line'
counted = tool_query_entities({'type': 'Line'})
assert counted['count'] == 2
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}
