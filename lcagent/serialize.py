"""Entity and document JSON serialization for the agent layer.

Reads the live lc.* accessors and reconstructs through builders plus
EntityBuilder. from_json never inserts via document.insertEntity.
"""

from __future__ import annotations

from typing import Any, Dict, Iterable, List, Optional

import lc

from .errors import (
    LcNotFoundError,
    LcSerializationError,
    LcUnsupportedEntity,
)

CREATE_TYPES = (
    "Line",
    "Circle",
    "Arc",
    "Point",
    "Ellipse",
    "LWPolyline",
    "Spline",
    "Text",
    "MText",
    "DimAligned",
    "DimAngular",
    "DimDiametric",
    "DimLinear",
    "DimOrdinate",
    "DimRadial",
    "Insert",
    "CustomEntity",
)

READ_TYPES = CREATE_TYPES + ("Image", "ScriptCustomEntity")

_TYPE_ORDER = (
    "ScriptCustomEntity",
    "CustomEntity",
    "Insert",
    "Line",
    "Circle",
    "Arc",
    "Point",
    "Ellipse",
    "LWPolyline",
    "Spline",
    "Text",
    "MText",
    "Image",
    "DimAligned",
    "DimAngular",
    "DimDiametric",
    "DimLinear",
    "DimRadial",
    "DimOrdinate",
)


def coord_to_json(coord: Any) -> Dict[str, float]:
    return {"x": float(coord.x()), "y": float(coord.y()), "z": float(coord.z())}


def coord_from_json(data: Any) -> Any:
    if data is None:
        raise LcSerializationError("Coordinate is missing")
    if not isinstance(data, dict):
        raise LcSerializationError("Coordinate must be an object with x, y, z")
    try:
        return lc.geo.Coordinate(
            float(data.get("x", 0.0)),
            float(data.get("y", 0.0)),
            float(data.get("z", 0.0)),
        )
    except (TypeError, ValueError) as exc:
        raise LcSerializationError("Invalid coordinate", data={"detail": str(exc)}) from exc


def _enum_int(value: Any) -> int:
    try:
        return int(value)
    except (TypeError, ValueError):
        inner = getattr(value, "value", None)
        if inner is not None:
            try:
                return int(inner)
            except (TypeError, ValueError):
                pass
        return 0


def _enum_arg(enum_type: Any, value: Any) -> Any:
    """Pass a bound pybind enum, accepting JSON integers from snapshots."""
    if enum_type is None or value is None:
        return value
    if isinstance(value, enum_type):
        return value
    try:
        return enum_type(_enum_int(value))
    except Exception:
        return value


def entity_type_name(entity: Any) -> str:
    for name in _TYPE_ORDER:
        cls = getattr(lc.entity, name, None)
        if cls is not None and isinstance(entity, cls):
            return name
    return type(entity).__name__


def _layer_name(entity: Any) -> Optional[str]:
    layer = entity.layer()
    if layer is None:
        return None
    return layer.name()


def _block_name(entity: Any) -> Optional[str]:
    block = entity.block()
    if block is None:
        return None
    return block.name()


def _meta_lookup(entity: Any, name: str) -> Any:
    if not hasattr(entity, "metaInfo"):
        return None
    try:
        return entity.metaInfo(name)
    except Exception:
        return None


