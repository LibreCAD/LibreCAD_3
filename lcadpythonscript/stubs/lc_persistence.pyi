from typing import Any

class File:
    class Type:
        LIBDXFRW_DXF_R12: Any
        LIBDXFRW_DXF_R14: Any
        LIBDXFRW_DXF_R2000: Any
        LIBDXFRW_DXF_R2004: Any
        LIBDXFRW_DXF_R2007: Any
        LIBDXFRW_DXF_R2010: Any
        LIBDXFRW_DXF_R2013: Any
    class Library:
        LIBDXFRW: Any
        LIBOPENCAD: Any
    @staticmethod
    def open(document: Any, path: str, library: Any) -> Any: ...
    @staticmethod
    def importFile(document: Any, path: str, library: Any) -> Any: ...
    @staticmethod
    def exportFile(document: Any, path: str, type: Any) -> Any: ...
    @staticmethod
    def save(document: Any, path: str, type: Any) -> bool: ...
