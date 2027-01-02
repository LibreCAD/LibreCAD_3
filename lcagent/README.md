# lcagent

Headless MCP/agent layer for LibreCAD 3.

## Isolated runtime

`lc` is an embedded pybind11 module. A stock interpreter cannot `import lc`.
`lcagent` is a stdlib-only data package. After `PythonInit::configureForApplication()`
and interpreter init, the host must insert the package parent onto `sys.path`.
`PYTHONPATH` is ignored by the isolated `PyConfig`. There is no pip step and no
vendored MCP SDK.

Type stubs (`lc.pyi`, `py.typed`) help editors. They do not make `import lc`
work on a stock interpreter.

## Launch

`lcagentd` is the v1 MCP host. It has no Qt, GLFW, or OpenGL dependency.
`luacmdinterface` is a renderer CLI and is the wrong binary for MCP.

```sh
lcagentd --root /path/to/drawings
```

`--help` writes usage to stderr. A live stdio session writes only JSON-RPC on
stdout; logs go to stderr.

Flags:

- `--root <dir>` (repeatable): load/save sandbox. Tests pass a temp directory.
  Paths that resolve through a symlink or hard link inside the root are denied.
- `--unrestricted`: disable the path sandbox. Off in documented client configs.
- `--help`: print usage to stderr and exit.

One process owns one interpreter and one current document. Mutating tools are
serialized. Restore is one undo-able transaction through the host-wired
`UndoManagerImpl`.

## MCP client config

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

## Snapshot / restore

`snapshot` returns layers, blocks, line patterns, and entities with ids.
Entity JSON includes bound `metaInfo` (color, line width, and line pattern)
when those values can be expressed. `restore` classifies the snapshot first,
then removes current entities and reconstructs snapshot content through
builders and `EntityBuilder`, preserving ids with `setID`. Existing layer,
block, and line-pattern properties are replaced from the snapshot in the
same undo-able transaction. Rebuilt entities hold the restored layer,
block, and pattern objects. A refused restore does not add layers,
patterns, or blocks. `save_document` raises when persistence reports a failed or
incomplete write, and rejects an unknown `type` instead of falling back to
R2000. `query_entities` without `id` includes block children as well as
model-space entities.

## Gates

- Persistence tools check `hasattr(lc, "persistence")` and raise
  `LcPersistenceNotAvailable` when the submodule is absent.
- GUI availability is `find_spec("lcgui")` without importing `lcgui`.
  `list_operations.gui` and `manifest().gates.gui` use that same signal.
  The headless host still starts with an empty `operation_registry`.
  `run_operation` is not a v1 tool.
- Image and Hatch snapshot as read-only records. Reconstructing them stays unsupported until bound.

## Concurrency

v1 handles MCP requests sequentially on the interpreter thread. Do not dispatch
kernel work onto extra Python threads.
