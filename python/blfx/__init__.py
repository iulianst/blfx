"""Reads and writes BLF (Binary Logging Format) files.

    with blfx.Reader("log.blf", types=blfx.CanMessage2, channels=1) as log:
        for msg in log:
            print(msg.timestamp_ns, hex(msg.id), msg.valid_data.hex())

    with blfx.Writer("new.blf") as out:
        out.write(blfx.CanMessage2(timestamp_ns=1000, channel=1, id=0x123, data=b"\\x01\\x02"))
"""

from ._blfx import *  # noqa: F403
from ._blfx import __version__  # noqa: F401
