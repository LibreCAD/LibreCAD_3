"""lcagent — stdlib-only headless agent/MCP layer for LibreCAD 3.

This package is injected onto sys.path after the embedded interpreter starts.
It is not importable as a pip package, and `import lc` only works inside the
interpreter that lcpythonscript boots.
"""

from .errors import (
    LcError,
    LcGuiNotAvailable,
    LcNotFoundError,
    LcOperationError,
    LcPathDenied,
    LcPersistenceNotAvailable,
    LcSerializationError,
    LcUnsupportedEntity,
)
from .schema import manifest

__all__ = [
    "LcError",
    "LcGuiNotAvailable",
    "LcNotFoundError",
    "LcOperationError",
    "LcPathDenied",
    "LcPersistenceNotAvailable",
    "LcSerializationError",
    "LcUnsupportedEntity",
    "manifest",
]