def _meta_to_json(entity: Any) -> Optional[Dict[str, Any]]:
    """Serialize bound entity meta that JSON can express.

    Color, line width, and line pattern values that the Python bindings can
    construct are recorded. Meta kinds the bindings cannot rebuild, such as
    DxfLinePatternByBlock, are listed under ``unexpressed`` instead of being
    dropped silently.
    """
    payload: Dict[str, Any] = {}
    unexpressed: List[str] = []

    color = _meta_lookup(entity, lc.meta.MetaColor.LCMETANAME())
    if color is not None:
        if isinstance(color, lc.meta.MetaColorByValue):
            payload["color"] = {
                "kind": "value",
                "r": int(color.redI()),
                "g": int(color.greenI()),
                "b": int(color.blueI()),
                "a": int(color.alphaI()),
            }
        elif isinstance(color, lc.meta.MetaColorByBlock):
            payload["color"] = {"kind": "byBlock"}
        else:
            unexpressed.append("color")

    width = _meta_lookup(entity, lc.meta.MetaLineWidth.LCMETANAME())
    if width is not None:
        if isinstance(width, lc.meta.MetaLineWidthByValue):
            payload["lineWidth"] = {"kind": "value", "width": float(width.width())}
        elif isinstance(width, lc.meta.MetaLineWidthByBlock):
            payload["lineWidth"] = {"kind": "byBlock"}
        else:
            unexpressed.append("lineWidth")

    pattern = _meta_lookup(entity, lc.meta.DxfLinePattern.LCMETANAME())
    if pattern is not None:
        by_block = getattr(lc.meta, "DxfLinePatternByBlock", None)
        if isinstance(pattern, lc.meta.DxfLinePatternByValue):
            payload["linePattern"] = {
                "kind": "value",
                "name": pattern.name(),
                "description": pattern.description() if hasattr(pattern, "description") else "",
                "path": [float(item) for item in pattern.path()] if hasattr(pattern, "path") else [],
                "length": float(pattern.length()) if hasattr(pattern, "length") else 0.0,
            }
        elif by_block is not None and isinstance(pattern, by_block):
            unexpressed.append("linePattern")
        else:
            unexpressed.append("linePattern")

    if unexpressed:
        payload["unexpressed"] = unexpressed
    return payload or None


def _meta_from_json(spec: Dict[str, Any]) -> Any:
    meta_spec = spec.get("metaInfo")
    if not meta_spec:
        return None
    if not isinstance(meta_spec, dict):
        raise LcSerializationError("metaInfo must be an object")
    info = lc.meta.MetaInfo.new()
    color = meta_spec.get("color")
    if isinstance(color, dict):
        kind = color.get("kind", "value")
        if kind == "byBlock":
            info.add(lc.meta.MetaColorByBlock())
        elif kind == "value":
            info.add(
                lc.meta.MetaColorByValue(
                    lc.Color(
                        int(color.get("r", 255)),
                        int(color.get("g", 255)),
                        int(color.get("b", 255)),
                        int(color.get("a", 255)),
                    )
                )
            )
        else:
            raise LcSerializationError("Unsupported meta color kind", data={"kind": kind})
    width = meta_spec.get("lineWidth")
    if isinstance(width, dict):
        kind = width.get("kind", "value")
        if kind == "byBlock":
            info.add(lc.meta.MetaLineWidthByBlock())
        elif kind == "value":
            info.add(lc.meta.MetaLineWidthByValue(float(width.get("width", 1.0))))
        else:
            raise LcSerializationError("Unsupported meta line width kind", data={"kind": kind})
    pattern = meta_spec.get("linePattern")
    if isinstance(pattern, dict):
        kind = pattern.get("kind", "value")
        if kind == "value":
            info.add(
                lc.meta.DxfLinePatternByValue(
                    str(pattern.get("name") or "CONTINUOUS"),
                    str(pattern.get("description") or ""),
                    [float(item) for item in pattern.get("path") or []],
                    float(pattern.get("length", 0.0)),
                )
            )
        else:
            raise LcSerializationError(
                "Line pattern meta kind cannot be reconstructed from JSON",
                data={"kind": kind},
            )
    return info


def _common_fields(entity: Any) -> Dict[str, Any]:
    payload = {
        "id": int(entity.id()),
        "type": entity_type_name(entity),
        "layer": _layer_name(entity),
    }
    block = _block_name(entity)
    if block:
        payload["block"] = block
    meta = _meta_to_json(entity)
    if meta:
        payload["metaInfo"] = meta
    return payload


def _dimension_fields(entity: Any) -> Dict[str, Any]:
    return {
        "definitionPoint": coord_to_json(entity.definitionPoint()),
        "middleOfText": coord_to_json(entity.middleOfText()),
        "textAngle": float(entity.textAngle()),
        "explicitValue": entity.explicitValue(),
        "attachmentPoint": _enum_int(entity.attachmentPoint()),
        "lineSpacingFactor": float(entity.lineSpacingFactor()),
        "lineSpacingStyle": _enum_int(entity.lineSpacingStyle()),
    }


