"""Builds small BLF files for the tests, from docs/format-notes.md."""

from __future__ import annotations

import struct
import zlib
from typing import Iterable, Sequence, Union

# Types followed by size % 4 pad bytes in the object stream (section 7).
PADDED = {6, 7, 8, 9, 32, 33, 65, 69, 71, 72, 76, 77, 78, 79, 80, 81, 83, 84, 85, 90, 92, 93, 96, 97, 102}


def obj(number: int, body: bytes = b"", ns: int = 0, *, flags: int = 2, version: int = 1, client: int = 0,
        object_version: int = 0) -> bytes:
    """One object: base header, common header of the version, body (sections 6, 9)."""
    if version == 2:
        common = struct.pack("<IBxHQQ", flags, 0, object_version, ns, 0)
    else:
        common = struct.pack("<IHHQ", flags, client, object_version, ns)
    head = 16 + len(common)
    return struct.pack("<4sHHII", b"LOBJ", head, version, head + len(body), number) + common + body


def can(channel: int = 1, can_id: int = 0x123, data: bytes = b"\x01\x02\x03", ns: int = 0) -> bytes:
    """A type 1 object (section 12.1)."""
    return obj(1, struct.pack("<HBBI8s", channel, 0, len(data), can_id, data), ns)


def container(payload: bytes, level: int = 0) -> bytes:
    """A log container and its padding (section 4)."""
    held = zlib.compress(payload, level) if level else payload
    size = 32 + len(held)
    return (struct.pack("<4sHHII", b"LOBJ", 16, 1, size, 10) +
            struct.pack("<HHIII", 2 if level else 0, 0, 0, len(payload), 0) + held + bytes(size % 4))


def stream(objects: Iterable[bytes]) -> bytes:
    return b"".join(o + bytes(len(o) % 4 if struct.unpack_from("<I", o, 12)[0] in PADDED else 0) for o in objects)


def file(containers: Union[bytes, Sequence[bytes]], tail: Sequence[bytes] = (), count: int = 0) -> bytes:
    """A closed file: the header (section 2), the containers, and the tail's two regions, if given."""
    data = containers if isinstance(containers, bytes) else b"".join(containers)
    regions = b"".join(tail)
    head = bytearray(144)
    struct.pack_into("<4sIIBBBB", head, 0, b"LOGG", 144, 5080000, 5, 0, 1, 2)
    struct.pack_into("<QQI", head, 0x10, 144 + len(data) + len(regions), 144, count)
    struct.pack_into("<8H", head, 0x28, 2026, 12, 4, 24, 10, 11, 12, 345)
    if tail:
        struct.pack_into("<QII", head, 0x48, 144 + len(data), len(tail[0]), len(regions) - len(tail[0]))
    return bytes(head) + data + regions


def comment_attribute(name: str, value: str) -> bytes:
    """A type 65 object of the final region: `name NUL value NUL` in UTF-16 (sections 14, 15)."""
    text = (name + "\0" + value + "\0").encode("utf-16-le")
    return obj(65, struct.pack("<IIII", 0, 0, len(text), 0) + text, flags=0)


def index(entries: Sequence[tuple] = ()) -> bytes:
    """A type 115 object of version 0: the seek index (section 15)."""
    n = len(entries)
    return obj(115, struct.pack("<14xHHHI", 8 + 24 * n, 8, 24, 1000) +
               b"".join(struct.pack("<QQII", ns, at, inner, 0) for ns, at, inner in entries))
