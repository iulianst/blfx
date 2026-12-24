from __future__ import annotations

import os
from enum import IntEnum, IntFlag
from types import TracebackType
from typing import Any, Dict, Iterable, Optional, Tuple, Type, Union, final

from _typeshed import structseq
from typing_extensions import Buffer

__version__: str


class BlfError(Exception):
    """What blfx found wrong with a file, or an I/O error."""

    code: ErrorCode
    message: str
    file_offset: Optional[int]
    stream_offset: Optional[int]
    object_index: Optional[int]
    index_relative: bool


class Object(Buffer):
    """An object read from a BLF file, holding its own copy of its bytes."""

    @property
    def type(self) -> Union[ObjectType, int]: ...
    @property
    def timestamp_ns(self) -> Optional[int]: ...
    @property
    def header(self) -> ObjectHeader: ...
    @property
    def anomalies(self) -> ObjectFlags: ...
    @property
    def channel(self) -> Optional[int]: ...
    @property
    def body(self) -> bytes: ...
    def to_dict(self) -> Dict[str, Any]: ...
    def __buffer__(self, flags: int, /) -> memoryview: ...


_OneType = Union[Type[Object], ObjectType, int]


@final
class Reader:
    """Opens a BLF file; iterating returns its objects in file order."""

    def __new__(
        cls,
        path: Union[str, bytes, os.PathLike[str], os.PathLike[bytes]],
        *,
        types: Union[_OneType, Iterable[_OneType], None] = None,
        channels: Union[int, Iterable[int], None] = None,
        recover: bool = False,
        return_tail_objects: bool = False,
        max_object_size: int = 67108864,
        max_container_payload: int = 16777216,
    ) -> Reader: ...
    def __iter__(self) -> Reader: ...
    def __next__(self) -> Object: ...
    def __enter__(self) -> Reader: ...
    def __exit__(
        self,
        exc_type: Optional[Type[BaseException]],
        exc: Optional[BaseException],
        tb: Optional[TracebackType],
        /,
    ) -> None: ...
    def seek_time(self, ns: int, *, exact: bool = False) -> bool:
        """Moves to the first object at or after ns; False when there is none.

        types and channels play no part. With recover=True, damage the seek
        passes over is not reported.
        """
    def rewind(self) -> None: ...
    def close(self) -> None: ...
    @property
    def closed(self) -> bool: ...
    @property
    def info(self) -> FileInfo: ...
    @property
    def tail(self) -> TailInfo: ...


@final
class CommentAttribute(structseq[Any], Tuple[str, str, int, bool, bytes, bytes]):
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> str: ...
    @property
    def width(self) -> int: ...
    @property
    def malformed(self) -> bool: ...
    @property
    def name_bytes(self) -> bytes: ...
    @property
    def value_bytes(self) -> bytes: ...


@final
class TailInfo(structseq[Any], Tuple[Tuple[Object, ...], Tuple[CommentAttribute, ...], bool, bool]):
    @property
    def objects(self) -> Tuple[Object, ...]: ...
    @property
    def comment_attributes(self) -> Tuple[CommentAttribute, ...]: ...
    @property
    def index_decoded(self) -> bool: ...
    @property
    def metadata_index_decoded(self) -> bool: ...
