from __future__ import annotations

import os
from datetime import datetime
from enum import IntEnum, IntFlag
from types import TracebackType
from typing import Any, Dict, Iterable, Iterator, List, Optional, Tuple, Type, TypedDict, Union, final

from _typeshed import structseq
from typing_extensions import Buffer, Self, Unpack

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
    """An object of a BLF file, holding its own copy of its bytes."""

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
    @classmethod
    def from_bytes(cls, data: Buffer, /) -> Self:
        """The object these bytes are, of the class of its type."""
    def replace(self, *, timestamp_ns: int = ...) -> Self:
        """A copy with these members changed."""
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
    def read(self, *, max_objects: int = 4096, max_bytes: int = 16777216) -> List[Object]:
        """The next objects; only an empty list means the end."""
    def columns(self, *, max_rows: int = 65536, max_bytes: int = 16777216) -> ColumnReader:
        """Reads on in batches of columns."""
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
    def info(self) -> FileInfo:
        """The file's statistics header and what was read so far.

        Its tail is provisional when VALID or FINAL_CONTAINER_MISSING: it is
        final once Reader.tail or seek_time() was used without an error, or
        the file was read to its end. After an error while reading,
        use Reader.tail to be sure.
        """
    @property
    def tail(self) -> TailInfo:
        """The closing tail; raises BlfError if the file cannot be read."""


@final
class Writer:
    """Writes a BLF file."""

    def __new__(
        cls,
        path: Union[str, bytes, os.PathLike[str], os.PathLike[bytes]],
        *,
        overwrite: bool = False,
        like: Optional[FileInfo] = None,
        compression_level: int = 6,
        measurement_start: Union[datetime, SystemTime, Tuple[int, ...], Dict[str, int], None] = None,
        measurement_start_ns: int = 0,
        time_zone: Union[TimeZoneInfo, Tuple[int, bool], Dict[str, int], None] = None,
        application_id: int = 0,
        application_major: int = 0,
        application_minor: int = 0,
        application_build: int = 0,
    ) -> Writer: ...
    def write(self, object: Object, /) -> None:
        """Writes an object, new or read from a file, byte for byte."""
    def set_comment_attribute(self, name: str, value: str, /) -> None:
        """Sets a text of the file, which Reader.tail shows."""
    def flush(self) -> None:
        """Puts everything written so far on the disk."""
    def close(self) -> None:
        """Writes what is left and marks the file as closed."""
    def __enter__(self) -> Writer: ...
    def __exit__(
        self,
        exc_type: Optional[Type[BaseException]],
        exc: Optional[BaseException],
        tb: Optional[TracebackType],
        /,
    ) -> None: ...
    @property
    def closed(self) -> bool: ...
    @property
    def info(self) -> FileInfo: ...


@final
class ColumnReader:
    """Reads the objects of a Reader in batches of columns."""

    def __iter__(self) -> ColumnReader: ...
    def __next__(self) -> Batch: ...


@final
class Batch:
    """Objects read together; iterating gives the tables that have rows."""

    @property
    def rows(self) -> int: ...
    @property
    def others(self) -> Tuple[Object, ...]: ...
    @property
    def others_index(self) -> Column: ...
    def __getitem__(self, cls: Type[Object], /) -> Table: ...
    def __contains__(self, cls: object, /) -> bool: ...
    def __iter__(self) -> Iterator[Table]: ...
    def __len__(self) -> int: ...
    def __bool__(self) -> bool: ...


@final
class Table:
    """The objects of one class in a Batch, a row each."""

    @property
    def name(self) -> str: ...
    @property
    def names(self) -> Tuple[str, ...]: ...
    @property
    def failed(self) -> int: ...
    @property
    def index(self) -> Column: ...
    @property
    def type(self) -> Column: ...
    @property
    def timestamp_ns(self) -> Column: ...
    @property
    def anomalies(self) -> Column: ...
    @property
    def channel(self) -> Optional[Column]: ...
    @property
    def id(self) -> Optional[Column]: ...
    @property
    def flags(self) -> Optional[Column]: ...
    @property
    def length(self) -> Optional[Column]: ...
    @property
    def payload(self) -> Optional[BlobColumn]: ...
    # A BlobColumn for a member of any length, a Column for every other.
    def __getitem__(self, name: str, /) -> Any: ...
    def __contains__(self, name: object, /) -> bool: ...
    def __len__(self) -> int: ...


@final
class Column(Buffer):
    """One value per row in one read-only block of memory."""

    @property
    def format(self) -> str: ...
    @property
    def valid(self) -> Column: ...
    def filled(self, value: Union[int, float] = ...) -> Column: ...
    def to_list(self) -> List[Any]: ...
    def __len__(self) -> int: ...
    def __buffer__(self, flags: int, /) -> memoryview: ...
    def __array__(self, dtype: Any = None, copy: Optional[bool] = None) -> Any: ...


@final
class BlobColumn:
    """One run of bytes per row, of any length."""

    @property
    def blob(self) -> Column: ...
    @property
    def offsets(self) -> Column: ...
    @property
    def valid(self) -> Column: ...
    def to_list(self) -> List[Any]: ...
    def __len__(self) -> int: ...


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


class _Header(TypedDict, total=False):
    timestamp_ns: int
    header: Union[ObjectHeader, Tuple[Any, ...], Dict[str, int]]