def to_json(entity: Any, document: Any = None) -> Dict[str, Any]:
    """Serialize one entity to a JSON-ready dict."""
    if entity is None:
        raise LcSerializationError("Cannot serialize a null entity")

    type_name = entity_type_name(entity)
    payload = _common_fields(entity)

    if type_name == "Line":
        payload["start"] = coord_to_json(entity.start())
        payload["end"] = coord_to_json(entity.end())
        return payload
    if type_name == "Circle":
        payload["center"] = coord_to_json(entity.center())
        payload["radius"] = float(entity.radius())
        return payload
    if type_name == "Arc":
        payload["center"] = coord_to_json(entity.center())
        payload["radius"] = float(entity.radius())
        payload["startAngle"] = float(entity.startAngle())
        payload["endAngle"] = float(entity.endAngle())
        payload["CCW"] = bool(entity.CCW())
        return payload
    if type_name == "Point":
        payload["coordinate"] = {
            "x": float(entity.x()),
            "y": float(entity.y()),
            "z": float(entity.z()),
        }
        return payload
    if type_name == "Ellipse":
        payload["center"] = coord_to_json(entity.center())
        payload["majorP"] = coord_to_json(entity.majorP())
        payload["minorRadius"] = float(entity.minorRadius())
        payload["startAngle"] = float(entity.startAngle())
        payload["endAngle"] = float(entity.endAngle())
        payload["isReversed"] = bool(entity.isReversed())
        return payload
    if type_name == "LWPolyline":
        vertices = []
        for vertex in entity.vertex():
            vertices.append(
                {
                    "location": coord_to_json(vertex.location()),
                    "bulge": float(vertex.bulge()),
                    "startWidth": float(vertex.startWidth()),
                    "endWidth": float(vertex.endWidth()),
                }
            )
        payload["vertices"] = vertices
        payload["closed"] = bool(entity.closed())
        payload["width"] = float(entity.width())
        payload["elevation"] = float(entity.elevation())
        payload["thickness"] = float(entity.tickness())
        if hasattr(entity, "extrusionDirection"):
            payload["extrusionDirection"] = coord_to_json(entity.extrusionDirection())
        return payload
    if type_name == "Spline":
        payload["degree"] = int(entity.degree())
        payload["closed"] = bool(entity.closed())
        payload["flags"] = _enum_int(entity.flags())
        payload["controlPoints"] = [coord_to_json(p) for p in entity.controlPoints()]
        payload["knotPoints"] = [float(k) for k in entity.knotPoints()]
        payload["fitPoints"] = [coord_to_json(p) for p in entity.fitPoints()]
        if hasattr(entity, "fitTolerance"):
            payload["fitTolerance"] = float(entity.fitTolerance())
        if hasattr(entity, "weights"):
            payload["weights"] = [float(w) for w in entity.weights()]
        payload["startTangent"] = {
            "x": float(entity.startTanX()),
            "y": float(entity.startTanY()),
            "z": float(entity.startTanZ()),
        }
        payload["endTangent"] = {
            "x": float(entity.endTanX()),
            "y": float(entity.endTanY()),
            "z": float(entity.endTanZ()),
        }
        payload["normalVector"] = {
            "x": float(entity.nX()),
            "y": float(entity.nY()),
            "z": float(entity.nZ()),
        }
        return payload
    if type_name in ("Text", "MText"):
        payload["insertionPoint"] = coord_to_json(entity.insertion_point())
        payload["text"] = entity.text_value()
        payload["height"] = float(entity.height())
        payload["angle"] = float(entity.angle())
        payload["style"] = entity.style()
        payload["halign"] = _enum_int(entity.halign())
        payload["valign"] = _enum_int(entity.valign())
        payload["drawingDirection"] = _enum_int(entity.textgeneration())
        if type_name == "MText":
            payload["underlined"] = bool(entity.underlined())
            payload["strikethrough"] = bool(entity.strikethrough())
            payload["bold"] = bool(entity.bold())
            payload["italic"] = bool(entity.italic())
            if hasattr(entity, "width"):
                payload["width"] = float(entity.width())
            if hasattr(entity, "drawingDirection"):
                payload["mtextDrawingDirection"] = _enum_int(entity.drawingDirection())
            if hasattr(entity, "lineSpacingFactor"):
                payload["lineSpacingFactor"] = float(entity.lineSpacingFactor())
            if hasattr(entity, "lineSpacingStyle"):
                payload["lineSpacingStyle"] = _enum_int(entity.lineSpacingStyle())
        return payload
    if type_name == "Image":
        payload["name"] = entity.name()
        payload["insert"] = coord_to_json(entity.base())
        payload["width"] = float(entity.width())
        payload["height"] = float(entity.height())
        payload["readOnly"] = True
        return payload
    if type_name in ("DimAligned", "DimLinear"):
        payload.update(_dimension_fields(entity))
        payload["definitionPoint2"] = coord_to_json(entity.definitionPoint2())
        payload["definitionPoint3"] = coord_to_json(entity.definitionPoint3())
        if type_name == "DimLinear":
            payload["angle"] = float(entity.angle())
            payload["oblique"] = float(entity.oblique())
        return payload
    if type_name == "DimAngular":
        payload.update(_dimension_fields(entity))
        payload["defLine11"] = coord_to_json(entity.defLine11())
        payload["defLine12"] = coord_to_json(entity.defLine12())
        payload["defLine21"] = coord_to_json(entity.defLine21())
        payload["defLine22"] = coord_to_json(entity.defLine22())
        return payload
    if type_name in ("DimDiametric", "DimRadial"):
        payload.update(_dimension_fields(entity))
        payload["definitionPoint2"] = coord_to_json(entity.definitionPoint2())
        payload["leader"] = float(entity.leader())
        return payload
    if type_name == "DimOrdinate":
        payload.update(_dimension_fields(entity))
        payload["featurePoint"] = coord_to_json(entity.featurePoint())
        payload["leaderEndPoint"] = coord_to_json(entity.leaderEndPoint())
        payload["xType"] = bool(entity.xType())
        return payload
    if type_name in ("Insert", "CustomEntity", "ScriptCustomEntity"):
        payload["position"] = coord_to_json(entity.position())
        display = entity.displayBlock()
        payload["displayBlock"] = display.name() if display is not None else None
        if display is not None and isinstance(display, lc.meta.CustomEntityStorage):
            payload["type"] = "CustomEntity" if type_name == "Insert" else type_name
            payload["pluginName"] = display.pluginName()
            payload["entityName"] = display.entityName()
            payload["params"] = dict(display.params())
            payload["base"] = coord_to_json(display.base())
            children = []
            if document is not None:
                container = document.entitiesByBlock(display)
                for child in container.asVector(32767):
                    children.append(to_json(child, document))
            payload["children"] = children
        return payload

    # Unbound types such as Hatch still have to appear in snapshots so a
    # mixed drawing can be queried and loaded. Reconstruction stays gated.
    payload["readOnly"] = True
    payload["unsupported"] = True
    try:
        box = entity.boundingBox()
        payload["bbox"] = {
            "min": coord_to_json(box.minP()),
            "max": coord_to_json(box.maxP()),
        }
    except Exception:
        pass
    return payload


