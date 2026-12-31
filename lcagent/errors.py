"""Structured error model for agent/MCP callers."""

from __future__ import annotations

from typing import Any, Dict, Optional


class LcError(Exception):
    """Base agent error. Serialized as {code, type, message, data}."""

    code = "LcError"

    def __init__(
        self,
        message: str,
        data: Optional[Dict[str, Any]] = None,
        code: Optional[str] = None,
    ) -> None:
        super().__init__(message)
        self.message = message
        self.data = dict(data) if data else {}
        if code is not None:
            self.code = code

    @property
    def type(self) -> str:
        return self.__class__.__name__

    def to_dict(self) -> Dict[str, Any]:
        payload = {
            "code": self.code,
            "type": self.type,
            "message": self.message,
            "data": dict(self.data),
        }
        return payload


class LcSerializationError(LcError):
    code = "LcSerializationError"


class LcOperationError(LcError):
    code = "LcOperationError"


class LcNotFoundError(LcError):
    code = "LcNotFoundError"


class LcGuiNotAvailable(LcError):
    code = "LcGuiNotAvailable"


class LcPersistenceNotAvailable(LcError):
    code = "LcPersistenceNotAvailable"


class LcPathDenied(LcError):
    code = "LcPathDenied"


class LcUnsupportedEntity(LcError):
    code = "LcUnsupportedEntity"


def error_from_exception(exc: BaseException) -> Dict[str, Any]:
    """Convert any exception into the frozen error object.

    Tracebacks, when present, live under data.traceback and are omitted from
    the short message.
    """
    if isinstance(exc, LcError):
        return exc.to_dict()

    traceback_text = None
    try:
        import traceback

        traceback_text = "".join(
            traceback.format_exception(type(exc), exc, exc.__traceback__)
        )
    except Exception:
        traceback_text = None

    data: Dict[str, Any] = {}
    if traceback_text:
        data["traceback"] = traceback_text
    return {
        "code": type(exc).__name__,
        "type": type(exc).__name__,
        "message": str(exc),
        "data": data,
    }


def error_from_run_result(result: Dict[str, Any]) -> Dict[str, Any]:
    """Wrap an LCPython.runStringEx payload as an LcError object."""
    data: Dict[str, Any] = {}
    traceback_text = result.get("traceback") or ""
    if traceback_text:
        data["traceback"] = traceback_text
    error_type = result.get("error_type") or "PythonError"
    return {
        "code": error_type,
        "type": error_type,
        "message": result.get("message") or traceback_text or "Python execution failed",
        "data": data,
    }
