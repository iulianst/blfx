#!/usr/bin/env python3
"""Read blfx's version from the root CMakeLists.txt (stdlib only).

The version has one source: the VERSION of the one `project(blfx ...)` call.
Release archives and their names take it from there, never from a tag or an
input alone. A file with no project() call, more than one, or one without
a three-part VERSION is refused. With --expect=X.Y.Z (a non-empty value) the
file's version must equal it, so a build asked for one version cannot
package another; --expect= with an empty value means no expectation.
Workflows pass the joined form: PowerShell may drop an empty argument, and
`--expect` would then swallow the file name.

Usage: project_version.py [--expect=X.Y.Z] <CMakeLists.txt>
Prints `version=X.Y.Z` (and appends it to $GITHUB_OUTPUT when set).
Exit 0, 1 on a refusal, 2 on a usage error.
"""

from __future__ import annotations

import argparse
import os
import re
import sys
from pathlib import Path
from typing import List, Optional

# CMake command names are case-insensitive; arguments may span lines.
_PROJECT_CALL = re.compile(r"(?i)(?<![A-Za-z0-9_])project\s*\(")
_BLFX_VERSION = re.compile(r"(?i)project\s*\(\s*blfx\s+VERSION\s+(\d+\.\d+\.\d+)(?=[\s)])")
_VERSION = re.compile(r"\d+\.\d+\.\d+")


class VersionError(Exception):
    pass


def _strip_comments(text: str) -> str:
    """Drop `#` line comments, `#[[ ]]` bracket comments and the contents of
    quoted arguments (a quoted `project(` is text, not a call); enough for a
    CMakeLists.txt's project() line."""
    out: List[str] = []
    i, n = 0, len(text)
    quote = False
    while i < n:
        c = text[i]
        if quote:
            if c == "\\" and i + 1 < n:
                i += 2
                continue
            if c == '"':
                quote = False
                out.append(c)
            i += 1
            continue
        if c == '"':
            quote = True
            out.append(c)
            i += 1
            continue
        if c == "#":
            m = re.match(r"#\[(=*)\[", text[i:])
            if m:
                close = "]" + m.group(1) + "]"
                j = text.find(close, i + m.end())
                i = n if j < 0 else j + len(close)
                continue
            j = text.find("\n", i)
            i = n if j < 0 else j
            continue
        out.append(c)
        i += 1
    return "".join(out)


def read_version(text: str) -> str:
    code = _strip_comments(text)
    calls = _PROJECT_CALL.findall(code)
    if not calls:
        raise VersionError("no project() call")
    if len(calls) > 1:
        raise VersionError(f"{len(calls)} project() calls; exactly one is expected")
    m = _BLFX_VERSION.search(code)
    if not m:
        raise VersionError("the project() call is not `project(blfx VERSION X.Y.Z ...)`")
    return m.group(1)


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--expect", default="")
    ap.add_argument("cmakelists", type=Path)
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    if a.expect and not _VERSION.fullmatch(a.expect):
        print(f"project_version: --expect must be X.Y.Z, got {a.expect!r}", file=sys.stderr)
        return 2
    try:
        version = read_version(a.cmakelists.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, VersionError) as e:
        print(f"::error::project_version: {a.cmakelists}: {e}")
        return 1
    if a.expect and a.expect != version:
        print(f"::error::project_version: {a.cmakelists} says {version}, {a.expect} was asked for")
        return 1
    line = f"version={version}\n"
    sys.stdout.write(line)
    out = os.environ.get("GITHUB_OUTPUT")
    if out:
        with open(out, "a", encoding="utf-8") as f:
            f.write(line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
