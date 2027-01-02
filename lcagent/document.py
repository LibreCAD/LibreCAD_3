"""Document view, snapshot, and undo-able restore."""

from __future__ import annotations

from typing import Any, Dict, List, Optional

import lc

from .errors import LcNotFoundError, LcOperationError, LcUnsupportedEntity
from .serialize import CREATE_TYPES, build_entity, entity_type_name, to_json


class DocumentView:
    """Read helpers over the live Document bindings."""

    def __init__(self, document: Any) -> None:
        self.document = document

    def list_entities(self) -> List[Any]:
        return list(self.document.entityContainer().asVector(32767))

    def list_all_entities(self) -> List[Any]:
        """Model-space entities plus children assigned to document blocks."""
        return _all_entities(self.document)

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


def _snapshot_names(items: Any, key: str = "name") -> set:
    names = set()
    for item in items or []:
        if isinstance(item, dict) and item.get(key):
            names.add(str(item[key]))
    return names


def _block_by_name(document: Any, name: str) -> Any:
    if hasattr(document, "blockByName"):
        existing = document.blockByName(name)
        if existing is not None:
            return existing
    for block in document.blocks():
        if block.name() == name:
            return block
    return None


def _layer_from_spec(
    document: Any,
    spec: Dict[str, Any],
    pending_patterns: Optional[Dict[str, Any]] = None,
) -> Any:
    color_spec = spec.get("color") or {}
    color = lc.Color(
        int(color_spec.get("r", 255)),
        int(color_spec.get("g", 255)),
        int(color_spec.get("b", 255)),
        int(color_spec.get("a", 255)),
    )
    pattern = None
    pattern_name = spec.get("linePattern")
    if pattern_name:
        if pending_patterns is not None:
            pattern = pending_patterns.get(str(pattern_name))
        if pattern is None:
            pattern = document.linePatternByName(str(pattern_name))
        if pattern is None:
            raise LcNotFoundError(
                "Line pattern not found",
                data={"linePattern": str(pattern_name), "layer": spec.get("name")},
            )
    return lc.meta.Layer(
        spec["name"],
        lc.meta.MetaLineWidthByValue(float(spec.get("lineWidth", 1.0))),
        color,
        pattern,
        bool(spec.get("frozen", False)),
    )


def _pattern_from_spec(spec: Dict[str, Any]) -> Any:
    builder = lc.builder.LinePatternBuilder()
    builder.setName(spec["name"])
    builder.setDescription(str(spec.get("description", "")))
    for element in spec.get("path") or []:
        builder.addElement(float(element))
    try:
        return builder.build()
    except Exception as exc:
        raise LcOperationError(
            "Failed to rebuild line pattern",
            data={"name": spec["name"], "detail": str(exc)},
        ) from exc


def _block_from_spec(spec: Dict[str, Any]) -> Any:
    base = spec.get("base") or {"x": 0.0, "y": 0.0, "z": 0.0}
    coord = lc.geo.Coordinate(float(base["x"]), float(base["y"]), float(base.get("z", 0.0)))
    if spec.get("custom"):
        params = {str(k): str(v) for k, v in dict(spec.get("params") or {}).items()}
        try:
            return lc.meta.CustomEntityStorage(
                spec["name"],
                spec.get("pluginName") or "",
                spec.get("entityName") or spec["name"],
                coord,
                params,
            )
        except TypeError:
            return lc.meta.CustomEntityStorage(
                spec.get("pluginName") or "",
                spec.get("entityName") or spec["name"],
                coord,
                params,
            )
    return lc.meta.Block(spec["name"], coord)


def _ensure_layer(document: Any, spec: Dict[str, Any]) -> None:
    if document.layerByName(spec["name"]) is not None:
        return
    lc.operation.AddLayer.new(document, _layer_from_spec(document, spec)).execute()


def _ensure_line_pattern(document: Any, spec: Dict[str, Any]) -> None:
    if document.linePatternByName(spec["name"]) is not None:
        return
    lc.operation.AddLinePattern.new(document, _pattern_from_spec(spec)).execute()


def _ensure_block(document: Any, spec: Dict[str, Any]) -> Any:
    existing = _block_by_name(document, spec["name"])
    if existing is not None:
        return existing
    block = _block_from_spec(spec)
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


_HATCH_TYPE_ALIASES = frozenset(("Hatch", "CADEntity"))


def _unsupported_types_match(live_type: str, spec_type: Optional[str]) -> bool:
    if not spec_type:
        return False
    if live_type == spec_type:
        return True
    return live_type in _HATCH_TYPE_ALIASES and spec_type in _HATCH_TYPE_ALIASES


