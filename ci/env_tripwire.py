#!/usr/bin/env python3
"""Refuse a CI job whose environment exposes what a blfx job must never see
(stdlib only, fails closed).

blfx's runner registrations share their OS accounts with another project's,
and those accounts can read the licensed binlog SDK. Nothing in a blfx job
may point at it, at the optional oracle library or at real logs, and no
runner may preset VCPKG_ROOT (CI provisions vcpkg per pinned commit and
passes its root to the configure step only). So the job fails when any of
these variables is set to a non-empty value:

    FRAMESIFT_BINLOG_DIR   the binlog SDK of the other project's runners
    BLFX_ORACLE_LIBRARY    the licensed library the local oracle test loads
    BLFX_REALFILE_DIR      real logs (confidential data)
    VCPKG_ROOT             a vcpkg root preset by the runner registration

Only the variable's name is printed, never its value: the values are local
paths of confidential data or of the vendor SDK. The fix is in the runner
registration's .env, not in the workflow.

Usage: env_tripwire.py   (exit 0 clean, 1 when a variable is set)
"""

from __future__ import annotations

import os
import sys

NAMES = ("FRAMESIFT_BINLOG_DIR", "BLFX_ORACLE_LIBRARY", "BLFX_REALFILE_DIR", "VCPKG_ROOT")


def exposed(environ=None) -> list:
    env = os.environ if environ is None else environ
    return [n for n in NAMES if env.get(n, "") != ""]


def main() -> int:
    bad = exposed()
    for name in bad:
        print(f"::error::{name} is set in this job's environment; the runner registration must not set it")
    if not bad:
        print("env tripwire: none of " + ", ".join(NAMES) + " is set")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
