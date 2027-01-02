"""Closed MCP tool handlers. No client-supplied Python is evaluated."""

from __future__ import annotations

import os
from typing import Any, Dict, List, Optional

import lc

from .document import DocumentView, restore, snapshot
from .errors import (
    LcGuiNotAvailable,
    LcNotFoundError,
    LcOperationError,
    LcPersistenceNotAvailable,
    LcUnsupportedEntity,
)
from .registry import gui_available, list_operations
from .runtime import (
    current_document,
    current_undo_manager,
    resolve_sandboxed_path,
    set_document,
)
from .schema import READ_ONLY_TOOLS, TOOL_INPUT_SCHEMAS, TOOL_NAMES, manifest
from .serialize import CREATE_TYPES, from_json, to_json


def _document() -> Any:
    return current_document()


def _bbox_overlaps(entity: Any, bbox: Dict[str, Any]) -> bool:
    area = entity.boundingBox()
    min_p = bbox.get("min") or {}
    max_p = bbox.get("max") or {}
    query = lc.geo.Area(
        lc.geo.Coordinate(float(min_p.get("x", 0.0)), float(min_p.get("y", 0.0))),
        lc.geo.Coordinate(float(max_p.get("x", 0.0)), float(max_p.get("y", 0.0))),
    )
    return bool(area.overlaps(query))


