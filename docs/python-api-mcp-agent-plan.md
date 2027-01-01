# Plan: Make the LibreCAD_3 Python API MCP / Agent-Ready

Status: implementation plan. Baseline review 2026-12-31 against the current
tree (`lcadpythonscript`, `lcUIPy`, `luacmdinterface`, `unittest/python`,
isolated CPython runtime). This document replaces v2.

## 0. Goal & scope

Add the interfaces an external MCP client and an LLM agent need to drive
LibreCAD_3 **headlessly and safely**:

1. Structured JSON entity/document serialization (entities <-> JSON)
2. Structured error reporting
3. API discovery / introspection (entities, builders, tools, gates)
4. A process/stdio MCP host whose stdout carries only MCP messages
5. A single-owner concurrency model that respects the existing GIL policy
6. Type stubs (`.pyi`) + `py.typed` for authoring against `lc`

Safety here means: no arbitrary Python `eval` from MCP, path-sandboxed
load/save, structured errors, and tools that report missing compile-time
or host features instead of throwing raw tracebacks.

Out of scope: replacing Lua, changing kernel entity semantics, new CAD
features, packaging an MCP *client*, embedding MCP inside the Qt GUI in
v1, Streamable HTTP / OAuth transports, and binding currently unbound
kernel types (`Hatch`).

## 1. Grounding — what exists today (verified 2026-12-31)

- Kernel bindings live in the **`lcpythonscript` shared library**, embedded
  module `lc`, wired in `lcadpythonscript/lcpython.cpp`
  (`PYBIND11_EMBEDDED_MODULE(lc, m)` at line 70). Submodules: `geo`,
  `meta`, `entity`, `builder`, `storage`, `operation`, `maths`, `event`,
  and `persistence` when `USE_PERSISTENCE` is 1.
- Top-level `lc` also exposes `Visitable`, `Color`, `EntityCoordinate`,
  `SimpleSnapConstrain`, `EntityDistance`, `operation_registry`,
  `register_operation`, `register_plugin`, and `EntityDispatch`.
- Error surface is `LCPython::runString` / `runFile` -> `std::string`
  (`lcpython.cpp:463-484`). Failures return `error_already_set::what()`;
  the facade never throws to the C++ caller.
- No JSON agent layer, no MCP server, no schema/discovery package, no
  `.pyi` / `py.typed` anywhere in `lcadpythonscript`, `lcUIPy`, `lcUI`.
- `lcUIPy` ships `Operations` / `CreateOperations` plus proof ops and
  plugins (`point_operations.py`, `remove_operation.py`,
  `plugins/rectangle`, `plugins/gear`). They use `@lc.register_operation`,
  object-shape event dispatch, and `lcgui.currentMainWindow()`.
- Tests: `unittest/python/*` (`pythonbindings_test`, `parity_test`,
  `persistence_test`, `demoscript_test`, `python_runtime_test`).
  `lcunittest` now boots the **same isolated provider runtime** as the
  application (`unittest/main.cpp:100-112`).
- Build: `lcadpythonscript/CMakeLists.txt` (Python 3.9+, pybind11 v3 via
  `PYBIND11_FINDPYTHON`, generated `python_runtime_config.h`). Target
  name is `lcpythonscript`. Keep it `SHARED`.

Key invariant to preserve: **kernel entities are immutable**
(`shared_ptr<const T>` holder policy, `classh`). Mutation goes through
`lc.operation.*` builders/transactions. `CADEntityBuilder.setID` exists
and is the supported way to preserve an entity id across reconstruction
(`py_lc_builder.cpp:98`; rectangle plugin uses `CustomEntityBuilder.setID`).

## 1a. Critical architectural constraints (re-verified)

These reshape the design. Implementers should treat them as gates.

