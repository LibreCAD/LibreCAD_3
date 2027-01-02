# Plan: LibreCAD_3 Python API MCP / Agent Layer

Status: v1 shipped on `origin/master` (`a7ff1de2`, PR 466; docs in
PR 467). Follow-up F1–F3 closed on 2027-01-01 against the v4 deep
review. This document replaces the v3 implementation plan.

## 0. Goal & scope

Give an external MCP client and an LLM agent a headless, safe way to
drive LibreCAD_3:

1. Structured JSON entity/document serialization (entities <-> JSON)
2. Structured error reporting
3. API discovery / introspection (entities, builders, tools, gates)
4. A process/stdio MCP host whose stdout carries only MCP messages
5. A single-owner concurrency model that respects the existing GIL policy
6. Type stubs (`.pyi`) + `py.typed` for authoring against `lc`

Safety here means: no arbitrary Python `eval` from MCP, path-sandboxed
load/save, structured errors, and tools that report missing compile-time
or host features instead of throwing raw tracebacks.

v1 is in the tree: `lcagent/`, `lcagentd/`, additive bindings, stubs,
and `unittest/python/agent_*`. F1–F3 follow-up work from section 11
is closed. Residual limitations remain in section 11.3. Optional WP7
items stay out of scope.

Out of scope for v1: replacing Lua, changing kernel entity semantics,
new CAD features, packaging an MCP *client*, embedding MCP inside the
Qt GUI, Streamable HTTP / OAuth transports, and binding currently
unbound kernel types (`Hatch`).

## 1. Grounding — current tree (verified 2027-01-01)

- Kernel bindings live in the **`lcpythonscript` shared library**,
  embedded module `lc`, wired in `lcadpythonscript/lcpython.cpp`
  (`PYBIND11_EMBEDDED_MODULE(lc, m)` at line 70). Submodules: `geo`,
  `meta`, `entity`, `builder`, `storage`, `operation`, `maths`,
  `event`, and `persistence` when `USE_PERSISTENCE` is 1.
- Top-level `lc` also exposes `Visitable`, `Color`, `EntityCoordinate`,
  `operation_registry`, `register_operation`, `register_plugin`, and
  `EntityDispatch`.
- Error surface: `LCPython::runString` / `runFile` still return
  `std::string` (`lcpython.cpp:453-464`, `489-496`). Additive
  `LCPython::runStringEx` returns `{ok, error_type, message, traceback}`
  (`lcpython.h:41-48,169`; `lcpython.cpp:466-487`).
- Agent layer: stdlib-only `lcagent/` data package and headless
  `lcagentd` host. CMake adds both under `WITH_PYTHONSCRIPT`
  (`CMakeLists.txt:424-431`).
- Tests: `unittest/python/agent_smoke_test.cpp`,
  `agent_error_test.cpp`, `agent_roundtrip_test.cpp`,
  `agent_concurrency_test.cpp`, `agent_mcp_stdio_test.cpp`.
  `lcunittest` still boots the isolated provider runtime
  (`unittest/main.cpp:100-112`).
- Stubs live in `lcadpythonscript/stubs/` (`lc.pyi`, per-submodule
  `.pyi`, `py.typed`) and install to
  `${CMAKE_INSTALL_DATADIR}/librecad/lc-stubs`
  (`lcadpythonscript/CMakeLists.txt:384-388`).
- `doxygen/MCP.md` describes the shipped `lcagentd` host, protocol
  `2025-11-25`, closed tool set, and path/persistence/GUI gates.

Key invariant preserved: **kernel entities are immutable**
(`shared_ptr<const T>` holder policy, `classh`). Mutation goes through
`lc.operation.*` builders/transactions. `CADEntityBuilder.setID`
(`py_lc_builder.cpp:100`) preserves an entity id across reconstruction.

Local evidence on 2027-01-01 after the F1–F3 follow-up:

- `build-qt/bin/lcunittest --gtest_filter='Agent*'` — 30/30 passed
- `build-agent-no-persistence/bin/lcunittest --gtest_filter='Agent*'` — 30/30 passed
- Qt tree `PythonFixture.*:PythonRuntime.*:ParityTest.*` — 31/31 passed
- `lcagentd --help` writes usage to stderr; stdout is empty

## 1a. Critical architectural constraints (still hold)

