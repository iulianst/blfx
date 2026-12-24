"""Reads BLF (Binary Logging Format) files.

    with blfx.Reader("log.blf", types=blfx.CanMessage2, channels=1) as log:
        for msg in log:
            print(msg.timestamp_ns, hex(msg.id), msg.valid_data.hex())
"""

from ._blfx import *  # noqa: F403
from ._blfx import __version__  # noqa: F401