1. **`lc` is an embedded C++ module, not a standalone package.**
   `PYBIND11_EMBEDDED_MODULE(lc, m)` registers via `PyImport_AppendInittab`
   before interpreter init. A second process `python -c "import lc"` on
   the system interpreter will fail. Agent/MCP code that needs `lc` must
   run **inside** the interpreter that `lcpython` boots.
   `lcpythonscript` must stay a shared library (comment at
   `lcpython.cpp:60-61`, pybind11 #4619). Exactly one loaded image may
   define `lc`. A dedicated MCP host links `lcpythonscript` as that
   shared lib.

2. **Application and `lcunittest` interpreters are isolated.**
   `PythonInit::configureForApplication()` selects
   `PyConfig_InitIsolatedConfig` (`lcpython.cpp:255-273`):
   `use_environment = 0`, `site_import = 0`, explicit module search
   paths, no `PYTHONPATH` / `PYTHONHOME`. The staged stdlib install
   **excludes** `site-packages` and `dist-packages`
   (`lcadpythonscript/CMakeLists.txt:288-294`).
   `python_runtime_test.cpp` asserts `sys.flags.isolated == 1` and that
   poisoned `PYTHONPATH` never appears on `sys.path`.
   Consequence: putting `lcagent` on disk is not enough. The host must
   **insert the package parent onto `sys.path` after init**, the same
   way `LuaInterface` does for `lcUIPy` (`luainterface.cpp:158-165`).
   Third-party wheels installed into the host Python are invisible to
   this interpreter. `json` and `asyncio` are stdlib and *are* available
   (`python_runtime_test.cpp` already round-trips `json.dumps`).

3. **`lcUIPy` is an installed data package.** CMake copies it beside the
   runtime (`lcUIPy/CMakeLists.txt`). Discovery of GUI operations is
   `lc.operation_registry` (`py_lc.cpp:142-172`). The headless CLI does
   **not** load `lcUIPy`: `luacmdinterface/main.cpp:240-241` states that
   plugin and operation discovery are initialized by `LuaInterface`.
   A fresh CLI/test namespace therefore has an **empty**
   `operation_registry` unless the host imports those modules.

4. **Persistence is gated on `WITH_PERSISTENCE` (default ON).**
   `lc.persistence` is compiled under `#if USE_PERSISTENCE`
   (`lcpython.cpp:85-122`). Runtime check: `hasattr(lc, "persistence")`.
   `File.open(document, path, library)` **appends** into the target
   document through an `operation::Builder` (`persistence/file.cpp:84-86`).
   `File.save(document, path, type)` writes DXF/DWG. Agent `load_document`
   must open into a fresh `DocumentImpl`, matching
   `unittest/python/persistence_test.cpp:101-112`.

5. **Python scripting is gated on `WITH_PYTHONSCRIPT` (default ON).**
   `LC_WITH_PYTHONSCRIPT` is a PUBLIC define of `lcpythonscript`
   (`lcadpythonscript/CMakeLists.txt:229-231`). `.py` dispatch exists in
   `luacmdinterface/main.cpp:235-254`.

6. **`luacmdinterface` is a renderer CLI, not a headless CAD host.**
   It requires GLFW, GLEW, and OpenGL, creates a window, and writes an
   image (`luacmdinterface/CMakeLists.txt:13-21`, `main.cpp:150-186`,
   `263-281`). Its stdout is also used for `--help`. MCP stdio requires
   stdout to carry **only** JSON-RPC messages. The true headless kernel
   boot already exists in tests: `demoscript_test.cpp` constructs
   `StorageManagerImpl` + `DocumentImpl`, then
   `LCPython` / `makeNamespace` / `setDocument` / `runString` with no GL.

7. **`lcgui` is a second embedded module**, defined in
   `lcUI/python/pyguibridge.cpp:87`, present only when `lcUI` is built
   (`WITH_QT_UI`). `create_operations.py` guards `import lcgui`.
   Interactive `CreateOperations` cannot run without a live MainWindow.
   Headless `lc.event.register` and `lc.register_plugin` are silent
   no-ops when lcUI has not installed the hook slots
   (`py_lc_event.cpp:33-36`, `py_lc.cpp:180-186`).

8. **GIL policy: permanent release + scoped acquire**
   (`lcpython.h:15-20`, `lcpython.cpp:368-371`). After init the main
   thread does **not** hold the GIL. Every C++ -> Python entry uses
   `gil_scoped_acquire`. `PyNamespace` RAII-acquires around dict
   lifetime. Python code running inside the interpreter already holds
   the GIL; a Python `GILGuard` is the wrong layer.

9. **Undo is opt-in.** `UndoManager` / `UndoManagerImpl` are bound
   (`py_lc_storage.cpp:170-185`), but `Document.commitProcessEvent` is
   **not** bound. Connecting undo is a C++ host job
   (`parity_test.cpp:229-233`). `pythonbindings_test` `UndoManagerBasics`
   constructs a manager without attaching it to a document. A headless
   agent host that wants undo-able mutations must create
   `UndoManagerImpl` and connect `commitProcessEvent` itself, then
   inject the manager into the namespace.

10. **Python `Document` bindings omit several C++ methods.**
    `lc::storage::Document` has `entityByID` and `blockByName`
    (`document.h:219,244`). The Python `Document` / `DocumentImpl`
    bindings expose neither (`py_lc_storage.cpp:130-164`). Lookup today
    is `document.entityContainer().entityByID(id)` or
    `document.storage` via the container. `blocks()` is bound and can
    substitute for `blockByName`. WP0 may add the two missing Document
    methods as additive bridge bindings; the agent layer must work
    without them.

11. **Entity coverage is incomplete relative to the kernel.**
    Bound entities: Arc, Circle, Point, Ellipse, Line, LWPolyline,
    Spline, Text, MText, Image, Insert, CustomEntity,
    ScriptCustomEntity, DimAligned, DimAngular, DimDiametric,
    DimLinear, DimOrdinate, DimRadial (`py_lc_entity.h:12-16`).
    Bound builders that can reconstruct: Line, Arc, Circle, Ellipse,
    Point, Spline, LWPolyline, Text, MText, Insert,
    CustomEntity, and the six dimension builders
    (`py_lc_builder.cpp`). **Image has no builder. Hatch is unbound
    in Python entirely.** DXF open can still place Image entities in a
    document; serialization must handle that as a read-only projection.

12. **Registered Python operations are interactive GUI tools.**
    `PYPOINT`, `PYREMOVE`, `PYRECTANGLE`, `PYGEAR` all reach the
    MainWindow through `lcgui`. `PYREMOVE` no-ops when the window is
    missing. Headless agents create geometry through builders and
    `EntityBuilder`, not by "running" those operations.

## 2. Design principles

- **Additive.** New code is a pure-Python data package, a small
  dedicated host binary, and optional additive C++ bridge helpers
  (`runStringEx`, maybe `Document.entityByID`). No kernel entity
  semantic change.
- **Parity-safe.** Agent projections read the existing `lc.*` surface
  and reconstruct through the existing builders. Lua behavior stays
  untouched.
- **Isolated-runtime honest.** `lcagent` uses the stdlib only. No pip
  step, no vendored native wheels, no reliance on `PYTHONPATH`.
- **GIL discipline.** C++ host entries acquire the GIL. Python handlers
  run on one interpreter thread. Document mutation is serialized.
- **Headless-first.** The MCP host runs without Qt and without OpenGL.
  `lcgui` stays optional. Tests boot the same kernel path as
  `demoscript_test.cpp`, under the isolated runtime that `lcunittest`
  already uses.
- **Immutability + transactions.** Agent mutations go through
  `EntityBuilder` / `operation.Builder` so undo and entity ids stay
  consistent.
- **Least privilege tools.** MCP tools are a closed verb set. The
  server never evaluates client-supplied Python source.
- **Stdout is sacred.** MCP JSON-RPC owns stdout. Diagnostics go to
  stderr.

## 3. Target architecture

```
  MCP client (Claude Desktop, etc.)
           |  JSON-RPC, newline-delimited, stdio
           v
  lcagentd   (NEW headless host; no Qt, no GLFW)
    configureForApplication()
    DocumentImpl + UndoManagerImpl (C++ connect commitProcessEvent)
    LCPython.makeNamespace(); setDocument()
    sys.path insert: lcagent parent   [isolated interpreter]
    optional: inject undo_manager, path roots
           |
           v
  embedded interpreter
    lc          existing kernel bindings
    lcagent     NEW stdlib-only data package
      errors.py       LcError model
      serialize.py    entity/document <-> JSON
      document.py     DocumentView, snapshot, restore
      registry.py     live lc.* + operation_registry
      schema.py       JSON Schema + manifest()
      runtime.py      host facade (no GIL RAII in Python)
      mcp_stdio.py    stdlib JSON-RPC MCP server
      tools.py        closed tool handlers
```

**Hosting modes**

- **A. Headless daemon (v1, primary):** `lcagentd` boots `lcpython`,
  injects `lcagent`, owns one document, speaks MCP on stdio. This is
  what `unittest/python` agent tests launch or emulate.
- **B. External client:** an MCP client starts `lcagentd` as a
  subprocess. The client never imports `lc`.
- **C. In-process test harness:** gtests construct the same document +
  namespace as `demoscript_test.cpp`, insert `lcagent` on `sys.path`,
  and call the Python package without spawning MCP. Used for
  serialize/schema/error contracts.
- **Deferred:** embedding the same server inside GUI `librecad`. That
  needs a non-stdio transport or a sidecar process so Qt stdout/stderr
  and the MCP stream stay separate. Out of v1.

Because the interpreter is isolated, `lcagent` ships like `lcUIPy`:
build-tree copy beside the executable, Unix install under
`${CMAKE_INSTALL_DATADIR}/librecad/lcagent`, MSVC install beside the
prefix. Path resolution mirrors `resolvePythonPackageRoot()`
(`pypluginloader.cpp:28-45`) with `lcagent` in place of `lcUIPy`.
`hasInstalledPythonPackage()` today only looks for `lcUIPy`
(`lcpython.cpp:177-189`); the MCP host must locate `lcagent`
independently and must not require a staged runtime check that is
keyed only on `lcUIPy`.

**MCP mapping (stdio, spec 2026-07-28)**

Protocol primitives stay tools / resources / prompts. v1 implements
the stdio binding only. Each request carries the spec `_meta` fields.
`tools/list` order is deterministic. Tools declare `inputSchema` and,
where useful, `outputSchema`. Read-only tools set
`annotations.readOnlyHint`. Failures return `isError: true` plus the
structured `LcError` payload; the server stays up.

v1 tools (headless-safe):

| Tool | Role | Notes |
|------|------|--------|
| `manifest` | discovery | gate-aware; also exposed as resource |
| `query_entities` | list/filter | layer, type, id, bounding box |
| `get_entity` | one entity JSON | `entityContainer().entityByID` |
| `create_entity` | builder + `EntityBuilder` | closed type set, see WP2 |
| `modify_entities` | Move/Copy/Rotate/Scale/Remove | existing `lc.operation.*` |
| `snapshot` / `restore` | checkpoints | restore is one undoable transaction |
| `undo` / `redo` | `UndoManager` | host-injected manager |
| `load_document` / `save_document` | persistence | gated; path sandbox |
| `list_operations` | read `operation_registry` | informational; empty unless host loaded GUI ops |

Resources:

- `lcagent://schema` — `manifest()`
- `lcagent://document/current` — snapshot of the owned document
- `lcagent://entity/<id>` — one serialized entity

The process owns **one** current document. Multi-document URIs wait
until a host actually holds a `DocumentList`.

Prompts: canned **headless scripts** that emit builder calls
(gear outline as Lines, rectangle as four Lines). They do not invoke
`PYGEAR` / `PYRECTANGLE`.

Interactive GUI operations stay listed only when the registry is
populated, and `run_operation` is **not** a v1 tool. A later GUI host
may add it behind `LcGuiNotAvailable`.

## 4. Resolved design decisions

These close the v2 open questions with evidence from this tree.

1. **MCP host = new `lcagentd` binary**, patterned on the test/kernel
   boot, not on `luacmdinterface`. The CLI remains the GL render tool.
2. **Stdlib-only MCP stdio implementation** in `lcagent/mcp_stdio.py`.
   Official `mcp` SDK depends on packages (including native extensions
   such as pydantic-core) that the isolated runtime cannot import.
   Vendoring that graph into a data package is out of proportion to
   v1. A later optional adapter can wrap the same tool handlers if the
   project ever stages a curated site-packages tree.
3. **`restore` is undo-able.** One `operation.Builder` transaction
   removes current content and inserts snapshot content. Requires the
   host-wired `UndoManagerImpl`. Hard document replacement is out of
   scope (no kernel reset API in the agent layer).
4. **v1 entity create/round-trip set:** Line, Circle, Arc, Point,
   Ellipse, LWPolyline, Spline, Text, MText, DimAligned, DimAngular,
   DimDiametric, DimLinear, DimOrdinate, DimRadial, Insert.
   CustomEntity serializes `CustomEntityStorage` plugin name / entity
   name / params and reconstructs only when the matching plugin
   callback is registered in-process. Image is serialize-only. Hatch
   is reported unsupported until bound. Spline reconstruction must
   succeed even when a spec omits `flags`.
5. **Asyncio is not a v1 requirement.** MCP stdio is request/response.
   Sequential handling on the interpreter thread matches the GIL
   policy and document ownership. `asyncio` may be added later for
   cancellation of long persistence calls; it is not on the critical
   path.
6. **ID policy:** in-process snapshot/restore preserves ids via
   `setID`. Creating a new entity without `id` allocates a fresh id.
   DXF load/save does not promise kernel id stability; tests for DXF
   compare geometry, type, and layer, and compare ids only on the
   in-process JSON path.
7. **Path policy (recommended default):** `lcagentd` takes
   `--root <dir>` (repeatable). Load/save paths must resolve inside a
   root. Symlinks and hard-linked files inside the root are denied so a
   save cannot follow a dangling link or overwrite an inode outside the
   root. Tests pass the temp directory. Unrestricted filesystem access
   is a non-default explicit flag, off in the documented client config.

## 5. Work packages (ordered)

Each WP lists **gate** (build option) and **exit** (proof). Agent
tools check availability at runtime (`hasattr(lc, "persistence")`,
`lcgui` import, undo manager present) instead of assuming defaults.

### WP0 — Host, injection, contracts  (est. 4-5 days)

- Add `lcagent/` as a stdlib-only data tree. CMake: copy into the
  runtime dir at build (mirror `lcuipy_build_tree`), install like
  `lcUIPy`, guard on `WITH_PYTHONSCRIPT`. Exclude `__pycache__`.
- Add `lcagentd` executable: no Qt, no GLFW, no OpenGL. Links
  `lckernel`, `lcpythonscript`, and `persistence` when enabled.
  Startup order:
  1. `PythonInit::configureForApplication(appDir)`
  2. create `StorageManagerImpl` + `DocumentImpl`
  3. create `UndoManagerImpl`, connect `commitProcessEvent`
  4. `LCPython` + `makeNamespace` + `setDocument`
  5. `PyNamespace::set` for `undo_manager` and sandbox roots
  6. resolve `lcagent` root, `sys.path.insert(0, parent)`
  7. `import lcagent` and enter `mcp_stdio.serve()`
  Keep `LCPython::setDocument` injecting only `document` (Lua parity).
  Extra names are host-level `PyNamespace::set` calls.
- Isolated-runtime injection test: with poisoned `PYTHONPATH`,
  `import lcagent` succeeds only after the host insert.
- Freeze contracts first, with fixture JSON:
  - error object `{code, type, message, data}`
  - `manifest()` document
  - entity JSON for `Line`, `Circle`, and rectangle
    `CustomEntityStorage`
- Headless smoke: `unittest/python/agent_smoke_test.cpp` boots like
  `demoscript_test.cpp`, injects `lcagent`, builds a `Line`, round-trips
  `serialize.to_json` / `from_json`.
- Optional additive bindings: `Document.entityByID`,
  `Document.blockByName`. If added, keep Lua parity in mind; Python
  currently already lags those two methods.
- **Gate:** `WITH_PYTHONSCRIPT=ON`.
- **Exit:** `lcagent` imports in the isolated runtime; frozen contracts
  validate; `lcagentd --help` writes help to stderr or a non-MCP mode
  and never mixes help text into a live stdio session.

### WP1 — Structured errors  (est. 2-3 days)

- `lcagent/errors.py`: `LcError` with `.code`, `.type`, `.message`,
  `.data`. Subclasses: `LcSerializationError`, `LcOperationError`,
  `LcNotFoundError`, `LcGuiNotAvailable`, `LcPersistenceNotAvailable`,
  `LcPathDenied`, `LcUnsupportedEntity`.
- Additive C++ helper `LCPython::runStringEx(code, ns)` returning
  `{ok, error_type, message, traceback}` captured from
  `error_already_set` (`type()`, `value()`, traceback). Keep
  `runString` unchanged for Lua-parity callers and existing tests.
- Agent handlers catch `LcError` and Python exceptions and convert
  them to the frozen error object. Traceback, when present, lives
  under `data.traceback` and is omitted from the short `message`.
- MCP tool failures use `isError: true` and embed the same object.
- **Gate:** `WITH_PYTHONSCRIPT=ON`.
- **Exit:** tests assert distinct codes for persistence-off,
  GUI-absent, missing entity, path denial, and a Python
  `ZeroDivisionError` wrapped from `runStringEx`. Existing
  `DivideByZeroReturnsTraceback` stays green.

### WP2 — JSON serialization  (est. 7-9 days)  *the core*

- `lcagent/serialize.py`:
  - Type registry for every **bound** entity class.
  - Coordinates as `{x, y, z}` via `lc.geo.Coordinate`.
  - Layer / block / line-pattern references **by name**, resolved
    through `document.layerByName` / `document.blocks()` /
    `document.linePatternByName`.
  - Geometry readers use the live bindings: Line `start`/`end`
    (via `geo.Vector` MI), Circle/Arc/Ellipse accessors, Point as
    Coordinate MI, Spline `controlPoints`/`knotPoints`/`fitPoints`/
    `degree`/`flags`, LWPolyline `vertex()`, Text/MText `TextBase`
    fields, dimension definition points, Insert `position` +
    `displayBlock`.
  - Reconstruct through `lc.builder.*Builder`, then
    `lc.operation.EntityBuilder.new(document)` + `execute()`.
    `from_json` never inserts via `document.insertEntity`.
  - If the spec includes `id`, call `builder.setID(id)` before
    `build()`.
  - CustomEntity: persist storage plugin/entity/params and child
    block entities. Reconstructing script callbacks is a plugin
    concern; without a registered plugin the entity remains a
    storage-backed Insert and `manifest` says so.
  - Image: emit a read-only record (`type: "Image"`, name, size,
    insert point). `from_json` raises `LcUnsupportedEntity`.
  - Hatch / unknown: snapshot as a read-only unsupported record.
    `from_json` still raises `LcUnsupportedEntity`. Restore keeps an
    existing unsupported entity only when the live id and type match, and
    refuses a snapshot that would require recreating one.
- `lcagent/document.py`:
  - `DocumentView(doc)`: `list_entities()` via
    `entityContainer().asVector()`, `get_by_id` via
    `entityContainer().entityByID` (or `Document.entityByID` if WP0
    added it), plus layers/blocks/line patterns.
  - `snapshot(doc) -> dict` includes layers, blocks, line patterns,
    and entities (with ids).
  - `restore(snapshot, doc)` is one Builder transaction: remove
    current entities, add missing meta types, append snapshot
    entities with preserved ids. Never mutate entities in place.
    Classify the snapshot before creating layers, patterns, or
    blocks so a refused restore leaves the document unchanged.
- Layers must exist before entities reference them
  (`luacmdinterface/test.py` already documents this). Restore adds
  layers first.
- **Gate:** `WITH_PYTHONSCRIPT=ON`. Persistence is not required for
  JSON round-trip.
- **Exit:** in-process `doc -> json -> doc` for Line, Arc, Circle,
  Point, Ellipse, LWPolyline, Spline, Text, and rectangle custom
  storage preserves geometry within 1e-9 and ids when `setID` is
  used. Layer names survive. Image serialization does not throw.
  `boundingBox()` matches after restore.

### WP3 — API discovery / introspection  (est. 2-3 days)

- `lcagent/registry.py`:
  - Kernel surface: `dir()` + `__doc__` on `lc` and each submodule.
  - Operations: read `lc.operation_registry`. Record that a headless
    host starts empty. Optional host flag `--load-lc-uipy` may import
    the data package for listing only.
  - Builders: enumerate `lc.builder` classes that expose `build`.
- `lcagent/schema.py`:
  - JSON Schema (draft 2020-12, matching current MCP tool schemas)
    for each v1-creatable entity type and for each tool
    `inputSchema`.
  - `manifest() -> dict` covering protocol version, gates
    (`python`, `persistence`, `gui`, `undo`), entity support
    (`create` / `read` / `unsupported`), tools, and resources.
- Validation in tests uses structural asserts and the frozen
  fixtures. Do not add a `jsonschema` dependency to the isolated
  runtime.
- **Exit:** `manifest()` is valid JSON, lists every bound entity
  class, marks persistence/GUI/undo from the live process, and
  matches the tool list `lcagentd` advertises.

### WP4 — Concurrency and GIL ownership  (est. 2-3 days)

Replaces v2's asyncio worker-thread design.

- Document the rule in `lcagent/README.md` and a short comment on
  `lcagentd`: one process, one interpreter, one current document, one
  in-flight mutating tool.
- C++ `lcagentd` holds `gil_scoped_acquire` around Python handler
  entry. The MCP read loop may sit in C++ or Python; if it sits in
  Python, the acquire covers `serve()`.
- Mutating tools take a process-level lock. Read-only tools
  (`manifest`, `query_entities`, `get_entity`, `snapshot`) may run
  under the same lock in v1 for simplicity.
- Do **not** `run_in_executor` kernel work onto extra Python threads.
  Extra threads would need their own GIL acquire and would race the
  document.
- Regression: two overlapping client requests (test harness writes
  two JSON-RPC calls without waiting) complete sequentially; entity
  counts stay consistent; no deadlock with the permanent-release
  policy.
- Keep the existing point-operation double-registration test in the
  UI suite untouched; this WP does not load GUI ops by default.
- **Exit:** concurrency test green; `pythonbindings_test` still green;
  ASan/UBSan not required for this WP but the host must not leak
  `py::object` off the GIL.

### WP5 — MCP stdio server + safety  (est. 5-7 days)

- `lcagent/mcp_stdio.py`: stdlib JSON-RPC. Methods at minimum:
  `initialize`, `notifications/initialized`, `tools/list`,
  `tools/call`, `resources/list`, `resources/read`, `prompts/list`,
  `prompts/get`, `ping`. Ignore unknown notifications. Reject
  non-JSON lines with a JSON-RPC parse error. Never write logs to
  stdout.
- `lcagent/tools.py`: closed handlers listed in section 3. Each
  mutating handler is one undoable operation where the kernel allows
  it (`EntityBuilder.execute`, `Move`/`Remove` through
  `EntityBuilder.appendOperation`).
- Path sandbox on load/save using the host roots from WP0.
- `create_entity` accepts only the v1 creatable type set; unknown
  types return `LcUnsupportedEntity`.
- Persistence tools check `hasattr(lc, "persistence")` and raise
  `LcPersistenceNotAvailable` when the submodule is absent.
- Client attach recipe: MCP client command is `lcagentd` with
  `--root` pointing at the drawings directory. Document that
  `luacmdinterface` is the wrong binary for this.
- **Gate:** `WITH_PYTHONSCRIPT=ON`; load/save also need
  `WITH_PERSISTENCE=ON`.
- **Exit:** a stdio session initializes, lists tools, creates a Line,
  snapshots, restores, and (persistence ON) saves a DXF that a fresh
  `lcagentd` reloads with matching Line/Circle/Arc counts. Persistence
  OFF returns `LcPersistenceNotAvailable`. A path outside `--root`
  returns `LcPathDenied`. stdout of the session is only JSON-RPC.

### WP6 — Type stubs, docs, CI  (est. 3-4 days)

- Author `lc.pyi` plus per-submodule stubs from the live bindings
  (build-time dump via a tiny embedded host, or hand-maintained
  stubs checked against `dir(lc.entity)` etc.). Ship `py.typed`.
  README states that stubs help editors; they do not make `import lc`
  work on a stock interpreter.
- `lcagent/README.md`: isolated-runtime caveat, `lcagentd` launch,
  MCP client config, snapshot/restore loop, gating switches, path
  roots, stdout rule.
- CI: extend the existing Python test jobs
  (`.github/workflows/python-binding-macos.yml` already builds and
  runs `lcunittest`; Linux/Windows Python provider jobs already
  exist) so agent gtests run wherever `lcunittest` runs. Add a
  `lcagentd` stdio smoke. Add a `WITH_PERSISTENCE=OFF` configure of
  `lcunittest` + agent gate tests on at least one Linux job.
- **Exit:** stub smoke checks names against `manifest()`; README
  commands match the built `lcagentd`; CI runs agent tests on the
  Python binding platforms already in use.

### WP7 — Optional follow-ups (not v1 gates)

- `asyncio` cancellation for long `File.open` / `File.save`.
- GUI sidecar or in-process MCP on `librecad`.
- Bind `Hatch` and an `ImageBuilder` if agents must round-trip those
  types.
- `run_operation` on a GUI host.
- Official MCP SDK adapter, only after a staged third-party import
  path exists for the isolated runtime.
- Streamable HTTP transport.

## 6. Testing strategy

- **Contract fixtures (no C++):** JSON files for errors, manifest,
  and entity specs. Fast checks of shape and required keys.
- **Embedded integration (`unittest/python/`):**
  `agent_smoke_test.cpp`, `agent_roundtrip_test.cpp`,
  `agent_concurrency_test.cpp`, `agent_mcp_stdio_test.cpp`. Mirror
  `pythonbindings_test.cpp` fixture style and `demoscript_test.cpp`
  document boot. All of these run after `unittest/main.cpp` has
  already selected the isolated runtime, so each test (or a shared
  helper) must insert the build-tree `lcagent` parent onto
  `sys.path`.
- **MCP process test:** spawn `lcagentd`, speak stdio, assert stdout
  contains only JSON-RPC lines. Reuse the DXF count assertions from
  `persistence_test.cpp` when persistence is ON.
- **Gate tests:** persistence-off, GUI-absent, path denial,
  unsupported Image `from_json`, empty headless `operation_registry`.
- **Round-trip gate:** every v1 creatable type; `boundingBox()`
  within tolerance; in-process ids preserved when requested.
- **Parity gate:** existing Lua/Python binding tests stay green.
  Agent work does not edit Lua bridges.

## 7. Risks & mitigations

| Risk | Mitigation |
|------|------------|
| Treating `lc` as a pip package | Embedded-only; `lcagentd` boots `lcpython`; docs and stubs state the caveat |
| Isolated runtime cannot see `lcagent` or site-packages | Host `sys.path` insert after init; stdlib-only package; poison-path test |
| Using `luacmdinterface` as MCP host | New `lcagentd` with no GL; CLI stays the render tool |
| MCP logs corrupt stdout | stderr-only logging; process test scans stdout |
| Vendoring the MCP SDK into an isolated interpreter | Stdlib JSON-RPC server; SDK deferred |
| GIL deadlock from worker threads | Single interpreter thread; serialize mutating tools |
| Undo tools no-op because manager is unattached | `lcagentd` connects `UndoManagerImpl` in C++ |
| `File.open` appends into a live document | `load_document` always targets a fresh document |
| Serializer drift | Read live `lc.*` accessors; round-trip tests per type |
| Breaking immutable entities | Reconstruct via builders + `setID`; insert via `EntityBuilder` |
| Calling GUI ops headless | v1 tool set excludes `run_operation`; GUI ops return `LcGuiNotAvailable` if added later |
| Path escape via load/save | Default `--root` sandbox; deny in-root symlinks and hard links |
| Duplicate `lc` module registration | `lcpythonscript` stays SHARED; `lcagentd` links that target once |
| Custom entity callbacks missing headless | Serialize storage; reconstruct callbacks only with a registered plugin |
| Hatch/Image gaps | Manifest marks support; Image and Hatch snapshot read-only; reconstruct stays unsupported |

## 8. Effort & sequencing

| Phase | WPs | Effort | Deliverable |
|-------|-----|--------|-------------|
| P1 | WP0, WP1 | ~1.5 wk | `lcagentd` skeleton, isolated injection, frozen contracts, structured errors |
| P2 | WP2, WP3 | ~2 wk | JSON round-trip for the v1 entity set + gate-aware manifest |
| P3 | WP4, WP5 | ~1.5-2 wk | Single-owner host + stdio MCP + path sandbox |
| P4 | WP6 | ~1 wk | Stubs, README, CI agent lane |

**Total: ~6-7.5 weeks** for a mergeable, CI-tested headless MCP layer.
v2 estimated 5-6 weeks while assuming `luacmdinterface` hosting,
SDK vendoring, and an asyncio bridge. The host binary, isolated
injection, full builder-set serialization, undo wiring, and stdlib
MCP server replace those assumptions.

## 9. Definition of done

- [ ] `lcagent` imports inside the isolated embedded runtime after
      host path injection; poisoned `PYTHONPATH` does not affect it.
- [ ] `lcagent` installs as a data dir (Unix + MSVC) gated on
      `WITH_PYTHONSCRIPT`.
- [ ] `lcagentd` runs with no Qt and no OpenGL; MCP stdio stdout is
      JSON-RPC only.
- [ ] Every v1 creatable entity type round-trips JSON with geometry
      preserved; in-process ids preserved when `setID` is used.
- [ ] Image and Hatch snapshot read-only; `from_json(Image)` and
      reconstructing a missing Hatch report `LcUnsupportedEntity`.
- [ ] `manifest()` is valid, gate-aware, and matches `tools/list`.
- [ ] Mutating MCP calls are serialized; concurrency test is green.
- [ ] Snapshot/restore is undo-able through the host-wired
      `UndoManagerImpl`.
- [ ] Persistence ON: save/reload DXF matches entity counts.
      Persistence OFF: `LcPersistenceNotAvailable`.
- [ ] Load/save outside `--root` returns `LcPathDenied`.
      Symlink and hard-link paths inside `--root` are also denied.
- [ ] Headless `list_operations` does not crash on an empty registry.
- [ ] `lc.pyi` + `py.typed` shipped; README states the embedded-only
      caveat.
- [ ] CI runs agent tests on the existing Python binding platforms
      and a persistence-OFF gate job.
- [ ] Lua path untouched; existing Python binding and Lua parity
      tests still green.

## 10. Remaining product choices (non-blocking for WP0)

1. **Default `--root`:** require the flag, or default to the process
   cwd? Recommendation: require at least one `--root` in production
   client configs; tests pass an explicit temp root.
2. **`--load-lc-uipy`:** ship the flag in v1 for discovery, or wait?
   Recommendation: wait; empty registry is honest for a headless host.
3. **Bind `Document.entityByID` / `blockByName` in WP0?**
   Recommendation: yes, additive and useful, but DocumentView must
   not depend on the new bindings landing first.

## Changelog

- **v3 (2026-12-31 deep review):** re-verified every v2 citation
  against the current tree. Isolated CPython (`PyConfig` isolated,
  no `PYTHONPATH`, staged runtime without site-packages) is now a
  first-class constraint; `lcunittest` uses that runtime too.
  `luacmdinterface` is documented as a GLFW/OpenGL render CLI and is
  no longer the MCP host; v1 host is new `lcagentd`. Headless
  `operation_registry` starts empty because only `LuaInterface` loads
  `lcUIPy`. Undo requires a C++ `commitProcessEvent` connection.
  Python `Document` lacks `entityByID` / `blockByName`. Image has no
  builder; Hatch is unbound. `File.open` appends. v1 MCP is a
  stdlib stdio server (spec 2026-07-28), not a vendored SDK and not
  an asyncio worker pool. Closed v2 open questions. Effort revised
  to ~6-7.5 weeks.
- **v2:** corrected the fundamental architecture — `lc` is an
  embedded pybind11 module, so `lcagent` is an injected data package;
  added `lc.operation_registry` as the discovery source; added
  `WITH_PYTHONSCRIPT` / `WITH_PERSISTENCE` gating.
- **v1:** initial 7-WP plan (assumed a standalone `lcagent` package).