def _resolve_layer(document: Any, name: Optional[str], restore_meta: Any = None) -> Any:
    layer_name = name or "0"
    if restore_meta is not None:
        layer = restore_meta.layers.get(layer_name)
        if layer is not None:
            return layer
    layer = document.layerByName(layer_name)
    if layer is None:
        raise LcNotFoundError("Layer not found", data={"layer": layer_name})
    return layer


def _resolve_block(document: Any, name: Optional[str], restore_meta: Any = None) -> Any:
    if not name:
        return None
    if restore_meta is not None:
        block = restore_meta.blocks.get(str(name))
        if block is not None:
            return block
    if hasattr(document, "blockByName"):
        block = document.blockByName(name)
        if block is not None:
            return block
    for block in document.blocks():
        if block.name() == name:
            return block
    raise LcNotFoundError("Block not found", data={"block": name})


def _apply_common(
    builder: Any,
    spec: Dict[str, Any],
    document: Any,
    restore_meta: Any = None,
) -> None:
    builder.setLayer(_resolve_layer(document, spec.get("layer"), restore_meta))
    if spec.get("id") is not None:
        builder.setID(int(spec["id"]))
    block_name = spec.get("block")
    if block_name:
        builder.setBlock(_resolve_block(document, block_name, restore_meta))
    meta = _meta_from_json(spec)
    if meta is not None:
        builder.setMetaInfo(meta)


