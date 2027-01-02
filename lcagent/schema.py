"""JSON Schema fragments and the gate-aware agent manifest."""

from __future__ import annotations

from typing import Any, Dict, List

import lc

from .registry import bound_entity_classes, builder_classes, gui_available, list_operations
from .runtime import current_undo_manager
from .serialize import CREATE_TYPES, READ_TYPES

PROTOCOL_VERSION = "2025-11-25"
MANIFEST_VERSION = 1

TOOL_NAMES = (
    "manifest",
    "query_entities",
    "get_entity",
    "create_entity",
    "modify_entities",
    "snapshot",
    "restore",
    "undo",
    "redo",
    "load_document",
    "save_document",
    "list_operations",
)

READ_ONLY_TOOLS = (
    "manifest",
    "query_entities",
    "get_entity",
    "snapshot",
    "list_operations",
)

COORD_SCHEMA = {
    "$schema": "https://json-schema.org/draft/2020-12/schema",
    "type": "object",
    "required": ["x", "y"],
    "properties": {
        "x": {"type": "number"},
        "y": {"type": "number"},
        "z": {"type": "number"},
    },
}

ENTITY_SCHEMAS = {
    "Line": {
        "type": "object",
        "required": ["type", "start", "end"],
        "properties": {
            "type": {"const": "Line"},
            "start": COORD_SCHEMA,
            "end": COORD_SCHEMA,
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "Circle": {
        "type": "object",
        "required": ["type", "center", "radius"],
        "properties": {
            "type": {"const": "Circle"},
            "center": COORD_SCHEMA,
            "radius": {"type": "number"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "Arc": {
        "type": "object",
        "required": ["type", "center", "radius", "startAngle", "endAngle"],
        "properties": {
            "type": {"const": "Arc"},
            "center": COORD_SCHEMA,
            "radius": {"type": "number"},
            "startAngle": {"type": "number"},
            "endAngle": {"type": "number"},
            "CCW": {"type": "boolean"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "Point": {
        "type": "object",
        "required": ["type", "coordinate"],
        "properties": {
            "type": {"const": "Point"},
            "coordinate": COORD_SCHEMA,
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "Ellipse": {
        "type": "object",
        "required": ["type", "center", "majorP", "minorRadius"],
        "properties": {
            "type": {"const": "Ellipse"},
            "center": COORD_SCHEMA,
            "majorP": COORD_SCHEMA,
            "minorRadius": {"type": "number"},
            "startAngle": {"type": "number"},
            "endAngle": {"type": "number"},
            "isReversed": {"type": "boolean"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "LWPolyline": {
        "type": "object",
        "required": ["type", "vertices"],
        "properties": {
            "type": {"const": "LWPolyline"},
            "vertices": {
                "type": "array",
                "items": {
                    "type": "object",
                    "properties": {
                        "location": COORD_SCHEMA,
                        "bulge": {"type": "number"},
                        "startWidth": {"type": "number"},
                        "endWidth": {"type": "number"},
                    },
                },
            },
            "closed": {"type": "boolean"},
            "width": {"type": "number"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "Spline": {
        "type": "object",
        "required": ["type", "degree", "controlPoints"],
        "properties": {
            "type": {"const": "Spline"},
            "degree": {"type": "integer"},
            "closed": {"type": "boolean"},
            "controlPoints": {"type": "array", "items": COORD_SCHEMA},
            "knotPoints": {"type": "array", "items": {"type": "number"}},
            "fitPoints": {"type": "array", "items": COORD_SCHEMA},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "Text": {
        "type": "object",
        "required": ["type", "insertionPoint", "text", "height"],
        "properties": {
            "type": {"const": "Text"},
            "insertionPoint": COORD_SCHEMA,
            "text": {"type": "string"},
            "height": {"type": "number"},
            "angle": {"type": "number"},
            "style": {"type": "string"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "MText": {
        "type": "object",
        "required": ["type", "insertionPoint", "text", "height"],
        "properties": {
            "type": {"const": "MText"},
            "insertionPoint": COORD_SCHEMA,
            "text": {"type": "string"},
            "height": {"type": "number"},
            "angle": {"type": "number"},
            "style": {"type": "string"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "DimAligned": {
        "type": "object",
        "required": ["type", "definitionPoint", "definitionPoint2", "definitionPoint3"],
        "properties": {
            "type": {"const": "DimAligned"},
            "definitionPoint": COORD_SCHEMA,
            "definitionPoint2": COORD_SCHEMA,
            "definitionPoint3": COORD_SCHEMA,
            "middleOfText": COORD_SCHEMA,
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "DimLinear": {
        "type": "object",
        "required": ["type", "definitionPoint", "definitionPoint2", "definitionPoint3"],
        "properties": {
            "type": {"const": "DimLinear"},
            "definitionPoint": COORD_SCHEMA,
            "definitionPoint2": COORD_SCHEMA,
            "definitionPoint3": COORD_SCHEMA,
            "middleOfText": COORD_SCHEMA,
            "angle": {"type": "number"},
            "oblique": {"type": "number"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "DimAngular": {
        "type": "object",
        "required": ["type", "defLine11", "defLine12", "defLine21", "defLine22"],
        "properties": {
            "type": {"const": "DimAngular"},
            "definitionPoint": COORD_SCHEMA,
            "middleOfText": COORD_SCHEMA,
            "defLine11": COORD_SCHEMA,
            "defLine12": COORD_SCHEMA,
            "defLine21": COORD_SCHEMA,
            "defLine22": COORD_SCHEMA,
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "DimDiametric": {
        "type": "object",
        "required": ["type", "definitionPoint", "definitionPoint2"],
        "properties": {
            "type": {"const": "DimDiametric"},
            "definitionPoint": COORD_SCHEMA,
            "definitionPoint2": COORD_SCHEMA,
            "middleOfText": COORD_SCHEMA,
            "leader": {"type": "number"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "DimRadial": {
        "type": "object",
        "required": ["type", "definitionPoint", "definitionPoint2"],
        "properties": {
            "type": {"const": "DimRadial"},
            "definitionPoint": COORD_SCHEMA,
            "definitionPoint2": COORD_SCHEMA,
            "middleOfText": COORD_SCHEMA,
            "leader": {"type": "number"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "DimOrdinate": {
        "type": "object",
        "required": ["type", "definitionPoint", "featurePoint", "leaderEndPoint"],
        "properties": {
            "type": {"const": "DimOrdinate"},
            "definitionPoint": COORD_SCHEMA,
            "featurePoint": COORD_SCHEMA,
            "leaderEndPoint": COORD_SCHEMA,
            "middleOfText": COORD_SCHEMA,
            "xType": {"type": "boolean"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "Insert": {
        "type": "object",
        "required": ["type", "position", "displayBlock"],
        "properties": {
            "type": {"const": "Insert"},
            "position": COORD_SCHEMA,
            "displayBlock": {"type": "string"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
    "CustomEntity": {
        "type": "object",
        "required": ["type", "pluginName", "entityName", "params"],
        "properties": {
            "type": {"const": "CustomEntity"},
            "pluginName": {"type": "string"},
            "entityName": {"type": "string"},
            "params": {"type": "object"},
            "position": COORD_SCHEMA,
            "displayBlock": {"type": "string"},
            "layer": {"type": "string"},
            "id": {"type": "integer"},
        },
    },
}


def _tool_schema(name: str, properties: Dict[str, Any], required: List[str] = None) -> Dict[str, Any]:
    schema = {
        "$schema": "https://json-schema.org/draft/2020-12/schema",
        "type": "object",
        "properties": properties,
        "additionalProperties": True,
    }
    if required:
        schema["required"] = required
    return schema


TOOL_INPUT_SCHEMAS = {
    "manifest": _tool_schema("manifest", {}),
    "query_entities": _tool_schema(
        "query_entities",
        {
            "layer": {"type": "string"},
            "type": {"type": "string"},
            "id": {"type": "integer"},
            "bbox": {
                "type": "object",
                "properties": {"min": COORD_SCHEMA, "max": COORD_SCHEMA},
            },
        },
    ),
    "get_entity": _tool_schema("get_entity", {"id": {"type": "integer"}}, ["id"]),
    "create_entity": _tool_schema("create_entity", {"entity": {"type": "object"}}, ["entity"]),
    "modify_entities": _tool_schema(
        "modify_entities",
        {
            "ids": {"type": "array", "items": {"type": "integer"}},
            "operation": {"type": "string", "enum": ["Move", "Copy", "Rotate", "Scale", "Remove"]},
            "offset": COORD_SCHEMA,
            "center": COORD_SCHEMA,
            "angle": {"type": "number"},
            "factor": COORD_SCHEMA,
        },
        ["ids", "operation"],
    ),
    "snapshot": _tool_schema("snapshot", {}),
    "restore": _tool_schema("restore", {"snapshot": {"type": "object"}}, ["snapshot"]),
    "undo": _tool_schema("undo", {}),
    "redo": _tool_schema("redo", {}),
    "load_document": _tool_schema("load_document", {"path": {"type": "string"}}, ["path"]),
    "save_document": _tool_schema(
        "save_document",
        {"path": {"type": "string"}, "type": {"type": "string"}},
        ["path"],
    ),
    "list_operations": _tool_schema("list_operations", {}),
}


def _entity_support() -> Dict[str, Dict[str, str]]:
    support = {}
    bound = set(bound_entity_classes())
    for name in sorted(bound):
        if name in ("CADEntity", "ID", "Snapable", "Draggable", "Splitable",
                    "Tangentable", "UnmanagedDraggable", "Dimension", "TextBase",
                    "LWVertex2D"):
            continue
        if name in CREATE_TYPES:
            support[name] = {"create": "yes", "read": "yes"}
        elif name == "ScriptCustomEntity":
            support[name] = {
                "create": "no",
                "read": "yes",
                "note": "create_entity accepts only the v1 creatable type set",
            }
        elif name == "Image":
            support[name] = {"create": "unsupported", "read": "yes"}
        elif name == "Hatch":
            support[name] = {"create": "unsupported", "read": "yes"}
        elif name in READ_TYPES:
            support[name] = {"create": "no", "read": "yes"}
        else:
            support[name] = {"create": "no", "read": "yes"}
    support["Hatch"] = {"create": "unsupported", "read": "yes"}
    support["Image"] = {"create": "unsupported", "read": "yes"}
    support["CustomEntity"] = {
        "create": "storage",
        "read": "yes",
        "note": "Reconstructs as a storage-backed Insert unless a plugin callback is registered",
    }
    return support


def manifest() -> Dict[str, Any]:
    undo_manager = None
    try:
        undo_manager = current_undo_manager()
    except Exception:
        undo_manager = None
    return {
        "name": "lcagent",
        "version": MANIFEST_VERSION,
        "protocolVersion": PROTOCOL_VERSION,
        "gates": {
            "python": True,
            "persistence": hasattr(lc, "persistence"),
            "gui": gui_available(),
            "undo": undo_manager is not None,
        },
        "entities": _entity_support(),
        "builders": builder_classes(),
        "tools": list(TOOL_NAMES),
        "resources": [
            "lcagent://schema",
            "lcagent://document/current",
            "lcagent://entity/<id>",
        ],
        "operations": list_operations(),
        "createTypes": list(CREATE_TYPES),
        "entitySchemas": ENTITY_SCHEMAS,
        "toolSchemas": TOOL_INPUT_SCHEMAS,
    }
