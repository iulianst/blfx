"""Reads a log object by object.

Usage: python read_log.py <log.blf>
"""

import sys
from collections import Counter

import blfx


def main(path):
    seen = Counter()
    with blfx.Reader(path) as log:
        for obj in log:
            seen[obj.type] += 1
            seconds = (obj.timestamp_ns or 0) / 1e9
            if isinstance(obj, blfx.CanMessage2):
                if seen[obj.type] <= 3:
                    print(f"{seconds:.6f} CAN    channel {obj.channel} id {obj.id:03x} data {obj.valid_data.hex()}")
            elif isinstance(obj, blfx.CanFdMessage64):
                if seen[obj.type] <= 1:
                    print(f"{seconds:.6f} CAN FD channel {obj.channel} id {obj.id:03x} data {obj.data.hex()}")
            elif isinstance(obj, blfx.AppText):
                print(f"{seconds:.6f} text   {obj.text.decode('latin-1')!r}")
            else:  # any other class, or a plain blfx.Object for a type without one
                print(f"{seconds:.6f} type {int(obj.type)}, body {obj.body.hex()}")
    for number, count in sorted(seen.items()):
        name = number.name if isinstance(number, blfx.ObjectType) else "(no name)"
        print(f"{int(number):4} {name:20} {count}")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: read_log.py <log.blf>")
    main(sys.argv[1])