1. **`lc` is an embedded C++ module, not a standalone package.**
   `PYBIND11_EMBEDDED_MODULE(lc, m)` registers via `PyImport_AppendInittab`
   before interpreter init. Agent/MCP code that needs `lc` runs
   **inside** the interpreter that `lcpython` boots.
   `lcpythonscript` stays a shared library
   (`lcadpythonscript/CMakeLists.txt:257-261`, pybind11 #4619).
   `lcagentd` links that shared lib once.

2. **Application and `lcunittest` interpreters are isolated.**
   `PythonInit` uses `PyConfig_InitIsolatedConfig`
   (`lcpython.cpp:253-271`): `use_environment = 0`, `site_import = 0`,
   explicit module search paths. The staged stdlib install excludes
   `site-packages` and `dist-packages`
   (`lcadpythonscript/CMakeLists.txt:354-368`).
   `lcagentd` and `AgentSession` insert the `lcagent` parent onto
   `sys.path` after init (`lcagentd/main.cpp:266-271`,
   `agent_test_support.h:82-93`). `json` is stdlib and is available.

3. **`lcUIPy` is an installed data package.** Discovery of GUI
   operations is `lc.operation_registry` (`py_lc.cpp:142-172`).
   The headless CLI does **not** load GUI operations:
   `luacmdinterface/main.cpp:229-230` states that plugin and
   operation discovery are initialized by `LuaInterface`.
   `lcUI/luainterface.cpp:155-159` calls `loadPythonOperations()`.
   `lcagentd` starts with an empty registry.

4. **Persistence is gated on `WITH_PERSISTENCE` (default ON).**
   Runtime check: `hasattr(lc, "persistence")`.
   `File.open` / `File.importFile` **append** into the target
   document through an `operation::Builder`
   (`persistence/file.cpp:252-260`, `421-422`).
   `load_document` opens into a fresh `DocumentImpl`
   (`lcagent/tools.py:190-201`).

5. **Python scripting is gated on `WITH_PYTHONSCRIPT` (default ON).**
   `LC_WITH_PYTHONSCRIPT` is a PUBLIC define of `lcpythonscript`
   (`lcadpythonscript/CMakeLists.txt:262-263`).

6. **`luacmdinterface` is a renderer CLI.** It requires GLFW
   (`luacmdinterface/CMakeLists.txt:13`) and writes an image.
   MCP stdio requires stdout to carry **only** JSON-RPC messages.
   `lcagentd` is the MCP host. It also `dup2`s fd 1 onto stderr
   and reopens the saved protocol fd as `sys.stdout`, because
   persistence and Boost.Log write diagnostics to process stdout
   (`lcagentd/main.cpp:156-173`, `210-214`, `274-276`).

7. **`lcgui` is a second embedded module**, defined in
   `lcUI/python/pyguibridge.cpp:84`, present only when `lcUI` is
   built (`WITH_QT_UI`). `lcagentd` does not link `lcui`.
   Headless `lc.event.register` and `lc.register_plugin` are
   silent no-ops when lcUI has not installed the hook slots
   (`py_lc_event.cpp:72-76`, `py_lc.cpp:180-182`).
   `gui_available()` uses `importlib.util.find_spec("lcgui")` and
   does not import `lcgui` (`lcagent/registry.py:81-86`).

8. **GIL policy: permanent release + scoped acquire**
   (`lcpython.h:16-20`, `lcpython.cpp:358-361`). After init the
   main thread does **not** hold the GIL. `runString` /
   `runStringEx` acquire around Python entry. `lcagentd` runs
   `mcp_stdio.serve()` through `runString`, so the MCP loop holds
   the GIL. Python handlers also take a process `RLock`.

9. **Undo is opt-in.** `lcagentd` creates `UndoManagerImpl(20)` and
   connects `commitProcessEvent`
   (`lcagentd/main.cpp:140-146`, `226-230`). `load_document`
   rebinds a fresh document and a new undo manager
   (`lcagentd/main.cpp:247-256`).

10. **Python `Document` now exposes `entityByID` and `blockByName`**
    on both `Document` and `DocumentImpl`
    (`py_lc_storage.cpp:138-139`, `159-160`). Kernel
    `DocumentImpl::entityByID` searches block containers, then
    model space (`storagemanagerimpl.cpp:53-61`).
    `entityContainer().entityByID` searches model space only.
    Agent lookup prefers `document.entityByID`
    (`lcagent/document.py:22-28`).

11. **Entity coverage is incomplete relative to the kernel.**
    Bound entities: Arc, Circle, Point, Ellipse, Line, LWPolyline,
    Spline, Text, MText, Image, Insert, CustomEntity,
    ScriptCustomEntity, DimAligned, DimAngular, DimDiametric,
    DimLinear, DimOrdinate, DimRadial (`py_lc_entity.h:13-16`).
    Bound builders that can reconstruct: Line, Arc, Circle,
    Ellipse, Point, Spline, LWPolyline, Text, MText, Insert,
    CustomEntity, and the six dimension builders
    (`py_lc_builder.cpp`). **Image has no builder. Hatch is
    unbound in Python entirely.** DXF open can still place Hatch
    and Image entities in a document. Unbound Hatch objects
    appear in Python as the nearest bound base, typically
    `CADEntity`.

12. **Registered Python operations are interactive GUI tools.**
    Headless agents create geometry through builders and
    `EntityBuilder`. `run_operation` is not a v1 tool.

## 2. Design principles

- **Additive.** `lcagent` is a pure-Python data package.
  `lcagentd` is a dedicated host. Bridge helpers added for v1:
  `runStringEx`, `Document.entityByID`, `Document.blockByName`,
  and the LWPolyline / MText accessors restore needs.
- **Parity-safe.** Agent projections read the live `lc.*` surface
  and reconstruct through existing builders. Lua behavior stays
  untouched.
- **Isolated-runtime honest.** `lcagent` uses the stdlib only.
- **GIL discipline.** C++ host entries acquire the GIL. Python
  handlers run on one interpreter thread. Document mutation is
  serialized.
- **Headless-first.** The MCP host runs without Qt and without
  OpenGL.
- **Immutability + transactions.** Agent mutations go through
  `EntityBuilder` / `operation.Builder`.
- **Least privilege tools.** MCP tools are a closed verb set.
  The server never evaluates client-supplied Python source.
- **Stdout is sacred.** MCP JSON-RPC owns the saved protocol
  stdout. Diagnostics go to stderr.

## 3. Shipped architecture

```
  MCP client
           |  JSON-RPC, newline-delimited, stdio
           v
  lcagentd   (headless host; no Qt, no GLFW)
    isolate protocol stdout
    configureForApplication()
    DocumentImpl + UndoManagerImpl (C++ connect commitProcessEvent)
    LCPython.makeNamespace(); setDocument()
    sys.path insert: lcagent parent
    inject undo_manager, sandbox roots, bind_document
           |
           v
  embedded interpreter
    lc          existing kernel bindings
    lcagent     stdlib-only data package
      errors.py       LcError model
      serialize.py    entity/document <-> JSON
      document.py     DocumentView, snapshot, restore
      registry.py     live lc.* + operation_registry
      schema.py       JSON Schema + manifest()
      runtime.py      host facade, path sandbox, lock
      mcp_stdio.py    stdlib JSON-RPC MCP server
      tools.py        closed tool handlers
```

**Hosting modes**

- **A. Headless daemon (v1):** `lcagentd` boots `lcpython`, injects
  `lcagent`, owns one document, speaks MCP on stdio.
- **B. External client:** an MCP client starts `lcagentd` as a
  subprocess. Documented config passes `--root`.
- **C. In-process test harness:** `AgentSession` constructs the same
  document + namespace, inserts `lcagent` on `sys.path`, and calls
  the Python package without spawning MCP.
- **Deferred:** embedding the same server inside GUI `librecad`.

`lcagent` ships like `lcUIPy`: build-tree copy beside the
executable (`lcagent/CMakeLists.txt:8-14`), install under
`${CMAKE_INSTALL_DATADIR}/librecad/lcagent` (`:15-18`).
`lcagentd` locates the package beside the binary or under
`../share/librecad/lcagent` (`lcagentd/main.cpp:104-120`).
`hasInstalledPythonPackage()` still looks only for `lcUIPy`
(`lcpython.cpp:176-189`); the MCP host locates `lcagent`
independently.

**MCP mapping (stdio, spec 2025-11-25)**

The shipped host advertises `PROTOCOL_VERSION = "2025-11-25"`
(`lcagent/schema.py:13`), the current stable MCP revision.
`initialize` echoes the client version only when it matches;
otherwise it returns `2025-11-25` (`lcagent/mcp_stdio.py:64-70`).
v3 of this plan named spec `2026-07-28`; that revision is not
what the host implements.

Implemented methods: `initialize`, `notifications/*`, `ping`,
`tools/list`, `tools/call`, `resources/list`, `resources/read`,
`prompts/list`, `prompts/get`. Unknown notifications are ignored.
Non-JSON lines return a JSON-RPC parse error. Batch requests are
rejected. Tool failures return `isError: true` plus the structured
`LcError` payload. Framing is newline-delimited JSON.

v1 tools:

| Tool | Role | Shipped behavior |
|------|------|------------------|
| `manifest` | discovery | gate-aware; also resource `lcagent://schema` |
| `query_entities` | list/filter | layer, type, id, bounding box; includes block children |
| `get_entity` | one entity JSON | `document.entityByID` (finds block children) |
| `create_entity` | builder + `EntityBuilder` | `CREATE_TYPES` only |
| `modify_entities` | Move/Copy/Rotate/Scale/Remove | existing `lc.operation.*` |
| `snapshot` / `restore` | checkpoints | restore is one undoable transaction |
| `undo` / `redo` | `UndoManager` | host-injected manager |
| `load_document` / `save_document` | persistence | gated; path sandbox first |
| `list_operations` | read `operation_registry` | empty on the headless host |

Resources:

- `lcagent://schema` — `manifest()`; listed and readable
- `lcagent://document/current` — snapshot; listed and readable
- `lcagent://entity/<id>` — listed as a template, listed as concrete
  current ids (including block children), and readable

The process owns **one** current document.

Prompts: `rectangle` and `gear_outline` emit builder instructions.
They do not invoke `PYGEAR` / `PYRECTANGLE`.

## 4. Resolved design decisions

1. **MCP host = `lcagentd`**, patterned on the test/kernel boot.
2. **Stdlib-only MCP stdio implementation** in `lcagent/mcp_stdio.py`.
3. **`restore` is undo-able.** One `operation.Builder` transaction
   named `"lcagent restore"`. Missing layers, patterns, and blocks
   are added. Existing layer, block, and line-pattern properties are
   replaced from the snapshot with `ReplaceLayer` / `ReplaceBlock` /
   `ReplaceLinePattern`. Extra live meta objects that the snapshot
   omits are left in place.
4. **v1 entity create/round-trip set:** Line, Circle, Arc, Point,
   Ellipse, LWPolyline, Spline, Text, MText, DimAligned, DimAngular,
   DimDiametric, DimLinear, DimOrdinate, DimRadial, Insert,
   CustomEntity. CustomEntity reconstructs as a storage-backed
   Insert when no plugin callback upgrades it. Image is
   serialize-only. Hatch snapshots as a read-only unsupported
   record. Spline reconstruction succeeds when a spec omits
   `flags`.
5. **Asyncio is not a v1 requirement.** MCP stdio is
   request/response on the interpreter thread.
6. **ID policy:** in-process snapshot/restore preserves ids via
   `setID`. DXF load/save does not promise kernel id stability.
7. **Path policy as shipped:** `--root` is repeatable. If omitted,
   the process cwd is the only root (`lcagentd/main.cpp:206-208`).
   In-root symlinks and hard-linked files are denied at check time
   (`lcagent/runtime.py:129-152`). `--unrestricted` disables the
   sandbox and stays off in the documented client config.

## 5. Work packages — v1 status

### WP0 — Host, injection, contracts  **shipped**

- `lcagent/` data tree, build-tree copy, install, `__pycache__`
  excluded.
- `lcagentd`: no Qt/GLFW/OpenGL; undo wired; `sys.path` insert;
  `--help` on stderr.
- Poisoned `PYTHONPATH` smoke (`AgentSmokeTest`).
- Frozen fixtures under `lcagent/fixtures/`.
- `Document.entityByID` / `blockByName` bound.

### WP1 — Structured errors  **shipped**

- `lcagent/errors.py` with the planned `Lc*` codes.
- `runStringEx` tested by `AgentErrorTest.RunStringExCapturesZeroDivision`.
- MCP tool failures use `isError: true`.

### WP2 — JSON serialization  **shipped**

- Live readers and builder reconstruction for the creatable set.
- LWPolyline bulge/closed/width/elevation/thickness/extrusion and
  Spline weights/tangents/normal round-trip.
- MText width, drawing direction, and line spacing bound and
  serialized.
- Hatch/unknown snapshot as read-only unsupported records.
- Restore classifies before creating meta; a refused restore leaves
  the document unchanged.
- Bound entity `metaInfo` color, line width, and line pattern
  round-trip through `CADEntity.metaInfo` and
  `CADEntityBuilder.setMetaInfo`.
- Restore replaces existing layer, block, and pattern properties.
- `_keep_unsupported` keeps a live unsupported entity only when the
  live id exists and the live type matches, with the Hatch/`CADEntity`
  alias.

### WP3 — API discovery / introspection  **shipped**

- `manifest()` reports gates, tools, resources, and entity support.
- `ScriptCustomEntity` create matches `create_entity` (`create: no`).
- `list_operations.gui` and `manifest().gates.gui` both use
  `find_spec("lcgui")` without importing `lcgui`.

### WP4 — Concurrency and GIL ownership  **shipped**

- One process, one interpreter, one document, process `RLock`.
- `AgentConcurrencyTest` overlaps two JSON-RPC `tools/call` requests
  on separate threads.

### WP5 — MCP stdio server + safety  **shipped**

- Stdlib JSON-RPC server, path sandbox, persistence gate, stdout
  isolation.
- `resources/list` advertises `lcagent://entity/<id>`.
- `save_document` rejects an unknown `type`.
- Persistence-ON stdio save reloads in a fresh `lcagentd` process
  and compares Line/Circle/Arc counts.
- The live stdio session is portable, including Windows
  CreateProcess + pipes.

### WP6 — Type stubs, docs, CI  **shipped**

- Stubs and `py.typed` install. `lcagent/README.md` states the
  embedded-only caveat and the launch recipe.
- Stub smoke checks stub names against `manifest()` and the live
  `lc.*` surface.
- `doxygen/MCP.md` describes the shipped host.
- Linux `BuildLinux` runs Agent suites and a persistence-OFF gate.
  macOS builds `lcagentd` and requires Agent suites plus
  `lcagentd --help`. Windows requires Agent suites, and the live
  stdio session now runs there.

### WP7 — Optional follow-ups (still not v1 gates)

- `asyncio` cancellation for long `File.importFile` / `File.save`.
- GUI sidecar or in-process MCP on `librecad`.
- Bind `Hatch` and an `ImageBuilder` if agents must round-trip
  those types.
- `run_operation` on a GUI host.
- Official MCP SDK adapter, only after a staged third-party import
  path exists.
- Streamable HTTP transport.

## 6. Testing strategy

Shipped:

- Contract fixtures for errors, manifest, Line, Circle, rectangle
  CustomEntity storage.
- Embedded Agent gtests listed in section 1.
- MCP process test on Unix: spawn `lcagentd`, speak stdio, assert
  JSON-RPC lines, deny `/etc/passwd`, save/load when persistence
  is ON.
- Persistence-OFF Linux job runs the five Agent suites.

Closed by the F2 follow-up:

- Field-level restore for every v1 creatable type, geometry within
  `1e-9`.
- Fresh-process DXF reload with Line/Circle/Arc counts.
- Overlapping JSON-RPC writes.
- Headless `list_operations` asserts an empty registry.
- `modify_entities` Move and Remove coverage.
- Portable live stdio session, including Windows.
- Stub names checked against `manifest()`.

## 7. Risks & mitigations

| Risk | Current mitigation | Residual |
|------|--------------------|----------|
| Treating `lc` as a pip package | Embedded-only; `lcagentd` boots `lcpython`; stubs state the caveat | Stubs still omit unused binding methods |
| Isolated runtime cannot see `lcagent` | Host `sys.path` insert; poison-path test | Install-tree smoke is missing |
| Using `luacmdinterface` as MCP host | `lcagentd` has no GL | — |
| MCP logs corrupt stdout | fd 1 redirected to stderr; process test scans stdout | Hosted Windows execution of the new live session is pending |
| Vendoring the MCP SDK | Stdlib JSON-RPC server | — |
| GIL deadlock from worker threads | Single interpreter thread; process lock | Overlapping JSON-RPC is proven locally; no worker pool |
| Undo tools no-op because manager is unattached | `lcagentd` connects `UndoManagerImpl` | In-process harness also connects undo |
| `File.importFile` appends into a live document | `load_document` targets a fresh document | Partial imports can replace the live document |
| Serializer drift | Live accessors; field-level restore at `1e-9` | Hatch internals and Image tone/UV remain unbound |
| Breaking immutable entities | Builders + `setID` + `EntityBuilder` | ByBlock line-pattern meta stays unexpressed |
| Path escape via load/save | `--root` sandbox; deny in-root symlinks and hard links | Check/use race remains; default root is cwd |
| Duplicate `lc` module registration | `lcpythonscript` stays SHARED | — |
| Custom entity callbacks missing headless | Storage-backed Insert fallback | Live CustomEntity restores as Insert |
| Hatch/Image gaps | Manifest marks reconstruct unsupported; snapshots keep live ids | Hatch internals and Image tone/UV are dropped |

## 8. Effort already spent / remaining

v1 implementation and review landed in PR 466
(`ccf06f59` … `619debbc`). F1–F3 follow-up work is closed.
Optional WP7 / F4 items remain out of scope:

| Follow-up | Focus | Status |
|-----------|--------|--------|
| F1 | Close confirmed contract bugs in section 11.1 | closed |
| F2 | Tighten tests and CI in section 11.2 | closed |
| F3 | Repair `doxygen/MCP.md` and stub coverage | closed |
| F4 | Optional WP7 items | out of scope |

## 9. Definition of done

v1 exits that hold on `619debbc`:

- [x] `lcagent` imports inside the isolated embedded runtime after
      host path injection; poisoned `PYTHONPATH` does not affect it.
- [x] `lcagent` installs as a data dir gated on `WITH_PYTHONSCRIPT`.
- [x] `lcagentd` runs with no Qt and no OpenGL; MCP stdio
      stdout is JSON-RPC only, including the portable live session.
- [x] Image and Hatch snapshot read-only; `from_json(Image)` and
      reconstructing a missing Hatch report `LcUnsupportedEntity`.
- [x] Snapshot/restore is undo-able through the host-wired
      `UndoManagerImpl`.
- [x] Persistence OFF returns `LcPersistenceNotAvailable`.
- [x] Load/save outside `--root` returns `LcPathDenied`.
      Symlink and hard-link paths inside `--root` are denied at
      check time.
- [x] Headless `list_operations` does not crash on an empty
      registry.
- [x] `lc.pyi` + `py.typed` shipped; README states the
      embedded-only caveat.
- [x] CI requires Agent suites on the existing Python binding
      platforms and a Linux persistence-OFF gate.
- [x] Additive bindings stayed on the Python side; Lua bridges
      were not rewritten for this layer.

v1 exits closed by the F1–F3 follow-up:

- [x] Every v1 creatable entity type round-trips JSON with
      field-level geometry preserved within `1e-9`.
- [x] `manifest()` matches `create_entity` and `resources/list`.
- [x] Persistence ON: a **fresh** `lcagentd` reloads a saved DXF
      with matching Line/Circle/Arc counts.
- [x] Concurrency proof uses overlapping MCP requests.
- [x] Windows can run the live MCP stdio session.
- [x] Stub smoke checks names against `manifest()`.
- [x] `doxygen/MCP.md` describes the shipped host.

## 10. Product choices now closed by the implementation

1. **Default `--root`:** shipped default is the process cwd.
   Documented client configs still pass an explicit `--root`.
2. **`--load-lc-uipy`:** not shipped. Empty registry is the
   headless default.
3. **Bind `Document.entityByID` / `blockByName`:** shipped and
   used by query, restore, and resource lookup.

## 11. Remaining gaps after the 2027-01-01 review

### 11.1 Confirmed contract bugs  **closed**

1. `_keep_unsupported` keeps a live unsupported entity only when
   the live id exists and the live type matches the snapshot type.
   `Hatch` and `CADEntity` alias each other because unbound Hatch
   appears as `CADEntity`. A Hatch-typed spec does not keep a live
   Image or a live Line.
2. `save_document` rejects an unknown `type` with `LcOperationError`.
3. `resources/list` advertises `lcagent://entity/<id>` as a template
   and as concrete current entity URIs, including block children.
4. Manifest marks `ScriptCustomEntity` create as `no`, matching
   `create_entity`.
5. `list_operations.gui` and `manifest().gates.gui` both use
   `find_spec("lcgui")`.
6. `query_entities` without `id` includes block children.
7. Snapshot/restore serializes bound `metaInfo` color, line width,
   and line pattern values.
8. Restore replaces existing layer, block, and pattern properties
   inside the single undo-able transaction. Rebuilt entities hold
   the snapshot layer, block, and pattern objects that the
   transaction installs. Classify-before-mutate still leaves a
   refused restore unchanged.

### 11.2 Test, CI, and documentation gaps  **closed**

1. Shared creatable-type restore asserts field-level geometry
   within `1e-9`.
2. Persistence-ON stdio save reloads in a fresh `lcagentd` process
   and compares Line/Circle/Arc counts.
3. Concurrency proof overlaps JSON-RPC `tools/call` requests.
4. Agent tests cover `modify_entities` Move and Remove. Move/Copy/
   Rotate/Scale now `Push` the selected entities onto the
   `EntityBuilder` stack before the operation.
5. Headless `list_operations` asserts an empty registry.
6. The live MCP stdio session is portable and no longer compiled
   out on Windows.
7. Stubs cover Spline tangents/`fitTolerance`/`normal`, dimension
   accessors, `File.importFile`/`exportFile`, `metaInfo` accessors,
   and `MText(CADEntity, TextBase)`.
8. `doxygen/MCP.md` describes the shipped host.

Existing Agent suite lists already require every Agent suite, so
the new tests in those suites run wherever Agent suites already
run. No CI filter was narrowed.

### 11.3 Residual limitations aligned with v1 scope

- Hatch remains unbound; Image remains serialize-only.
- CustomEntity / ScriptCustomEntity reconstruct as a
  storage-backed Insert unless a plugin callback upgrades a
  waiting Insert (`documentimpl.cpp:58-65`).
- Restore keeps a live unsupported entity in its current state.
- Sandbox checks then opens; a replacement between those steps
  is still possible.
- `load_document` always uses `LIBDXFRW` and can keep a partial
  import.
- MCP `initialize` is not required before later methods.
- `tools/call` does not validate `inputSchema`.
- `--unrestricted` remains an explicit escape hatch.
- `DxfLinePatternByBlock` entity meta cannot be reconstructed from
  Python because that type has no bound constructor; snapshot
  records it under `metaInfo.unexpressed`.
- Restore does not remove extra live document meta that the
  snapshot omits.
- Image snapshots remain serialize-only and do not set
  `unsupported`.
- Restore still rebuilds CustomEntity children from
  `blocks[].entities`.
- Kernel `ReplaceBlock` does not rewrite `Insert.displayBlock`.
  Restore rebuilds Insert entities against the snapshot block, so
  a restored Insert points at the restored block. Undo returns
  the pre-restore Insert pointer.

## Changelog

- **v5 (2027-01-01 F1–F3 follow-up):** closed the v4 contract,
  test, CI, and documentation gaps. Restore now round-trips bound
  entity meta and replaces existing layer/block/pattern properties.
  Rebuilt entities bind to those restored meta objects.
  `query_entities` includes block children. `save_document` rejects
  unknown types. Manifest, GUI gate, and `resources/list` match the
  shipped tools. Tests cover field-level restore, fresh-process DXF
  reload, overlapping JSON-RPC writes, `modify_entities`, empty
  headless registry, stub names, and a portable live stdio session.
  `doxygen/MCP.md` describes `lcagentd`. Section 11.3 residuals
  remain.
- **v4 (2027-01-01 deep review):** re-verified the shipped tree
  after PR 466. Recorded `lcagent` / `lcagentd`,
  `runStringEx`, `Document.entityByID` / `blockByName`, protocol
  `2025-11-25`, stdout isolation, and the restore/sandbox
  contracts that landed in `619debbc`. Closed the v3 product
  choices from the implementation. Split definition-of-done into
  held and open exits. Added the remaining contract, test, CI,
  and documentation gaps, including the stale `doxygen/MCP.md`
  RFC merged in PR 467.
- **v3 (2026-12-31 deep review):** re-verified every v2 citation
  against the pre-implementation tree. Isolated CPython became a
  first-class constraint. v1 host became new `lcagentd`. v1 MCP
  became a stdlib stdio server.
- **v2:** corrected the fundamental architecture — `lc` is an
  embedded pybind11 module, so `lcagent` is an injected data
  package.
- **v1:** initial 7-WP plan (assumed a standalone `lcagent`
  package).
