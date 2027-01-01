"""Stdlib JSON-RPC MCP server over stdio.

stdout carries only JSON-RPC messages. Diagnostics go to stderr.
Requests are handled sequentially on the interpreter thread.
"""

from __future__ import annotations

import json
import sys
from typing import Any, Dict, Optional

from .document import DocumentView, snapshot
from .errors import LcNotFoundError, LcOperationError, error_from_exception
from .runtime import configure_from_host_globals, current_document, locked_call
from .schema import PROTOCOL_VERSION, manifest
from .serialize import to_json
from .tools import call_handler, list_tool_descriptors

PARSE_ERROR = -32700
INVALID_REQUEST = -32600
METHOD_NOT_FOUND = -32601
INVALID_PARAMS = -32602
INTERNAL_ERROR = -32603


def _log(message: str) -> None:
    sys.stderr.write(message + "\n")
    sys.stderr.flush()


def _write(payload: Dict[str, Any]) -> None:
    sys.stdout.write(json.dumps(payload, separators=(",", ":")) + "\n")
    sys.stdout.flush()


def _result(request_id: Any, result: Any) -> Dict[str, Any]:
    return {"jsonrpc": "2.0", "id": request_id, "result": result}


def _error(request_id: Any, code: int, message: str, data: Any = None) -> Dict[str, Any]:
    error = {"code": code, "message": message}
    if data is not None:
        error["data"] = data
    return {"jsonrpc": "2.0", "id": request_id, "error": error}


def _tool_text(payload: Any) -> Dict[str, Any]:
    return {
        "content": [{"type": "text", "text": json.dumps(payload)}],
        "structuredContent": payload,
        "isError": False,
    }


def _tool_error(error_obj: Dict[str, Any]) -> Dict[str, Any]:
    return {
        "content": [{"type": "text", "text": json.dumps(error_obj)}],
        "structuredContent": error_obj,
        "isError": True,
    }


def _initialize(params: Dict[str, Any]) -> Dict[str, Any]:
    client_version = None
    if isinstance(params, dict):
        client_version = params.get("protocolVersion")
    supported = {PROTOCOL_VERSION}
    return {
        "protocolVersion": client_version if client_version in supported else PROTOCOL_VERSION,
        "capabilities": {
            "tools": {"listChanged": False},
            "resources": {"listChanged": False},
            "prompts": {"listChanged": False},
        },
        "serverInfo": {"name": "lcagentd", "version": "1.0.0"},
        "instructions": (
            "Headless LibreCAD_3 MCP host. stdout is JSON-RPC only. "
            "Load/save paths must resolve inside --root."
        ),
    }


def _resources() -> Dict[str, Any]:
    resources = [
        {
            "uri": "lcagent://schema",
            "name": "schema",
            "mimeType": "application/json",
            "description": "Agent manifest and gate state",
        },
        {
            "uri": "lcagent://document/current",
            "name": "current-document",
            "mimeType": "application/json",
            "description": "Snapshot of the owned document",
        },
        {
            "uri": "lcagent://entity/<id>",
            "name": "entity-template",
            "mimeType": "application/json",
            "description": "One entity by kernel id, including block children",
        },
    ]
    try:
        document = current_document()
    except Exception:
        document = None
    if document is not None:
        for entity in DocumentView(document).list_all_entities():
            entity_id = int(entity.id())
            resources.append(
                {
                    "uri": "lcagent://entity/%d" % entity_id,
                    "name": "entity-%d" % entity_id,
                    "mimeType": "application/json",
                    "description": "Entity %d" % entity_id,
                }
            )
    return {"resources": resources}


def _read_resource(uri: str) -> Dict[str, Any]:
    if uri == "lcagent://schema":
        payload = manifest()
    elif uri == "lcagent://document/current":
        payload = snapshot(current_document())
    elif uri.startswith("lcagent://entity/"):
        token = uri.rsplit("/", 1)[-1]
        if not token.isdigit():
            raise LcNotFoundError("Entity not found", data={"uri": uri})
        entity_id = int(token)
        document = current_document()
        if hasattr(document, "entityByID"):
            entity = document.entityByID(entity_id)
        else:
            entity = document.entityContainer().entityByID(entity_id)
        if entity is None:
            raise LcNotFoundError("Entity not found", data={"id": entity_id})
        payload = to_json(entity, document)
    else:
        raise LcOperationError("Unknown resource URI", data={"uri": uri})
    return {
        "contents": [
            {
                "uri": uri,
                "mimeType": "application/json",
                "text": json.dumps(payload),
            }
        ]
    }