def tool_manifest(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    return manifest()


def tool_query_entities(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    args = arguments or {}
    view = DocumentView(_document())
    results = []
    if args.get("id") is not None:
        try:
            entities = [view.get_by_id(int(args["id"]))]
        except LcNotFoundError:
            return {"entities": [], "count": 0}
    else:
        entities = view.list_all_entities()
    for entity in entities:
        payload = to_json(entity, view.document)
        if args.get("layer") and payload.get("layer") != args["layer"]:
            continue
        if args.get("type") and payload.get("type") != args["type"]:
            continue
        if args.get("bbox") and not _bbox_overlaps(entity, args["bbox"]):
            continue
        results.append(payload)
    return {"entities": results, "count": len(results)}


def tool_get_entity(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    args = arguments or {}
    if "id" not in args:
        raise LcNotFoundError("get_entity requires id")
    entity = DocumentView(_document()).get_by_id(int(args["id"]))
    return to_json(entity, _document())


def tool_create_entity(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    args = arguments or {}
    spec = args.get("entity") or args
    type_name = spec.get("type")
    if type_name not in CREATE_TYPES:
        raise LcUnsupportedEntity(
            "create_entity accepts only the v1 creatable type set",
            data={"type": type_name, "allowed": list(CREATE_TYPES)},
        )
    entity = from_json(spec, _document(), insert=True)
    return to_json(entity, _document())


def tool_modify_entities(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    args = arguments or {}
    ids = args.get("ids") or []
    operation = args.get("operation")
    view = DocumentView(_document())
    entities = [view.get_by_id(int(entity_id)) for entity_id in ids]
    builder = lc.operation.EntityBuilder.new(_document())
    for entity in entities:
        builder.appendEntity(entity)
    # EntityBuilder applies stack operations to the working set produced by
    # Push. Without Push, Move/Copy/Rotate/Scale see an empty queue and leave
    # the appended entities unchanged.
    builder.appendOperation(lc.operation.Push.new())

    if operation == "Move":
        offset = args.get("offset") or {}
        builder.appendOperation(
            lc.operation.Move.new(
                lc.geo.Coordinate(float(offset.get("x", 0.0)), float(offset.get("y", 0.0)), float(offset.get("z", 0.0)))
            )
        )
    elif operation == "Copy":
        offset = args.get("offset") or {}
        builder.appendOperation(
            lc.operation.Copy.new(
                lc.geo.Coordinate(float(offset.get("x", 0.0)), float(offset.get("y", 0.0)), float(offset.get("z", 0.0)))
            )
        )
    elif operation == "Rotate":
        center = args.get("center") or {}
        builder.appendOperation(
            lc.operation.Rotate.new(
                lc.geo.Coordinate(float(center.get("x", 0.0)), float(center.get("y", 0.0)), float(center.get("z", 0.0))),
                float(args.get("angle", 0.0)),
            )
        )
    elif operation == "Scale":
        center = args.get("center") or {}
        factor = args.get("factor") or {}
        builder.appendOperation(
            lc.operation.Scale.new(
                lc.geo.Coordinate(float(center.get("x", 0.0)), float(center.get("y", 0.0)), float(center.get("z", 0.0))),
                lc.geo.Coordinate(float(factor.get("x", 1.0)), float(factor.get("y", 1.0)), float(factor.get("z", 1.0))),
            )
        )
    elif operation == "Remove":
        builder.appendOperation(lc.operation.Remove.new())
    else:
        raise LcOperationError(
            "Unknown modify operation",
            data={"operation": operation},
        )

    builder.execute()
    return snapshot(_document())


def tool_snapshot(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    return snapshot(_document())


def tool_restore(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    args = arguments or {}
    snap = args.get("snapshot")
    if snap is None:
        raise LcOperationError("restore requires a snapshot object")
    return restore(snap, _document())


def tool_undo(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    manager = current_undo_manager()
    if manager is None:
        raise LcOperationError("Undo manager is not available on this host")
    manager.undo()
    return {"canUndo": bool(manager.canUndo()), "canRedo": bool(manager.canRedo())}


def tool_redo(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    manager = current_undo_manager()
    if manager is None:
        raise LcOperationError("Undo manager is not available on this host")
    manager.redo()
    return {"canUndo": bool(manager.canUndo()), "canRedo": bool(manager.canRedo())}


def _require_persistence() -> None:
    if not hasattr(lc, "persistence"):
        raise LcPersistenceNotAvailable(
            "Persistence is not available in this build",
            data={"gate": "persistence"},
        )


def tool_load_document(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    args = arguments or {}
    # Path policy is independent of the persistence gate so a sandbox escape
    # stays LcPathDenied even when lc.persistence is absent.
    path = resolve_sandboxed_path(str(args.get("path", "")), must_exist=False)
    _require_persistence()
    if not os.path.exists(path):
        raise LcNotFoundError("Path does not exist", data={"path": path})
    storage = lc.storage.StorageManagerImpl()
    document = lc.storage.DocumentImpl(storage)
    result = lc.persistence.File.importFile(
        document, path, lc.persistence.File.Library.LIBDXFRW
    )
    if not result.ok and result.entitiesDelivered == 0:
        raise LcOperationError(
            "Failed to open document",
            data={"path": path, "diagnostics": [d.code for d in result.diagnostics]},
        )
    payload = snapshot(document)
    set_document(document)
    return {
        "path": path,
        "opened": True,
        "partial": bool(result.partial),
        "snapshot": payload,
    }


def tool_save_document(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    args = arguments or {}
    path = resolve_sandboxed_path(str(args.get("path", "")), must_exist=False)
    _require_persistence()
    file_type = lc.persistence.File.Type.LIBDXFRW_DXF_R2000
    requested = args.get("type")
    if requested:
        type_name = str(requested)
        type_enum = lc.persistence.File.Type
        allowed = [name for name in dir(type_enum) if name.startswith("LIB")]
        if type_name not in allowed:
            raise LcOperationError(
                "Unknown save type",
                data={"type": type_name, "allowed": allowed},
            )
        file_type = getattr(type_enum, type_name)
    ok = lc.persistence.File.save(_document(), path, file_type)
    if not ok:
        raise LcOperationError(
            "Failed to save document",
            data={"path": path, "ok": False},
        )
    return {"path": path, "ok": True}


def tool_list_operations(arguments: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    operations = list_operations()
    return {
        "operations": operations,
        "count": len(operations),
        "gui": gui_available(),
    }


HANDLERS = {
    "manifest": tool_manifest,
    "query_entities": tool_query_entities,
    "get_entity": tool_get_entity,
    "create_entity": tool_create_entity,
    "modify_entities": tool_modify_entities,
    "snapshot": tool_snapshot,
    "restore": tool_restore,
    "undo": tool_undo,
    "redo": tool_redo,
    "load_document": tool_load_document,
    "save_document": tool_save_document,
    "list_operations": tool_list_operations,
}


def list_tool_descriptors() -> List[Dict[str, Any]]:
    descriptors = []
    for name in TOOL_NAMES:
        descriptor = {
            "name": name,
            "description": HANDLERS[name].__doc__ or name,
            "inputSchema": TOOL_INPUT_SCHEMAS[name],
        }
        if name in READ_ONLY_TOOLS:
            descriptor["annotations"] = {"readOnlyHint": True}
        descriptors.append(descriptor)
    return descriptors


def call_handler(name: str, arguments: Optional[Dict[str, Any]] = None) -> Any:
    handler = HANDLERS.get(name)
    if handler is None:
        raise LcOperationError("Unknown tool", data={"name": name})
    return handler(arguments or {})


def gui_unavailable() -> None:
    raise LcGuiNotAvailable("GUI operations are not available on the headless host")
