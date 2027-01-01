MCP / Agent Integration (Python API)
====================================

Concise, self-contained reference for exposing LibreCAD 3's Python API to an
external **Model-Context-Protocol (MCP) server** and LLM agent. This is a
design reference only — the agent/MCP layer (`lcagent`) is *not yet
implemented*; the gaps listed here are the work to be done.

Status: **design reference / RFC.** No code. See "Gaps" for what must be
built first.

What the agent can drive
-----------------------

An MCP server would expose LibreCAD 3 as a set of **tools** (operations),
**resources** (document/entity state as JSON), and **prompts** (canned
tasks), speaking MCP JSON-RPC to a client (Claude Desktop, an in-app agent,
etc.). The client never touches the kernel directly — it only issues tool
calls that the server translates into kernel operations.

The surface the agent can reach headlessly is the **Python `lc` module**
plus document persistence:

| Area | `lc.*` namespace | MCP role | Availability |
|------|------------------|----------|--------------|
| Geometry | `lc.geo` (Coordinate, Area, Arc, ...) | build/inspect inputs | always (Python) |
| Entities | `lc.entity` (Line, Circle, Arc, Ellipse, Spline, Dimension, Text, Insert, ...) | read/serialize | always (Python) |
| Builders | `lc.builder` (LineBuilder, CircleBuilder, CustomEntityBuilder, ...) | create entities | always (Python) |
| Storage | `lc.storage` (Document, StorageManager, EntityContainer) | query document | always (Python) |
| Operations | `lc.operation` (EntityBuilder, AddBlock, Push, Remove, ...) | mutate (transacted) | always (Python) |
| Events | `lc.event` (register / deregister) | interactive hooks | always (Python) |
| Persistence | `lc.persistence` (File.open / File.save) | load/save DXF·DWG | `WITH_PERSISTENCE` |

Entity mutation is **always** through `lc.operation.*` transactions
(`EntityBuilder` + `AddBlock` + `execute()`), because kernel entities are
immutable (`shared_ptr<const T>` holder policy). Agents stage entities into
builders and execute; they never mutate in place.

Critical architectural constraints
----------------------------------

1. **`lc` is an embedded pybind11 C++ module, not a standalone package.**
   It is registered via `PYBIND11_EMBEDDED_MODULE(lc, m)`
   (`lcadpythonscript/lcpython.cpp`) *before* the embedded interpreter
   initializes, so it is only importable **inside the embedded runtime**
   that `lcpython` boots. A separate `python` process cannot `import lc`.
   Consequence: the agent layer is an **injected pure-Python data tree**
   (like `lcUIPy`), loaded into the embedded interpreter — not a pip
   package. The MCP *client* is external and speaks JSON-RPC only.

2. **Operations are discovered via `lc.operation_registry`.**
   `@lc.register_operation` (`lcadpythonscript/bridge/py_lc.cpp`) writes
   each op class into that dict; the C++ `OperationLoader` reads it. An
   MCP "list operations" tool reads `lc.operation_registry` — it does **not**
   `inspect` the `lcUIPy` tree from disk.

3. **Two build gates.** `WITH_PYTHONSCRIPT` (default ON) gates the whole
   `lc`/`lcgui` scripting path; `WITH_PERSISTENCE` (default ON) gates
   `lc.persistence`. MCP tools that depend on an OFF gate must degrade
   gracefully (structured "not available" error, not a traceback).

4. **Headless vs GUI.** `lcgui` (reaching a live `MainWindow`) is optional.
   Interactive "create entity by clicking" ops need `lcgui`; document /
   entity / query / persistence tools do not. Headless mode runs the
   headless-only toolset.

Gaps that must be closed before an MCP server exists
----------------------------------------------------

Verified: none of the following exist in the tree today
(`lcadpythonscript`, `lcscripting`, `lcUIPy`).

- **JSON serialization** — entity↔JSON and document snapshot/restore.
- **Structured errors** — `LCPython::runString/runFile` returns a bare
  `std::string` traceback; MCP needs typed errors with `code`/`message`.
- **Discovery / schema** — a `manifest()` mapping ops, entity types and
  their JSON schemas (gate-aware).
- **Async bridge** — MCP is `asyncio`; kernel calls are synchronous and
  GIL-bound, so they must be offloaded to a worker thread with a scoped GIL
  window and a single-owner lock.
- **Type stubs** — `lc/*.pyi` + `py.typed` so agent code is authorable.

These are the gaps the implementation plan tracks (WP0–WP7).

Proposed MCP mapping (target)
----------------------------

- **tools** — `list_operations`, `run_operation(name, params)`,
  `create_entity(spec)`, `query_entities(filter)`, `load_document(path)`,
  `save_document(path)`, `snapshot()`, `restore(snapshot)`.
- **resources** — `lcagent://schema` (manifest), `lcagent://document/<id>`,
  `lcagent://entity/<id>`.
- **prompts** — canned, headless-safe tasks (gear, rectangle grid).

A minimal headless smoke flow, once `lcagent` exists:

```python
# Runs inside the embedded interpreter (host has booted lcpython).
import lc, lcagent

doc = document                      # injected by LCPython.setDocument
line = lcagent.serialize.from_json(
    {"type": "line",
     "layer": "0",
     "start": [0, 0, 0], "end": [10, 0, 0]}, doc)
lcagent.document.commit(doc, [line])      # EntityBuilder + execute()
# ... save via lc.persistence.File.save(doc, "out.dxf",
#                                      lc.persistence.File.Type.LIBDXFRW_DXF_R2010)
```

(Signatures are illustrative of the *target* API and will be pinned by the
WP0 frozen contracts.)

Out of scope
------------

- Replacing Lua; changing kernel entity semantics; new CAD features.
- Bundling an MCP client. This doc only specifies the *server-side*
  surface and the kernel interfaces that must exist to support it.

In-repo source files (authoritative, no external links required)
---------------------------------------------------------------

- `doxygen/Scripting.md` — Lua + Python scripting architecture.
- `lcadpythonscript/lcpython.h` / `lcpython.cpp` — `LCPython` /
  `PythonInit` facade and the embedded-module registration.
- `lcadpythonscript/bridge/py_lc*.cpp` — the `lc.*` binding surface
  (`py_lc.cpp` holds `register_operation` and `operation_registry`).
- `lcUIPy/` — Python operations/plugins (`Operations`, `CreateOperations`,
  `plugins/rectangle`, `plugins/gear`).
- `luacmdinterface/main.cpp` — headless `.py` host reference.