PROMPTS = [
    {
        "name": "rectangle",
        "description": "Headless script that emits four Line builder calls",
        "arguments": [
            {"name": "width", "description": "Rectangle width", "required": False},
            {"name": "height", "description": "Rectangle height", "required": False},
        ],
    },
    {
        "name": "gear_outline",
        "description": "Headless script that emits a simplified gear outline as Lines",
        "arguments": [
            {"name": "teeth", "description": "Tooth count", "required": False},
        ],
    },
]


def _prompt_text(name: str, arguments: Dict[str, Any]) -> str:
    if name == "rectangle":
        width = arguments.get("width", 10)
        height = arguments.get("height", 5)
        return (
            "Create a rectangle as four Line entities using lc.builder.LineBuilder "
            "and lc.operation.EntityBuilder. Do not call PYRECTANGLE.\n"
            f"width={width} height={height}\n"
            "Corners: (0,0)-(width,0)-(width,height)-(0,height)-(0,0)."
        )
    if name == "gear_outline":
        teeth = arguments.get("teeth", 8)
        return (
            "Create a simplified gear outline as Line entities through builders. "
            "Do not call PYGEAR.\n"
            f"teeth={teeth}."
        )
    raise ValueError("Unknown prompt")


def handle_request(message: Dict[str, Any]) -> Optional[Dict[str, Any]]:
    if not isinstance(message, dict) or message.get("jsonrpc") != "2.0":
        return _error(message.get("id") if isinstance(message, dict) else None, INVALID_REQUEST, "Invalid Request")

    method = message.get("method")
    request_id = message.get("id")
    params = message.get("params") or {}
    is_notification = "id" not in message

    if method is None:
        if is_notification:
            return None
        return _error(request_id, INVALID_REQUEST, "Missing method")

    if method.startswith("notifications/"):
        return None

    try:
        if method == "initialize":
            return _result(request_id, _initialize(params if isinstance(params, dict) else {}))
        if method == "ping":
            return _result(request_id, {})
        if method == "tools/list":
            return _result(request_id, {"tools": list_tool_descriptors()})
        if method == "tools/call":
            name = params.get("name")
            arguments = params.get("arguments") or {}
            try:
                payload = locked_call(call_handler, name, arguments)
                return _result(request_id, _tool_text(payload))
            except Exception as exc:
                return _result(request_id, _tool_error(error_from_exception(exc)))
        if method == "resources/list":
            return _result(request_id, locked_call(_resources))
        if method == "resources/read":
            uri = params.get("uri")
            try:
                return _result(request_id, locked_call(_read_resource, uri))
            except Exception as exc:
                return _error(request_id, INVALID_PARAMS, str(exc), error_from_exception(exc))
        if method == "prompts/list":
            return _result(request_id, {"prompts": PROMPTS})
        if method == "prompts/get":
            name = params.get("name")
            arguments = params.get("arguments") or {}
            text = _prompt_text(name, arguments)
            return _result(
                request_id,
                {
                    "description": name,
                    "messages": [{"role": "user", "content": {"type": "text", "text": text}}],
                },
            )
        if is_notification:
            return None
        return _error(request_id, METHOD_NOT_FOUND, "Method not found", {"method": method})
    except Exception as exc:
        if is_notification:
            _log("notification handler failed: " + str(exc))
            return None
        return _error(request_id, INTERNAL_ERROR, "Internal error", error_from_exception(exc))


def serve(stdin=None, stdout=None) -> int:
    """Read newline-delimited JSON-RPC from stdin until EOF."""
    from . import runtime as runtime_mod

    host_ns = getattr(runtime_mod, "_HOST_NAMESPACE", None)
    if isinstance(host_ns, dict):
        configure_from_host_globals(host_ns)
    in_stream = stdin if stdin is not None else sys.stdin
    _log("lcagentd MCP stdio server ready")
    for raw in in_stream:
        line = raw.strip()
        if not line:
            continue
        try:
            message = json.loads(line)
        except json.JSONDecodeError:
            _write(_error(None, PARSE_ERROR, "Parse error"))
            continue
        if isinstance(message, list):
            _write(_error(None, INVALID_REQUEST, "Batch requests are not supported"))
            continue
        response = handle_request(message)
        if response is not None:
            _write(response)
    return 0

