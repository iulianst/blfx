"""Turns one signal of a log into NumPy arrays: the 32-bit counter in the first
four bytes of the CAN frames with id 0x101.

Usage: python columns_numpy.py <log.blf>   (needs NumPy)
"""

import sys

import blfx
import numpy as np


def main(path):
    times, values = [], []
    with blfx.Reader(path, types=blfx.CanMessage2) as log:
        for batch in log.columns():
            frames = batch[blfx.CanMessage2]
            wanted = np.asarray(frames["id"]) == 0x101     # no copy
            data = np.asarray(frames["data"])              # uint8, one row of 8 bytes per frame
            times.append(np.asarray(frames.timestamp_ns)[wanted])
            values.append(data[wanted, :4].copy().view("<u4").ravel())
    t = np.concatenate(times) if times else np.empty(0, "u8")
    v = np.concatenate(values) if values else np.empty(0, "u4")
    print(f"{len(v)} values, dtypes {t.dtype} and {v.dtype}")
    print("times (ms):", (t[:4] / 1e6).tolist())
    print("counter:   ", v[:4].tolist())


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: columns_numpy.py <log.blf>")
    main(sys.argv[1])
