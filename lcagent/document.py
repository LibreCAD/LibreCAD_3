"""Document view, snapshot, and undo-able restore."""

from __future__ import annotations

from typing import Any, Dict, List, Optional

import lc

from .errors import LcNotFoundError, LcOperationError, LcUnsupportedEntity
from .serialize import CREATE_TYPES, build_entity, to_json


class DocumentView:
    """Read helpers over the live Document bindings."""

    def __init__(self, document: Any) -> None:
        self.document = document

    def list_entities(self) -> List[Any]:
        return list(self.document.entityContainer().asVector(32767))

    def get_by_id(self, entity_id: int) -> Any:
        if hasattr(self.document, "entityByID"):
            entity = self.document.entityByID(int(entity_id))
        else:
            entity = self.document.entityContainer().entityByID(int(entity_id))
        if entity is None:
            raise LcNotFoundError("Entity not found", data={"id": int(entity_id)})
        return entity

    def layers(self) -> List[Any]:
        layers = self.document.allLayers()
        if isinstance(layers, dict):
            return list(layers.values())
        return list(layers)

    def blocks(self) -> List[Any]:
        return list(self.document.blocks())

    def line_patterns(self) -> List[Any]:
        return list(self.document.linePatterns())


def _layer_json(layer: Any) -> Dict[str, Any]:
    color = layer.color()
    line_width = layer.lineWidth()
    payload = {
        "name": layer.name(),
        "frozen": bool(layer.isFrozen()),
        "color": {
            "r": int(color.redI()),
            "g": int(color.greenI()),
            "b": int(color.blueI()),
            "a": int(color.alphaI()),
        },
        "lineWidth": float(line_width.width()) if line_width is not None else 1.0,
    }
    pattern = layer.linePattern()
    if pattern is not None:
        payload["linePattern"] = pattern.name()
    return payload


def _block_json(block: Any, document: Any) -> Dict[str, Any]:
    payload = {
        "name": block.name(),
        "base": {
            "x": float(block.base().x()),
            "y": float(block.base().y()),
            "z": float(block.base().z()),
        },
    }
    if isinstance(block, lc.meta.CustomEntityStorage):
        payload["pluginName"] = block.pluginName()
        payload["entityName"] = block.entityName()
        payload["params"] = dict(block.params())
        payload["custom"] = True
    children = []
    # entitiesByBlock(None) returns the whole document. Keep only entities
    # whose block assignment is this block so model-space entities are not
    # duplicated as block children.
    for entity in document.entitiesByBlock(block).asVector(32767):
        assigned = entity.block()
        if assigned is None or assigned.name() != block.name():
            continue
        children.append(to_json(entity, document))
    payload["entities"] = children
    return payload


def _line_pattern_json(pattern: Any) -> Dict[str, Any]:
    payload = {"name": pattern.name()}
    if hasattr(pattern, "description"):
        payload["description"] = pattern.description()
    if hasattr(pattern, "path"):
        payload["path"] = list(pattern.path())
    if hasattr(pattern, "length"):
        payload["length"] = float(pattern.length())
    return payload


def snapshot(document: Any) -> Dict[str, Any]:
    view = DocumentView(document)
    return {
        "layers": [_layer_json(layer) for layer in view.layers()],
        "blocks": [_block_json(block, document) for block in view.blocks()],
        "linePatterns": [_line_pattern_json(pattern) for pattern in view.line_patterns()],
        "entities": [to_json(entity, document) for entity in view.list_entities()],
    }


def _ensure_layer(document: Any, spec: Dict[str, Any]) -> None:
    name = spec["name"]
    if document.layerByName(name) is not None:
        return
    color_spec = spec.get("color") or {}
    color = lc.Color(
        int(color_spec.get("r", 255)),
        int(color_spec.get("g", 255)),
        int(color_spec.get("b", 255)),
        int(color_spec.get("a", 255)),
    )
    layer = lc.meta.Layer(
        name,
        lc.meta.MetaLineWidthByValue(float(spec.get("lineWidth", 1.0))),
        color,
        None,
        bool(spec.get("frozen", False)),
    )
    lc.operation.AddLayer.new(document, layer).execute()


def _ensure_line_pattern(document: Any, spec: Dict[str, Any]) -> None:
    name = spec["name"]
    if document.linePatternByName(name) is not None:
        return
    builder = lc.builder.LinePatternBuilder()
    builder.setName(name)
    builder.setDescription(str(spec.get("description", "")))
    path = spec.get("path") or []
    for element in path:
        builder.addElement(float(element))
    try:
        pattern = builder.build()
    except Exception as exc:
        raise LcOperationError(
            "Failed to rebuild line pattern",
            data={"name": name, "detail": str(exc)},
        ) from exc
    lc.operation.AddLinePattern.new(document, pattern).execute()


