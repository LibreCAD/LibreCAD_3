"""Live discovery of the lc.* surface, builders, and operation registry."""

from __future__ import annotations

from typing import Any, Dict, List

import lc


def _describe(obj: Any) -> Dict[str, Any]:
    doc = getattr(obj, "__doc__", None)
    return {
        "name": getattr(obj, "__name__", str(obj)),
        "doc": doc if isinstance(doc, str) else None,
    }


def kernel_surface() -> Dict[str, Any]:
    modules = {}
    for name in ("geo", "meta", "entity", "builder", "storage", "operation", "maths", "event"):
        submodule = getattr(lc, name, None)
        if submodule is None:
            continue
        members = []
        for member_name in sorted(dir(submodule)):
            if member_name.startswith("_"):
                continue
            members.append(member_name)
        modules[name] = {
            "doc": submodule.__doc__,
            "members": members,
        }
    if hasattr(lc, "persistence"):
        persistence = lc.persistence
        modules["persistence"] = {
            "doc": persistence.__doc__,
            "members": [n for n in sorted(dir(persistence)) if not n.startswith("_")],
        }
    top = [n for n in sorted(dir(lc)) if not n.startswith("_")]
    return {"modules": modules, "topLevel": top}


def bound_entity_classes() -> List[str]:
    names = []
    for name in sorted(dir(lc.entity)):
        if name.startswith("_"):
            continue
        obj = getattr(lc.entity, name)
        if isinstance(obj, type):
            names.append(name)
    return names


def builder_classes() -> List[str]:
    names = []
    for name in sorted(dir(lc.builder)):
        if name.startswith("_"):
            continue
        obj = getattr(lc.builder, name)
        if isinstance(obj, type) and hasattr(obj, "build"):
            names.append(name)
    return names


def list_operations() -> List[Dict[str, Any]]:
    registry = getattr(lc, "operation_registry", {})
    items = []
    for name in sorted(registry.keys()):
        cls = registry[name]
        items.append(
            {
                "name": name,
                "class": getattr(cls, "__name__", str(cls)),
                "command": getattr(cls, "command_line", None),
                "description": getattr(cls, "description", None),
            }
        )
    return items


def gui_available() -> bool:
    # Discovery must not import lcgui: that module pulls in Qt and, inside
    # lcunittest, would run before QApplication and plugin bootstrap.
    import importlib.util

    return importlib.util.find_spec("lcgui") is not None
