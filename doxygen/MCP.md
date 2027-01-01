MCP / Agent Integration (Python API)
====================================

Reference for the shipped headless LibreCAD 3 MCP host. An external MCP
client starts `lcagentd` and speaks newline-delimited JSON-RPC on stdio.
The current implementation plan lives in `docs/python-api-mcp-agent-plan.md`.
Launch, sandbox, and client-config notes live in `lcagent/README.md`.

Status: **implemented.** Protocol revision `2025-11-25`. The host is a
stdlib stdio server. It does not vendor an MCP SDK, run an asyncio worker,
or expose `run_operation`.

What the agent can drive
-----------------------

`lcagentd` exposes LibreCAD 3 as a closed set of **tools**, **resources**,
and **prompts**. The client never evaluates Python source. Kernel entities
stay immutable; mutations go through builders and `lc.operation.*`
transactions.

The surface the host can reach headlessly is the embedded Python `lc`
module plus document persistence when `WITH_PERSISTENCE` is ON:

| Area | `lc.*` namespace | MCP role | Availability |
|------|------------------|----------|--------------|
| Geometry | `lc.geo` | build/inspect inputs | always (Python) |
| Entities | `lc.entity` | serialize / query | always (Python) |
| Builders | `lc.builder` | create / reconstruct | always (Python) |
| Storage | `lc.storage` | document lookup | always (Python) |
| Operations | `lc.operation` | mutate (transacted) | always (Python) |
| Persistence | `lc.persistence` (`File.importFile` / `File.save`) | load/save DXF | `WITH_PERSISTENCE` |

Image and Hatch snapshot as read-only records. Reconstructing either type
stays unsupported: Image has no builder, and Hatch is unbound in Python.
Unbound Hatch objects appear as the nearest bound base, typically
`CADEntity`.

Architectural constraints
-------------------------

1. **`lc` is an embedded pybind11 C++ module, not a standalone package.**
   It is registered via `PYBIND11_EMBEDDED_MODULE(lc, m)` before the
   embedded interpreter initializes. A stock `python` process cannot
   `import lc`. `lcagent` is a stdlib-only data package injected onto
   `sys.path` after interpreter start.

2. **`lcagentd` is the MCP host.** It has no Qt, GLFW, or OpenGL
   dependency. `luacmdinterface` is a renderer CLI and is the wrong
   binary for MCP. `--help` writes usage to stderr; stdout stays empty
   for that flag. A live session writes only JSON-RPC on stdout.

3. **Stdout is sacred.** Persistence and Boost.Log diagnostics are
   redirected to stderr. MCP clients must treat every stdout line as
   JSON-RPC.

4. **Gates.** `WITH_PYTHONSCRIPT` gates the `lc` bindings.
   `WITH_PERSISTENCE` gates load/save; missing persistence returns
   `LcPersistenceNotAvailable`. GUI availability is
   `importlib.util.find_spec("lcgui")` without importing `lcgui`.
   Headless `lcagentd` starts with an empty `operation_registry`.
   `run_operation` is not a shipped tool.

5. **Path sandbox.** `--root` is repeatable. If omitted, the process cwd
   is the only root. Paths outside the root, in-root symlinks, and hard
   links are denied with `LcPathDenied`. `--unrestricted` disables the
   sandbox and stays off in documented client configs.

6. **One process, one document, one interpreter thread.** Mutating tools
   take a process `RLock`. Restore is one undo-able transaction through
   the host-wired `UndoManagerImpl`.

Shipped MCP mapping
-------------------

`initialize` returns protocol `2025-11-25`. Framing is newline-delimited
JSON. Batch requests are rejected.

Tools:

| Tool | Role |
|------|------|
| `manifest` | gate-aware discovery |
| `query_entities` | list/filter by layer, type, id, or bbox; includes block children |
| `get_entity` | one entity JSON, including block children |
| `create_entity` | v1 creatable types only |
| `modify_entities` | Move / Copy / Rotate / Scale / Remove |
| `snapshot` / `restore` | checkpoints; restore classifies before mutating |
| `undo` / `redo` | host-wired undo manager |
| `load_document` / `save_document` | persistence + path sandbox; unknown save `type` is rejected |
| `list_operations` | read `operation_registry`; `gui` matches `manifest().gates.gui` |

v1 creatable types: Line, Circle, Arc, Point, Ellipse, LWPolyline, Spline,
Text, MText, DimAligned, DimAngular, DimDiametric, DimLinear, DimOrdinate,
DimRadial, Insert, CustomEntity. `ScriptCustomEntity` is readable and not
creatable through `create_entity`.

Resources:

- `lcagent://schema` — `manifest()`
- `lcagent://document/current` — snapshot
- `lcagent://entity/<id>` — one entity, including block children; listed as
  a template and as concrete current ids

Prompts: `rectangle` and `gear_outline` emit builder instructions. They do
not invoke GUI operations.

A minimal client config:

```json
{
  "mcpServers": {
    "librecad": {
      "command": "lcagentd",
      "args": ["--root", "/path/to/drawings"]
    }
  }
}
```

In-process authoring still uses the embedded interpreter:

```python
# Runs inside the interpreter that lcagentd / AgentSession boots.
from lcagent.serialize import from_json

line = from_json(
    {"type": "Line",
     "layer": "0",
     "start": {"x": 0, "y": 0, "z": 0},
     "end": {"x": 10, "y": 0, "z": 0}},
    document)
```

Out of scope
------------

- Replacing Lua; changing kernel entity semantics; new CAD features.
- Bundling an MCP client.
- Embedding MCP inside the Qt GUI, Streamable HTTP / OAuth transports,
  an asyncio worker, Hatch binding, ImageBuilder, `run_operation`, or an
  official MCP SDK adapter.

In-repo source files
--------------------

- `docs/python-api-mcp-agent-plan.md` — implementation plan and remaining
  residual limitations.
- `lcagent/README.md` — launch recipe, sandbox flags, and tool contracts.
- `lcagent/` — stdlib stdio MCP package.
- `lcagentd/` — headless host.
- `doxygen/Scripting.md` — Lua + Python scripting architecture.
- `lcadpythonscript/lcpython.h` / `lcpython.cpp` — embedded-module boot.
- `lcadpythonscript/bridge/py_lc*.cpp` — `lc.*` binding surface.
