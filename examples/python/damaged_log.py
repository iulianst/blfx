"""Damages copies of a log in two ways and reads what is left.

Usage: python damaged_log.py <log.blf>
"""

import sys
import tempfile
from pathlib import Path

import blfx


def read_all(what, path, recover):
    print(f"{what}, recover={recover}")
    objects = 0
    with blfx.Reader(path, recover=recover) as log:
        while True:  # a for loop would end at the first error
            try:
                obj = next(log, None)
            except blfx.BlfError as error:
                print(f"  after {objects} objects: {error.code.name}: {error}")
                continue  # recover=False: the next call says "end"
            if obj is None:
                break
            objects += 1
    print(f"  {objects} objects read")


def main(path):
    whole = Path(path).read_bytes()
    with tempfile.TemporaryDirectory() as folder:
        cut = Path(folder, "cut.blf")
        cut.write_bytes(whole[:len(whole) * 6 // 10])
        read_all("cut off at 60%", cut, recover=False)

        broken = Path(folder, "broken.blf")
        half = len(whole) // 2
        broken.write_bytes(whole[:half] + b"\xff" * 16 + whole[half + 16:])
        read_all("16 bytes overwritten", broken, recover=False)
        read_all("16 bytes overwritten", broken, recover=True)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: damaged_log.py <log.blf>")
    main(sys.argv[1])
