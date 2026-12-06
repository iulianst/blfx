#!/usr/bin/env python3
"""Stage and pack a blfx release archive from an install tree (stdlib only).

Input: the install prefix <stage>/blfx-<version> that archive_configure.py
filled, and the build directory it came from. The script:

- copies the repository's LICENSE to the archive's top directory (the
  install already holds it, and the vendored zlib's licence, under
  share/licenses/blfx/; both must be there);
- writes a README.md stating the version, OS, compiler and its version,
  the glibc version (Linux), the C++ standard, the MSVC runtime (Windows),
  that the library is static only with the vendored zlib built with
  Z_PREFIX, the C interface header and how to find the package;
- packs <stage>/blfx-<version> as blfx-<version>-windows-x64-msvc-md.zip or
  blfx-<version>-linux-x86_64-gcc<major>.tar.gz into the output directory.

Every value is read, never guessed: the compiler id and version from the
build's one CMakeFiles/<cmake version>/CMakeCXXCompiler.cmake (the id must
be MSVC on Windows and GNU on Linux), glibc from the C library itself, the
licence from beside this script's repository.

Usage: stage_archive.py --os linux|windows --out <dir> <stage> <version> <build dir>
Prints the compiler major and the archive path, and appends `archive=`,
`name=` and `compiler_major=` to $GITHUB_OUTPUT when set. Exit 0, 1 on a
refusal, 2 on a usage error.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import sys
from pathlib import Path
from typing import Dict, List, Optional

REPO = Path(__file__).resolve().parents[1]
VERSION_RE = re.compile(r"\d+\.\d+\.\d+")
EXPECTED_ID = {"linux": "GNU", "windows": "MSVC"}
LICENCE_DIR = "share/licenses/blfx"


class StageError(Exception):
    pass


def compiler(build: Path) -> Dict[str, str]:
    found = sorted(build.glob("CMakeFiles/*/CMakeCXXCompiler.cmake"))
    if len(found) != 1:
        raise StageError(f"expected one CMakeFiles/<version>/CMakeCXXCompiler.cmake in {build}, "
                         f"found {len(found)}")
    text = found[0].read_text(encoding="utf-8", errors="replace")
    vals = {}
    for key in ("CMAKE_CXX_COMPILER_ID", "CMAKE_CXX_COMPILER_VERSION"):
        m = re.search(r'^set\(' + key + r' "([^"]*)"\)', text, re.M)
        if not m or not m.group(1):
            raise StageError(f"{found[0]} does not set {key}")
        vals[key] = m.group(1)
    major = re.match(r"(\d+)\.", vals["CMAKE_CXX_COMPILER_VERSION"])
    if not major:
        raise StageError(f"unreadable compiler version {vals['CMAKE_CXX_COMPILER_VERSION']!r}")
    return {"id": vals["CMAKE_CXX_COMPILER_ID"], "version": vals["CMAKE_CXX_COMPILER_VERSION"],
            "major": major.group(1)}


def glibc_version() -> str:
    try:
        v = os.confstr("CS_GNU_LIBC_VERSION")
    except (AttributeError, ValueError, OSError):
        v = None
    if not v or not v.startswith("glibc "):
        raise StageError("cannot read the glibc version (os.confstr CS_GNU_LIBC_VERSION)")
    return v.split(" ", 1)[1]


def archive_name(os_: str, version: str, comp: Dict[str, str]) -> str:
    if os_ == "windows":
        return f"blfx-{version}-windows-x64-msvc-md.zip"
    return f"blfx-{version}-linux-x86_64-gcc{comp['major']}.tar.gz"


def readme(os_: str, version: str, comp: Dict[str, str], glibc: Optional[str]) -> str:
    abi_extra = "" if os_ == "windows" else ", and a glibc at least as new"
    if os_ == "windows":
        platform = (f"- OS: Windows x64\n- Compiler: MSVC {comp['version']}\n"
                    "- MSVC runtime: /MD (MultiThreadedDLL); link the consumer with /MD too.\n")
    else:
        platform = (f"- OS: Linux x86_64\n- Compiler: GCC {comp['version']}\n- glibc: {glibc}\n")
    return (
        f"# blfx {version}\n\n"
        "A C++20 library that reads and writes Vector BLF log files, with a\n"
        "binlog-compatible C interface. Licensed under the Apache License 2.0\n"
        "(LICENSE).\n\n"
        "## This archive\n\n"
        f"- Version: {version}\n"
        f"{platform}"
        "- C++ standard: C++20 or newer is required to use the C++ interface.\n"
        "- Library: static only (no shared library is included).\n"
        "- zlib: the vendored zlib is built in, with Z_PREFIX (its symbols carry\n"
        "  a z_ prefix and cannot clash with another zlib the program links).\n"
        f"  Its licence is {LICENCE_DIR}/zlib-LICENSE; blfx's own is\n"
        f"  {LICENCE_DIR}/LICENSE.\n"
        "- C interface: include <blfx/binlog_compat.h>.\n"
        "- Experimental 32-bit Windows builds are not included.\n\n"
        "A static C++ library is ABI-safe only with a compatible toolchain: use\n"
        f"the compiler named above{abi_extra}.\n\n"
        "## Use from CMake\n\n"
        "```cmake\n"
        "find_package(blfx CONFIG REQUIRED)\n"
        "target_link_libraries(your_target PRIVATE blfx::blfx)\n"
        "```\n\n"
        f"Configure with `-DCMAKE_PREFIX_PATH=<this directory>/blfx-{version}`.\n"
    )


def stage(os_: str, out: Path, stage_dir: Path, version: str, build: Path,
          licence: Path = REPO / "LICENSE", glibc: Optional[str] = None) -> Dict[str, str]:
    if os_ not in EXPECTED_ID:
        raise StageError(f"unknown OS {os_!r}")
    if not VERSION_RE.fullmatch(version):
        raise StageError(f"version must be X.Y.Z, got {version!r}")
    top = f"blfx-{version}"
    prefix = stage_dir / top
    if not prefix.is_dir():
        raise StageError(f"{prefix} is not a directory (no install there)")
    entries = sorted(p.name for p in stage_dir.iterdir())
    if entries != [top]:
        raise StageError(f"{stage_dir} must hold only {top}, holds {entries}")
    comp = compiler(build)
    if comp["id"] != EXPECTED_ID[os_]:
        raise StageError(f"the build's C++ compiler is {comp['id']}, {EXPECTED_ID[os_]} is required on {os_}")
    if not licence.is_file():
        raise StageError(f"{licence} is missing")
    for name in ("LICENSE", "zlib-LICENSE"):
        if not (prefix / LICENCE_DIR / name).is_file():
            raise StageError(f"the install holds no {LICENCE_DIR}/{name}")
    if os_ == "linux" and glibc is None:
        glibc = glibc_version()
    shutil.copyfile(licence, prefix / "LICENSE")
    (prefix / "README.md").write_bytes(readme(os_, version, comp, glibc).encode("utf-8"))
    name = archive_name(os_, version, comp)
    out.mkdir(parents=True, exist_ok=True)
    fmt, ext = ("zip", ".zip") if os_ == "windows" else ("gztar", ".tar.gz")
    base = out / name[: -len(ext)]
    path = shutil.make_archive(str(base), fmt, root_dir=str(stage_dir), base_dir=top)
    if Path(path).name != name:
        raise StageError(f"packed {path}, expected {name}")
    return {"archive": Path(path).as_posix(), "name": name, "compiler_major": comp["major"]}


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--os", required=True, choices=sorted(EXPECTED_ID), dest="os_")
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("stage", type=Path)
    ap.add_argument("version")
    ap.add_argument("build", type=Path)
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    try:
        res = stage(a.os_, a.out, a.stage, a.version, a.build)
    except (StageError, OSError) as e:
        print(f"::error::stage_archive: {e}")
        return 1
    print(f"compiler major: {res['compiler_major']}")
    print(f"archive: {res['archive']}")
    gh = os.environ.get("GITHUB_OUTPUT")
    if gh:
        with open(gh, "a", encoding="utf-8") as f:
            f.write("".join(f"{k}={v}\n" for k, v in res.items()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