def _ensure_block(document: Any, spec: Dict[str, Any]) -> Any:
    name = spec["name"]
    existing = None
    if hasattr(document, "blockByName"):
        existing = document.blockByName(name)
    if existing is None:
        for block in document.blocks():
            if block.name() == name:
                existing = block
                break
    if existing is not None:
        return existing

    base = spec.get("base") or {"x": 0.0, "y": 0.0, "z": 0.0}
    coord = lc.geo.Coordinate(float(base["x"]), float(base["y"]), float(base.get("z", 0.0)))
    if spec.get("custom"):
        params = {str(k): str(v) for k, v in dict(spec.get("params") or {}).items()}
        try:
            block = lc.meta.CustomEntityStorage(
                name,
                spec.get("pluginName") or "",
                spec.get("entityName") or name,
                coord,
                params,
            )
        except TypeError:
            block = lc.meta.CustomEntityStorage(
                spec.get("pluginName") or "",
                spec.get("entityName") or name,
                coord,
                params,
            )
    else:
        block = lc.meta.Block(name, coord)
    lc.operation.AddBlock.new(document, block).execute()
    return block


def _entity_by_id(document: Any, entity_id: int) -> Any:
    if hasattr(document, "entityByID"):
        return document.entityByID(int(entity_id))
    return document.entityContainer().entityByID(int(entity_id))


def _all_entities(document: Any) -> List[Any]:
    view = DocumentView(document)
    entities = list(view.list_entities())
    seen = {int(entity.id()) for entity in entities}
    for block in view.blocks():
        for entity in document.entitiesByBlock(block).asVector(32767):
            assigned = entity.block()
            if assigned is None or assigned.name() != block.name():
                continue
            entity_id = int(entity.id())
            if entity_id not in seen:
                entities.append(entity)
                seen.add(entity_id)
    return entities


def _keep_unsupported(document: Any, spec: Dict[str, Any]) -> bool:
    entity_id = spec.get("id")
    return entity_id is not None and _entity_by_id(document, int(entity_id)) is not None


def restore(snapshot_doc: Dict[str, Any], document: Any) -> Dict[str, Any]:
    """Replace document content with snapshot content in one undo-able pass."""
    if not isinstance(snapshot_doc, dict):
        raise LcOperationError("Snapshot must be an object")

    # Missing layers/blocks must exist before builders resolve them by name.
    # Entity replacement itself is one Builder transaction so undo restores
    # the previous contents in a single step.
    for layer_spec in snapshot_doc.get("layers") or []:
        _ensure_layer(document, layer_spec)
    for pattern_spec in snapshot_doc.get("linePatterns") or []:
        _ensure_line_pattern(document, pattern_spec)
    for block_spec in snapshot_doc.get("blocks") or []:
        _ensure_block(document, block_spec)

    keep_ids = set()
    rebuild_model: List[Dict[str, Any]] = []
    rebuild_children: List[Dict[str, Any]] = []

    def _classify(spec: Dict[str, Any], bucket: List[Dict[str, Any]]) -> None:
        type_name = spec.get("type")
        if type_name in CREATE_TYPES and not spec.get("unsupported"):
            # Preflight must not insert children or otherwise mutate the
            # document. Restore already created snapshot blocks above.
            build_entity(spec, document)
            bucket.append(spec)
            return
        if _keep_unsupported(document, spec):
            keep_ids.add(int(spec["id"]))
            return
        raise LcUnsupportedEntity(
            "Snapshot contains an entity that cannot be reconstructed",
            data={"type": type_name, "id": spec.get("id")},
        )

    for spec in snapshot_doc.get("entities") or []:
        _classify(spec, rebuild_model)
    for block_spec in snapshot_doc.get("blocks") or []:
        for child in block_spec.get("entities") or []:
            child_spec = dict(child)
            child_spec.setdefault("block", block_spec.get("name"))
            _classify(child_spec, rebuild_children)

    transaction = lc.operation.Builder(document, "lcagent restore")
    removable = [
        entity for entity in _all_entities(document) if int(entity.id()) not in keep_ids
    ]
    if removable:
        remover = lc.operation.EntityBuilder.new(document)
        for entity in removable:
            remover.appendEntity(entity)
        remover.appendOperation(lc.operation.Push.new())
        remover.appendOperation(lc.operation.Remove.new())
        transaction.append(remover)

    if rebuild_children:
        child_adder = lc.operation.EntityBuilder.new(document)
        for spec in rebuild_children:
            child_adder.appendEntity(build_entity(spec, document))
        transaction.append(child_adder)

    if rebuild_model:
        adder = lc.operation.EntityBuilder.new(document)
        for spec in rebuild_model:
            adder.appendEntity(build_entity(spec, document))
        transaction.append(adder)

    transaction.execute()
    return snapshot(document)