def _apply_dimension(builder: Any, spec: Dict[str, Any]) -> None:
    if "definitionPoint" in spec:
        builder.setDefinitionPoint(coord_from_json(spec["definitionPoint"]))
    if "middleOfText" in spec:
        builder.setMiddleOfText(coord_from_json(spec["middleOfText"]))
    if "textAngle" in spec:
        builder.setTextAngle(float(spec["textAngle"]))
    if spec.get("explicitValue") is not None:
        builder.setExplicitValue(str(spec["explicitValue"]))
    if "attachmentPoint" in spec:
        builder.setAttachmentPoint(
            _enum_arg(getattr(lc.builder.TextConst, "AttachmentPoint", None), spec["attachmentPoint"])
        )
    if "lineSpacingFactor" in spec:
        builder.setLineSpacingFactor(float(spec["lineSpacingFactor"]))
    if "lineSpacingStyle" in spec:
        builder.setLineSpacingStyle(
            _enum_arg(getattr(lc.builder.TextConst, "LineSpacingStyle", None), spec["lineSpacingStyle"])
        )


def build_entity(spec: Dict[str, Any], document: Any, restore_meta: Any = None) -> Any:
    """Build an entity from JSON without inserting it into the document."""
    if not isinstance(spec, dict) or "type" not in spec:
        raise LcSerializationError("Entity spec must be an object with a type")

    type_name = spec["type"]
    if type_name == "Image":
        raise LcUnsupportedEntity(
            "Image entities are serialize-only",
            data={"type": "Image"},
        )
    if type_name == "Hatch":
        raise LcUnsupportedEntity(
            "Hatch is unbound in the Python API",
            data={"type": "Hatch"},
        )

    try:
        if type_name == "Line":
            builder = lc.builder.LineBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setStartPoint(coord_from_json(spec["start"]))
            builder.setEndPoint(coord_from_json(spec["end"]))
            return builder.build()
        if type_name == "Circle":
            builder = lc.builder.CircleBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setCenter(coord_from_json(spec["center"]))
            builder.setRadius(float(spec["radius"]))
            return builder.build()
        if type_name == "Arc":
            builder = lc.builder.ArcBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setCenter(coord_from_json(spec["center"]))
            builder.setRadius(float(spec["radius"]))
            builder.setStartAngle(float(spec["startAngle"]))
            builder.setEndAngle(float(spec["endAngle"]))
            builder.setIsCCW(bool(spec.get("CCW", True)))
            return builder.build()
        if type_name == "Point":
            builder = lc.builder.PointBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setCoordinate(coord_from_json(spec.get("coordinate") or spec))
            return builder.build()
        if type_name == "Ellipse":
            builder = lc.builder.EllipseBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setCenter(coord_from_json(spec["center"]))
            builder.setMajorPoint(coord_from_json(spec["majorP"]))
            builder.setMinorRadius(float(spec["minorRadius"]))
            builder.setStartAngle(float(spec.get("startAngle", 0.0)))
            builder.setEndAngle(float(spec.get("endAngle", 6.283185307179586)))
            builder.setIsReversed(bool(spec.get("isReversed", False)))
            return builder.build()
        if type_name == "LWPolyline":
            builder = lc.builder.LWPolylineBuilder()
            _apply_common(builder, spec, document, restore_meta)
            vertices = spec.get("vertices") or []
            if not vertices:
                raise LcSerializationError("LWPolyline requires vertices")
            built_vertices = []
            for vertex in vertices:
                location = coord_from_json(vertex["location"] if "location" in vertex else vertex)
                if isinstance(vertex, dict):
                    built_vertices.append(
                        lc.builder.LWBuilderVertex(
                            location,
                            float(vertex.get("startWidth", 0.0)),
                            float(vertex.get("endWidth", 0.0)),
                            float(vertex.get("bulge", 0.0)),
                            0.0,
                        )
                    )
                else:
                    built_vertices.append(lc.builder.LWBuilderVertex(location, 0.0))
            builder.setVertices(built_vertices)
            builder.setClosed(bool(spec.get("closed", False)))
            builder.setConstantWidth(float(spec.get("width", 0.0)))
            if "elevation" in spec:
                builder.setElevation(float(spec["elevation"]))
            if "thickness" in spec:
                builder.setThickness(float(spec["thickness"]))
            if spec.get("extrusionDirection") and hasattr(builder, "setExtrusionDirection"):
                builder.setExtrusionDirection(coord_from_json(spec["extrusionDirection"]))
            return builder.build()
        if type_name == "Spline":
            builder = lc.builder.SplineBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setDegree(int(spec.get("degree", 3)))
            builder.setClosed(bool(spec.get("closed", False)))
            if "flags" in spec:
                builder.setFlags(_enum_arg(getattr(lc.geo.Spline, "splineflag", None), spec["flags"]))
            if "fitTolerance" in spec:
                builder.setFitTolerance(float(spec["fitTolerance"]))
            if spec.get("controlPoints"):
                builder.setControlPoints([coord_from_json(p) for p in spec["controlPoints"]])
            if spec.get("knotPoints"):
                builder.setKnotPoints([float(k) for k in spec["knotPoints"]])
            if spec.get("fitPoints"):
                builder.setFitPoints([coord_from_json(p) for p in spec["fitPoints"]])
            if spec.get("weights"):
                builder.setWeights([float(w) for w in spec["weights"]])
            if spec.get("startTangent"):
                builder.setStartTangent(coord_from_json(spec["startTangent"]))
            if spec.get("endTangent"):
                builder.setEndTangent(coord_from_json(spec["endTangent"]))
            if spec.get("normalVector"):
                builder.setNormalVector(coord_from_json(spec["normalVector"]))
            return builder.build()
        if type_name == "Text":
            builder = lc.builder.TextBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setInsertionPoint(coord_from_json(spec["insertionPoint"]))
            builder.setTextValue(str(spec.get("text", "")))
            builder.setHeight(float(spec.get("height", 1.0)))
            builder.setAngle(float(spec.get("angle", 0.0)))
            if spec.get("style"):
                builder.setTextFont(str(spec["style"]))
            if "halign" in spec:
                builder.setHorizontalAlign(_enum_arg(getattr(lc.builder.TextConst, "HAlign", None), spec["halign"]))
            if "valign" in spec:
                builder.setVerticalAlign(_enum_arg(getattr(lc.builder.TextConst, "VAlign", None), spec["valign"]))
            if "drawingDirection" in spec:
                builder.setDrawingDirection(_enum_arg(getattr(lc.builder.TextConst, "DrawingDirection", None), spec["drawingDirection"]))
            return builder.build()
        if type_name == "MText":
            builder = lc.builder.MTextBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setInsertionPoint(coord_from_json(spec["insertionPoint"]))
            builder.setTextValue(str(spec.get("text", "")))
            builder.setHeight(float(spec.get("height", 1.0)))
            builder.setAngle(float(spec.get("angle", 0.0)))
            if spec.get("style"):
                builder.setTextFont(str(spec["style"]))
            if "halign" in spec:
                builder.setHorizontalAlign(_enum_arg(getattr(lc.builder.TextConst, "HAlign", None), spec["halign"]))
            if "valign" in spec:
                builder.setVerticalAlign(_enum_arg(getattr(lc.builder.TextConst, "VAlign", None), spec["valign"]))
            if "drawingDirection" in spec:
                builder.setDrawingDirection(_enum_arg(getattr(lc.builder.TextConst, "DrawingDirection", None), spec["drawingDirection"]))
            if "underlined" in spec:
                builder.setUnderlined(bool(spec["underlined"]))
            if "strikethrough" in spec:
                builder.setStrikethrough(bool(spec["strikethrough"]))
            if "bold" in spec:
                builder.setBold(bool(spec["bold"]))
            if "italic" in spec:
                builder.setItalic(bool(spec["italic"]))
            if "width" in spec and hasattr(builder, "setWidth"):
                builder.setWidth(float(spec["width"]))
            if "mtextDrawingDirection" in spec and hasattr(builder, "setMTextDrawingDirection"):
                builder.setMTextDrawingDirection(
                    _enum_arg(
                        getattr(lc.builder.TextConst, "MTextDrawingDirection", None),
                        spec["mtextDrawingDirection"],
                    )
                )
            if "lineSpacingFactor" in spec and hasattr(builder, "setLineSpacingFactor"):
                builder.setLineSpacingFactor(float(spec["lineSpacingFactor"]))
            if "lineSpacingStyle" in spec and hasattr(builder, "setLineSpacingStyle"):
                builder.setLineSpacingStyle(
                    _enum_arg(
                        getattr(lc.builder.TextConst, "LineSpacingStyle", None),
                        spec["lineSpacingStyle"],
                    )
                )
            return builder.build()
        if type_name == "DimAligned":
            builder = lc.builder.DimAlignedBuilder()
            _apply_common(builder, spec, document, restore_meta)
            _apply_dimension(builder, spec)
            builder.setDefinitionPoint2(coord_from_json(spec["definitionPoint2"]))
            builder.setDefinitionPoint3(coord_from_json(spec["definitionPoint3"]))
            return builder.build()
        if type_name == "DimLinear":
            builder = lc.builder.DimLinearBuilder()
            _apply_common(builder, spec, document, restore_meta)
            _apply_dimension(builder, spec)
            builder.setDefinitionPoint2(coord_from_json(spec["definitionPoint2"]))
            builder.setDefinitionPoint3(coord_from_json(spec["definitionPoint3"]))
            builder.setAngle(float(spec.get("angle", 0.0)))
            builder.setOblique(float(spec.get("oblique", 0.0)))
            return builder.build()
        if type_name == "DimAngular":
            builder = lc.builder.DimAngularBuilder()
            _apply_common(builder, spec, document, restore_meta)
            _apply_dimension(builder, spec)
            builder.setDefLine11(coord_from_json(spec["defLine11"]))
            builder.setDefLine12(coord_from_json(spec["defLine12"]))
            builder.setDefLine21(coord_from_json(spec["defLine21"]))
            builder.setDefLine22(coord_from_json(spec["defLine22"]))
            return builder.build()
        if type_name == "DimDiametric":
            builder = lc.builder.DimDiametricBuilder()
            _apply_common(builder, spec, document, restore_meta)
            _apply_dimension(builder, spec)
            builder.setDefinitionPoint2(coord_from_json(spec["definitionPoint2"]))
            builder.setLeader(float(spec.get("leader", 0.0)))
            return builder.build()
        if type_name == "DimRadial":
            builder = lc.builder.DimRadialBuilder()
            _apply_common(builder, spec, document, restore_meta)
            _apply_dimension(builder, spec)
            builder.setDefinitionPoint2(coord_from_json(spec["definitionPoint2"]))
            builder.setLeader(float(spec.get("leader", 0.0)))
            return builder.build()
        if type_name == "DimOrdinate":
            builder = lc.builder.DimOrdinateBuilder()
            _apply_common(builder, spec, document, restore_meta)
            _apply_dimension(builder, spec)
            builder.setFeaturePoint(coord_from_json(spec["featurePoint"]))
            builder.setLeaderEndPoint(coord_from_json(spec["leaderEndPoint"]))
            builder.setXType(bool(spec.get("xType", True)))
            return builder.build()
        if type_name == "Insert":
            builder = lc.builder.InsertBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setDocument(document)
            builder.setCoordinate(coord_from_json(spec["position"]))
            builder.setDisplayBlock(
                _resolve_block(document, spec.get("displayBlock"), restore_meta)
            )
            return builder.build()
        if type_name in ("CustomEntity", "ScriptCustomEntity"):
            # Reconstructing script callbacks is a plugin concern. Without a
            # registered plugin the entity remains a storage-backed Insert.
            # Building stays side-effect free: callers that insert must first
            # ensure the storage block and any children.
            storage = _resolve_custom_storage(document, spec, restore_meta)
            builder = lc.builder.InsertBuilder()
            _apply_common(builder, spec, document, restore_meta)
            builder.setDocument(document)
            builder.setCoordinate(coord_from_json(spec.get("position") or spec.get("base")))
            builder.setDisplayBlock(storage)
            return builder.build()
    except (LcSerializationError, LcNotFoundError, LcUnsupportedEntity):
        raise
    except KeyError as exc:
        raise LcSerializationError(
            "Entity spec is missing a required field",
            data={"type": type_name, "field": str(exc)},
        ) from exc
    except Exception as exc:
        raise LcSerializationError(
            "Failed to reconstruct entity: " + str(exc),
            data={"type": type_name, "detail": str(exc)},
        ) from exc

    raise LcUnsupportedEntity(
        "Entity type is not in the v1 create set",
        data={"type": type_name},
    )