def _keep_unsupported(document: Any, spec: Dict[str, Any]) -> bool:
    entity_id = spec.get("id")
    if entity_id is None:
        return False
    live = _entity_by_id(document, int(entity_id))
    if live is None:
        return False
    live_type = entity_type_name(live)
    spec_type = spec.get("type")
    if live_type in CREATE_TYPES:
        return False
    return _unsupported_types_match(live_type, spec_type)


def _require_named_meta(document: Any, snapshot_doc: Dict[str, Any], spec: Dict[str, Any]) -> None:
    layer_name = spec.get("layer") or "0"
    known_layers = _snapshot_names(snapshot_doc.get("layers"))
    if document.layerByName(layer_name) is None and layer_name not in known_layers:
        raise LcNotFoundError("Layer not found", data={"layer": layer_name})
    for key in ("block", "displayBlock"):
        name = spec.get(key)
        if not name:
            continue
        known_blocks = _snapshot_names(snapshot_doc.get("blocks"))
        if _block_by_name(document, name) is None and name not in known_blocks:
            raise LcNotFoundError("Block not found", data={"block": name})


def _almost_equal(left: float, right: float) -> bool:
    return abs(float(left) - float(right)) < 1e-9


def _pattern_matches(live: Any, spec: Dict[str, Any]) -> bool:
    if live is None:
        return False
    if hasattr(live, "description") and str(live.description()) != str(spec.get("description", "")):
        return False
    live_path = [float(item) for item in live.path()] if hasattr(live, "path") else []
    spec_path = [float(item) for item in spec.get("path") or []]
    if len(live_path) != len(spec_path):
        return False
    return all(_almost_equal(a, b) for a, b in zip(live_path, spec_path))


def _layer_matches(live: Any, spec: Dict[str, Any]) -> bool:
    if live is None:
        return False
    if bool(live.isFrozen()) != bool(spec.get("frozen", False)):
        return False
    color_spec = spec.get("color") or {}
    color = live.color()
    if (
        int(color.redI()) != int(color_spec.get("r", 255))
        or int(color.greenI()) != int(color_spec.get("g", 255))
        or int(color.blueI()) != int(color_spec.get("b", 255))
        or int(color.alphaI()) != int(color_spec.get("a", 255))
    ):
        return False
    line_width = live.lineWidth()
    live_width = float(line_width.width()) if line_width is not None else 1.0
    if not _almost_equal(live_width, float(spec.get("lineWidth", 1.0))):
        return False
    live_pattern = live.linePattern()
    live_name = live_pattern.name() if live_pattern is not None else None
    spec_name = spec.get("linePattern")
    return (live_name or None) == (str(spec_name) if spec_name else None)


def _block_matches(live: Any, spec: Dict[str, Any]) -> bool:
    if live is None:
        return False
    base = spec.get("base") or {"x": 0.0, "y": 0.0, "z": 0.0}
    live_base = live.base()
    if not (
        _almost_equal(live_base.x(), base.get("x", 0.0))
        and _almost_equal(live_base.y(), base.get("y", 0.0))
        and _almost_equal(live_base.z(), base.get("z", 0.0))
    ):
        return False
    live_custom = isinstance(live, lc.meta.CustomEntityStorage)
    spec_custom = bool(spec.get("custom"))
    if live_custom != spec_custom:
        return False
    if spec_custom:
        if live.pluginName() != (spec.get("pluginName") or ""):
            return False
        if live.entityName() != (spec.get("entityName") or spec["name"]):
            return False
        live_params = {str(k): str(v) for k, v in dict(live.params()).items()}
        spec_params = {str(k): str(v) for k, v in dict(spec.get("params") or {}).items()}
        if live_params != spec_params:
            return False
    return True


class RestoreMeta:
    """Snapshot meta objects and the operations that install them."""

    def __init__(self) -> None:
        self.ops: List[Any] = []
        self.layers: Dict[str, Any] = {}
        self.blocks: Dict[str, Any] = {}
        self.patterns: Dict[str, Any] = {}


