"""Prints what a file says about itself. Reads no object.

Usage: python file_info.py <log.blf>
"""

import sys
from datetime import datetime, timedelta, timezone

import blfx


def start_of(info):
    """The measurement start as a datetime, or None when the file has none."""
    t = info.measurement_start
    if t.year == 0:
        return None
    zone = info.time_zone and timezone(timedelta(minutes=info.time_zone.utc_offset_minutes))
    return datetime(t.year, t.month, t.day, t.hour, t.minute, t.second,
                    t.millisecond * 1000 + info.measurement_start_ns // 1000, tzinfo=zone)


def main(path):
    with blfx.Reader(path) as log:
        tail = log.tail  # first: it finishes the check info.tail reports
        info = log.info
        print("closed      ", info.closed)
        print("objects     ", info.object_count, "(as the writer counted them)")
        print("size        ", info.actual_file_size, "bytes,", info.uncompressed_size, "uncompressed")
        print("start       ", start_of(info))
        print("closing tail", info.tail.name)
        for attribute in tail.comment_attributes:
            print("attribute   ", attribute.name, "=", attribute.value)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: file_info.py <log.blf>")
    main(sys.argv[1])