def _resolve_custom_storage(
    document: Any, spec: Dict[str, Any], restore_meta: Any = None
) -> Any:
    block_name = spec.get("displayBlock")
    if block_name:
        try:
            return _resolve_block(document, block_name, restore_meta)
        except LcNotFoundError:
            pass
    return _custom_storage(spec)


def prepare_insert(spec: Dict[str, Any], document: Any) -> None:
    """Create CustomEntity storage and children before the parent is inserted."""
    if not isinstance(spec, dict):
        return
    type_name = spec.get("type")
    if type_name not in ("CustomEntity", "ScriptCustomEntity"):
        return
    storage = _custom_storage(spec)
    _ensure_block(document, storage)
    for child in spec.get("children") or []:
        child_spec = dict(child)
        child_spec.setdefault("block", storage.name())
        from_json(child_spec, document, insert=True)


def _custom_storage(spec: Dict[str, Any]) -> Any:
    plugin = spec.get("pluginName") or ""
    entity_name = spec.get("entityName") or spec.get("displayBlock") or "Custom"
    base = coord_from_json(spec.get("base") or spec.get("position") or {"x": 0, "y": 0, "z": 0})
    params = spec.get("params") or {}
    params = {str(k): str(v) for k, v in dict(params).items()}
    block_name = spec.get("displayBlock")
    try:
        if block_name:
            return lc.meta.CustomEntityStorage(block_name, plugin, entity_name, base, params)
    except TypeError:
        pass
    return lc.meta.CustomEntityStorage(plugin, entity_name, base, params)