def _prepare_restore_meta(document: Any, snapshot_doc: Dict[str, Any]) -> RestoreMeta:
    """Build the meta objects restore will install, without mutating yet.

    Rebuilt entities must point at these objects. Looking names up on the
    live document would bake in the pre-restore layer, block, and pattern
    pointers, and a later replace would leave those entities behind.
    Pattern replacement uses remove plus add because ReplaceLinePattern
    does not undo.
    """
    prepared = RestoreMeta()
    replaced_patterns = set()
    for pattern_spec in snapshot_doc.get("linePatterns") or []:
        name = str(pattern_spec["name"])
        live = document.linePatternByName(pattern_spec["name"])
        if live is None:
            rebuilt = _pattern_from_spec(pattern_spec)
            prepared.patterns[name] = rebuilt
            prepared.ops.append(lc.operation.AddLinePattern.new(document, rebuilt))
        elif not _pattern_matches(live, pattern_spec):
            rebuilt = _pattern_from_spec(pattern_spec)
            prepared.patterns[name] = rebuilt
            replaced_patterns.add(name)
            prepared.ops.append(lc.operation.RemoveLinePattern.new(document, live))
            prepared.ops.append(lc.operation.AddLinePattern.new(document, rebuilt))
        else:
            prepared.patterns[name] = live
    for layer_spec in snapshot_doc.get("layers") or []:
        name = str(layer_spec["name"])
        live = document.layerByName(layer_spec["name"])
        pattern_name = layer_spec.get("linePattern")
        pattern_changed = bool(pattern_name) and str(pattern_name) in replaced_patterns
        rebuilt = _layer_from_spec(document, layer_spec, prepared.patterns)
        if live is None:
            prepared.layers[name] = rebuilt
            prepared.ops.append(lc.operation.AddLayer.new(document, rebuilt))
        elif not _layer_matches(live, layer_spec) or pattern_changed:
            prepared.layers[name] = rebuilt
            prepared.ops.append(lc.operation.ReplaceLayer.new(document, live, rebuilt))
        else:
            prepared.layers[name] = live
    for block_spec in snapshot_doc.get("blocks") or []:
        name = str(block_spec["name"])
        live = _block_by_name(document, block_spec["name"])
        rebuilt = _block_from_spec(block_spec)
        if live is None:
            prepared.blocks[name] = rebuilt
            prepared.ops.append(lc.operation.AddBlock.new(document, rebuilt))
        elif not _block_matches(live, block_spec):
            prepared.blocks[name] = rebuilt
            prepared.ops.append(lc.operation.ReplaceBlock.new(document, live, rebuilt))
        else:
            prepared.blocks[name] = live
    return prepared


def restore(snapshot_doc: Dict[str, Any], document: Any) -> Dict[str, Any]:
    """Replace document content with snapshot content in one undo-able pass."""
    if not isinstance(snapshot_doc, dict):
        raise LcOperationError("Snapshot must be an object")

    keep_ids = set()
    rebuild_model: List[Dict[str, Any]] = []
    rebuild_children: List[Dict[str, Any]] = []

    def _classify(spec: Dict[str, Any], bucket: List[Dict[str, Any]]) -> None:
        type_name = spec.get("type")
        if type_name in CREATE_TYPES and not spec.get("unsupported"):
            _require_named_meta(document, snapshot_doc, spec)
            bucket.append(spec)
            return
        if _keep_unsupported(document, spec):
            keep_ids.add(int(spec["id"]))
            return
        raise LcUnsupportedEntity(
            "Snapshot contains an entity that cannot be reconstructed",
            data={"type": type_name, "id": spec.get("id")},
        )

    # Classify before any mutation so a refused snapshot cannot leave new
    # layers, patterns, or blocks behind.
    for spec in snapshot_doc.get("entities") or []:
        _classify(spec, rebuild_model)
    for block_spec in snapshot_doc.get("blocks") or []:
        for child in block_spec.get("entities") or []:
            child_spec = dict(child)
            child_spec.setdefault("block", block_spec.get("name"))
            _classify(child_spec, rebuild_children)

    for layer_spec in snapshot_doc.get("layers") or []:
        pattern_name = layer_spec.get("linePattern")
        if not pattern_name:
            continue
        known_patterns = _snapshot_names(snapshot_doc.get("linePatterns"))
        if document.linePatternByName(str(pattern_name)) is None and str(pattern_name) not in known_patterns:
            raise LcNotFoundError(
                "Line pattern not found",
                data={"linePattern": str(pattern_name), "layer": layer_spec.get("name")},
            )

    prepared = _prepare_restore_meta(document, snapshot_doc)
    # Construct against the snapshot meta objects before the document
    # changes. A failed rebuild then leaves the live drawing untouched.
    built_children = [build_entity(spec, document, prepared) for spec in rebuild_children]
    built_model = [build_entity(spec, document, prepared) for spec in rebuild_model]

    transaction = lc.operation.Builder(document, "lcagent restore")
    # Remove first so replace operations do not rewrite the entities that
    # undo must put back, then install snapshot meta, then insert rebuilds
    # that already hold those meta objects.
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

    for op in prepared.ops:
        transaction.append(op)

    if built_children:
        child_adder = lc.operation.EntityBuilder.new(document)
        for entity in built_children:
            child_adder.appendEntity(entity)
        transaction.append(child_adder)

    if built_model:
        adder = lc.operation.EntityBuilder.new(document)
        for entity in built_model:
            adder.appendEntity(entity)
        transaction.append(adder)

    transaction.execute()
    return snapshot(document)
