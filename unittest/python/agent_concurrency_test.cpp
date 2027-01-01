// agent_concurrency_test.cpp — WP4 sequential mutating tools.

#include <gtest/gtest.h>

#include "agent_test_support.h"

TEST(AgentConcurrencyTest, OverlappingToolCallsStaySerialized) {
    lc::agent_test::AgentSession session;
    ASSERT_EQ(session.injectAndImport(), "");
    const std::string script = R"PY(
import threading
from lcagent.mcp_stdio import handle_request
from lcagent.tools import tool_query_entities

barrier = threading.Barrier(2)
results = [None, None]
errors = []

def worker(index, x):
    try:
        barrier.wait(timeout=5)
        results[index] = handle_request({
            'jsonrpc': '2.0',
            'id': index + 1,
            'method': 'tools/call',
            'params': {
                'name': 'create_entity',
                'arguments': {'entity': {
                    'type': 'Line', 'layer': '0',
                    'start': {'x': float(x), 'y': 0.0, 'z': 0.0},
                    'end': {'x': float(x) + 1.0, 'y': 1.0, 'z': 0.0},
                }},
            },
        })
    except Exception as exc:
        errors.append(exc)

threads = [
    threading.Thread(target=worker, args=(0, 0.0)),
    threading.Thread(target=worker, args=(1, 2.0)),
]
for thread in threads:
    thread.start()
for thread in threads:
    thread.join(timeout=10)
assert not errors, errors
assert results[0] is not None and results[1] is not None
assert results[0]['result']['isError'] is False
assert results[1]['result']['isError'] is False
assert results[0]['result']['structuredContent']['type'] == 'Line'
assert results[1]['result']['structuredContent']['type'] == 'Line'
counted = tool_query_entities({'type': 'Line'})
assert counted['count'] == 2
)PY";
    ASSERT_EQ(session.python.runString(script.c_str(), session.ns), "");
}
