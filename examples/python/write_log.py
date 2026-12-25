"""Writes a small log, which the other examples read.

Usage: python write_log.py <new.blf>
"""

import struct
import sys
from datetime import datetime, timedelta, timezone

import blfx

MS = 1_000_000  # nanoseconds


def main(path):
    # What timestamp 0 stands for; the time zone is kept too.
    start = datetime(2026, 12, 15, 10, 0, tzinfo=timezone(timedelta(hours=1)))
    with blfx.Writer(path, measurement_start=start, overwrite=True) as out:
        out.set_comment_attribute("Location", "Test bench 3")
        out.write(blfx.AppText(timestamp_ns=0, text=b"engine started"))
        for i in range(10000):
            out.write(blfx.CanMessage2(timestamp_ns=(i + 1) * MS, channel=1 + i % 2, id=0x100 + i % 4,
                                       data=struct.pack("<I", i)))  # dlc becomes 4
            if i % 1000 == 0:
                out.write(blfx.CanFdMessage64(timestamp_ns=(i + 1) * MS + 500_000, channel=1, id=0x200,
                                              flags=1 << 12 | 1 << 13,  # FDF and BRS
                                              data=bytes([i // 1000]) + bytes(11)))  # dlc becomes 9
        # An object of a type blfx has no class for, given as its bytes:
        # "LOBJ", header size and version, object size, type 200, flags 2
        # (nanoseconds), two unused numbers, the timestamp, 4 bytes of content.
        out.write(blfx.Object.from_bytes(
            struct.pack("<4sHHIIIHHQ4x", b"LOBJ", 32, 1, 36, 200, 2, 0, 0, 10001 * MS)))
    print(f"{path}: {out.info.object_count} objects, {out.info.file_length} bytes")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: write_log.py <new.blf>")
    main(sys.argv[1])
