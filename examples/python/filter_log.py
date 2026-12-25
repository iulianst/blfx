"""Copies the CAN and CAN FD frames of one channel into a new file, moved to
channel 9.

Usage: python filter_log.py <log.blf> <new.blf> <channel>
"""

import sys

import blfx


def main(source, target, channel):
    written = 0
    with blfx.Reader(source, types=[blfx.CanMessage2, blfx.CanFdMessage64], channels=channel) as log, \
            blfx.Writer(target, like=log.info, overwrite=True) as out:  # like: the same start time
        for frame in log:
            out.write(frame.replace(channel=9))  # out.write(frame) would copy it byte for byte
            written += 1
    print(f"wrote {written} frames")


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit("usage: filter_log.py <log.blf> <new.blf> <channel>")
    main(sys.argv[1], sys.argv[2], int(sys.argv[3]))
