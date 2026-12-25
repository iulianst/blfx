"""Counts the CAN frames of each identifier with columns, without NumPy.

Usage: python columns.py <log.blf>
"""

import sys
from collections import Counter

import blfx


def main(path):
    ids = Counter()
    fd_bytes = 0
    with blfx.Reader(path, types=[blfx.CanMessage2, blfx.CanFdMessage64]) as log:
        for batch in log.columns():
            can = batch[blfx.CanMessage2]
            ids.update(can.id.to_list())
            # None for an object too short to hold its length.
            fd_bytes += sum(n or 0 for n in batch[blfx.CanFdMessage64].length.to_list())
    for number, count in sorted(ids.items()):
        print(f"id {number:03x}: {count} frames")
    print(f"CAN FD: {fd_bytes} data bytes")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: columns.py <log.blf>")
    main(sys.argv[1])
