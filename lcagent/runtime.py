"""Host facade for the embedded interpreter.

One process owns one interpreter and one current document. Mutating tools take
a process-level lock. Python handlers already run with the GIL held; this
module does not implement GIL RAII.
"""

from __future__ import annotations

import os
import stat
import sys
import threading
from typing import Any, Callable, Dict, List, Optional

from .errors import LcError, LcNotFoundError, LcOperationError, LcPathDenied, error_from_exception

_LOCK = threading.RLock()
_STATE: Dict[str, Any] = {
    "document": None,
    "undo_manager": None,
    "roots": None,
    "unrestricted": False,
    "bind_document": None,
}


def inject_path(package_parent: str) -> None:
    """Insert the lcagent parent onto sys.path after interpreter init."""
    if not package_parent:
        raise LcOperationError("lcagent package parent is empty")
    parent = os.path.abspath(package_parent)
    if parent in sys.path:
        sys.path.remove(parent)
    sys.path.insert(0, parent)


def configure(
    document: Any = None,
    undo_manager: Any = None,
    roots: Optional[List[str]] = None,
    unrestricted: bool = False,
    bind_document: Optional[Callable[[Any], None]] = None,
) -> None:
    """Seed process state from the C++ host or an in-process test harness."""
    if document is not None:
        _STATE["document"] = document
    if undo_manager is not None:
        _STATE["undo_manager"] = undo_manager
    if roots is not None:
        _STATE["roots"] = [os.path.abspath(root) for root in roots]
    _STATE["unrestricted"] = bool(unrestricted)
    if bind_document is not None:
        _STATE["bind_document"] = bind_document


def configure_from_host_globals(namespace: Optional[Dict[str, Any]] = None) -> None:
    """Read host-injected names from the LCPython namespace / builtins."""
    ns = namespace if namespace is not None else globals()
    document = ns.get("document")
    undo_manager = ns.get("undo_manager")
    roots = ns.get("lcagent_roots")
    unrestricted = bool(ns.get("lcagent_unrestricted", False))
    bind_document = ns.get("lcagent_bind_document")
    if roots is not None:
        roots = list(roots)
    configure(
        document=document,
        undo_manager=undo_manager,
        roots=roots,
        unrestricted=unrestricted,
        bind_document=bind_document,
    )


def release_host_state() -> None:
    """Drop process-global document/undo refs so a finished host can tear down."""
    _STATE["document"] = None
    _STATE["undo_manager"] = None


def current_document() -> Any:
    document = _STATE.get("document")
    if document is None:
        raise LcNotFoundError("No current document is bound")
    return document


def current_undo_manager() -> Any:
    return _STATE.get("undo_manager")


def set_document(document: Any) -> None:
    binder = _STATE.get("bind_document")
    if binder is not None:
        binder(document)
    _STATE["document"] = document


def sandbox_roots() -> List[str]:
    roots = _STATE.get("roots")
    if roots:
        return list(roots)
    return [os.path.abspath(os.getcwd())]


def unrestricted_paths() -> bool:
    return bool(_STATE.get("unrestricted"))


def _inside_root(root_real: str, candidate: str) -> bool:
    try:
        return os.path.commonpath([root_real, candidate]) == root_real
    except ValueError:
        return False


def _sandbox_candidate(path: str, root_real: str) -> str:
    """Map a user path onto a root without following a final symlink."""
    raw = os.path.abspath(path if os.path.isabs(path) else os.path.join(root_real, path))
    parent = os.path.dirname(raw) or os.getcwd()
    # macOS temp dirs are often /var -> /private/var. Realpath the parent so
    # save targets that do not exist yet still compare against the real root.
    parent_real = os.path.realpath(parent)
    name = os.path.basename(raw)
    return os.path.join(parent_real, name) if name else parent_real


def _reject_sandbox_links(root_real: str, candidate: str) -> None:
    """Refuse symlink hops and hard-linked files inside a sandbox root."""
    relative = os.path.relpath(candidate, root_real)
    if relative == os.pardir or relative.startswith(os.pardir + os.sep):
        raise LcPathDenied(
            "Path is outside the configured --root sandbox",
            data={"path": candidate, "roots": sandbox_roots()},
        )
    probe = root_real
    parts = [] if relative in (os.curdir, "") else relative.split(os.sep)
    for part in parts:
        probe = os.path.join(probe, part)
        if os.path.lexists(probe) and os.path.islink(probe):
            raise LcPathDenied(
                "Path uses a symlink inside the configured --root sandbox",
                data={"path": probe, "roots": sandbox_roots()},
            )
    if os.path.lexists(candidate) and not os.path.islink(candidate):
        info = os.lstat(candidate)
        if stat.S_ISREG(info.st_mode) and info.st_nlink > 1:
            raise LcPathDenied(
                "Path is a hard link inside the configured --root sandbox",
                data={"path": candidate, "roots": sandbox_roots()},
            )


def resolve_sandboxed_path(path: str, must_exist: bool = False) -> str:
    """Resolve a load/save path against --root unless unrestricted."""
    if not path:
        raise LcPathDenied("Path is empty")
    resolved = os.path.abspath(path)
    if unrestricted_paths():
        if must_exist and not os.path.exists(resolved):
            raise LcNotFoundError("Path does not exist", data={"path": resolved})
        return resolved

    denied_link = None
    for root in sandbox_roots():
        root_real = os.path.realpath(root)
        candidate = _sandbox_candidate(path, root_real)
        if not _inside_root(root_real, candidate):
            continue
        try:
            _reject_sandbox_links(root_real, candidate)
        except LcPathDenied as exc:
            denied_link = exc
            continue
        if must_exist and not os.path.exists(candidate):
            raise LcNotFoundError("Path does not exist", data={"path": candidate})
        return candidate
    if denied_link is not None:
        raise denied_link
    raise LcPathDenied(
        "Path is outside the configured --root sandbox",
        data={"path": resolved, "roots": sandbox_roots()},
    )


def mutation_lock() -> threading.RLock:
    return _LOCK


def locked_call(fn: Callable[..., Any], *args: Any, **kwargs: Any) -> Any:
    with _LOCK:
        return fn(*args, **kwargs)


def call_tool(fn: Callable[..., Any], *args: Any, **kwargs: Any) -> Dict[str, Any]:
    """Run a tool handler under the process lock and convert errors."""
    try:
        with _LOCK:
            result = fn(*args, **kwargs)
        return {"ok": True, "result": result}
    except Exception as exc:
        return {"ok": False, "error": error_from_exception(exc)}
