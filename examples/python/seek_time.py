"""Reads one time window of a log, without reading what lies before it.

Usage: python seek_time.py <log.blf> <from seconds> <to seconds>
"""

import sys

import blfx


def window(log, start_ns, end_ns):
    """The objects from start_ns up to end_ns, of a log in ascending time order."""
    if not log.seek_time(start_ns):
        return
    for obj in log:
        if obj.timestamp_ns is None:
            continue
        if obj.timestamp_ns >= end_ns:
            return
        yield obj


def main(path, start, end):
    with blfx.Reader(path, types=blfx.CanMessage2, channels=2) as log:
        print("seek index in the file:", log.tail.index_decoded)
        times = [obj.timestamp_ns for obj in window(log, int(start * 1e9), int(end * 1e9))]
    if times:
        print(f"{len(times)} frames on channel 2, first {times[0] / 1e9:.6f} s, last {times[-1] / 1e9:.6f} s")
    else:
        print("nothing in that window")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit("usage: seek_time.py <log.blf> <from seconds> <to seconds>")
    main(sys.argv[1], float(sys.argv[2]), float(sys.argv[3]))
