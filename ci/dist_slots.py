#!/usr/bin/env python3
"""Check that a release's dist directory holds exactly its four archives
(stdlib only).

A release ships one archive per platform and zlib variant, named by
ci/stage_archive.py:

  blfx-<version>-windows-x64-msvc-md.zip
  blfx-<version>-linux-x86_64-gcc<major>.tar.gz
  blfx-<version>-windows-x64-msvc-md-zlib-ng.zip
  blfx-<version>-linux-x86_64-gcc<major>-zlib-ng.tar.gz

The directory must hold exactly these four slots, each filled by one
regular file, and nothing else: no second Linux archive built with another
GCC, no archive of another version, no subdirectory, no link. Each name
matches one slot's pattern in full, so a zlib-ng name never fills a zlib
slot. The
checksums and the release assets are made from this directory, so anything
extra would be published.

Usage: dist_slots.py --version X.Y.Z <dist dir>
Prints one `name` line per archive. Exit 0 when the set is exact, 1 with
one `::error::` line per finding, 2 on a usage error.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path
from typing import List, Optional, Tuple

_VERSION = re.compile(r"\d+\.\d+\.\d+")


def slots(version: str) -> List[Tuple[str, "re.Pattern[str]"]]:
    v = re.escape(version)
    return [
        ("windows", re.compile(rf"blfx-{v}-windows-x64-msvc-md\.zip")),
        ("linux", re.compile(rf"blfx-{v}-linux-x86_64-gcc[0-9]+\.tar\.gz")),
        ("windows zlib-ng", re.compile(rf"blfx-{v}-windows-x64-msvc-md-zlib-ng\.zip")),
        ("linux zlib-ng", re.compile(rf"blfx-{v}-linux-x86_64-gcc[0-9]+-zlib-ng\.tar\.gz")),
    ]


def check(dist: Path, version: str) -> Tuple[List[str], List[str]]:
    """(findings, archive names in slot order)."""
    findings: List[str] = []
    try:
        entries = sorted(dist.iterdir(), key=lambda p: p.name)
    except OSError as e:
        return [f"{dist}: cannot be listed ({e.__class__.__name__})"], []
    filled = {name: [] for name, _ in slots(version)}
    for p in entries:
        slot = next((name for name, rx in slots(version) if rx.fullmatch(p.name)), None)
        if slot is None:
            findings.append(f"{p.name!r} is not one of the release's four archives")
            continue
        if p.is_symlink() or not p.is_file():
            findings.append(f"{p.name!r} is not a regular file")
            continue
        filled[slot].append(p.name)
    names: List[str] = []
    for slot, got in filled.items():
        if not got:
            findings.append(f"no {slot} archive")
        elif len(got) > 1:
            findings.append(f"{len(got)} {slot} archives ({', '.join(repr(g) for g in got)}); exactly one is expected")
        else:
            names.append(got[0])
    return findings, names


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--version", required=True)
    ap.add_argument("dist", type=Path)
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    if not _VERSION.fullmatch(a.version):
        print(f"dist_slots: --version must be X.Y.Z, got {a.version!r}", file=sys.stderr)
        return 2
    findings, names = check(a.dist, a.version)
    for f in findings:
        print("::error::dist_slots: " + f)
    if findings:
        return 1
    for n in names:
        print(n)
    return 0


if __name__ == "__main__":
    sys.exit(main())