def _ensure_block(document: Any, block: Any) -> None:
    existing = None
    if hasattr(document, "blockByName"):
        existing = document.blockByName(block.name())
    if existing is None:
        for candidate in document.blocks():
            if candidate.name() == block.name():
                existing = candidate
                break
    if existing is None:
        lc.operation.AddBlock.new(document, block).execute()


def _insert_entity(document: Any, entity: Any) -> None:
    builder = lc.operation.EntityBuilder.new(document)
    builder.appendEntity(entity)
    builder.execute()


def from_json(spec: Dict[str, Any], document: Any, insert: bool = True) -> Any:
    """Reconstruct an entity and optionally insert it through EntityBuilder."""
    if not insert:
        return build_entity(spec, document)

    transaction = lc.operation.Builder(document, "lcagent create")
    type_name = spec.get("type") if isinstance(spec, dict) else None
    if type_name in ("CustomEntity", "ScriptCustomEntity"):
        storage = _custom_storage(spec)
        existing = None
        if hasattr(document, "blockByName"):
            existing = document.blockByName(storage.name())
        if existing is None:
            for candidate in document.blocks():
                if candidate.name() == storage.name():
                    existing = candidate
                    break
        add_block = None
        if existing is None:
            add_block = lc.operation.AddBlock.new(document, storage)
            add_block.execute()
        try:
            children = []
            for child in spec.get("children") or []:
                child_spec = dict(child)
                child_spec.setdefault("block", storage.name())
                children.append(build_entity(child_spec, document))
            entity = build_entity(spec, document)
        except Exception:
            if add_block is not None:
                add_block.undo()
            raise
        if add_block is not None:
            add_block.undo()
            transaction.append(add_block)
        if children:
            child_adder = lc.operation.EntityBuilder.new(document)
            for child in children:
                child_adder.appendEntity(child)
            transaction.append(child_adder)
    else:
        entity = build_entity(spec, document)

    adder = lc.operation.EntityBuilder.new(document)
    adder.appendEntity(entity)
    transaction.append(adder)
    transaction.execute()
    found = None
    if hasattr(document, "entityByID"):
        found = document.entityByID(entity.id())
    if found is None:
        found = document.entityContainer().entityByID(entity.id())
    return found if found is not None else entity


def entities_to_json(entities: Iterable[Any], document: Any = None) -> List[Dict[str, Any]]:
    return [to_json(entity, document) for entity in entities]
