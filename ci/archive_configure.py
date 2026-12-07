#!/usr/bin/env python3
"""Configure, build and install the release archive build of blfx (stdlib).

The release archives are built from one fixed configuration per zlib
variant, kept here and never in workflow YAML: Ninja, Release, the
platform's release compiler (cl on Windows, gcc/g++ on Linux), a static
blfx with its C interface, warnings as errors, C++20, and every test, fuzz
target, local-only check and differential test switched off explicitly.
The install directory for libraries is pinned to `lib`. On Windows the
MSVC runtime is CMake's default /MD, which the archive name states.

The variant (--zlib) picks the compression library built in, and nothing
else:
- zlib (the default): the vendored zlib, built with Z_PREFIX, so the
  archive needs no zlib of its own and clashes with none; zlib-ng off.
- zlib-ng: the vendored zlib-ng through its native API (zng_ names); the
  vendored zlib off.

No vcpkg is used: no toolchain file is passed, and VCPKG_ROOT and
CMAKE_TOOLCHAIN_FILE (which CMake reads from the environment as a default)
are removed from the child processes' environment, so a runner variable
cannot bring a vcpkg build into a release archive.

Usage: archive_configure.py [--zlib zlib|zlib-ng] <linux|windows> <source dir> <build dir> <install prefix>
Exit 0 when configure, build and install succeed; the failing step's exit
code otherwise; 2 on a usage error.
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Mapping, Optional

DROPPED_ENV = ("VCPKG_ROOT", "CMAKE_TOOLCHAIN_FILE")
COMPILERS = {"windows": ("cl", "cl"), "linux": ("gcc", "g++")}
ZLIB_SWITCHES = {
    "zlib": ["-DBLFX_USE_VENDORED_ZLIB=ON", "-DBLFX_USE_VENDORED_ZLIB_NG=OFF"],
    "zlib-ng": ["-DBLFX_USE_VENDORED_ZLIB=OFF", "-DBLFX_USE_VENDORED_ZLIB_NG=ON"],
}
USAGE = "usage: archive_configure.py [--zlib zlib|zlib-ng] <linux|windows> <source dir> <build dir> <install prefix>"


def configure_args(os_: str, src: Path, build: Path, zlib: str = "zlib") -> List[str]:
    if os_ not in COMPILERS:
        raise ValueError(f"unknown OS {os_!r}")
    if zlib not in ZLIB_SWITCHES:
        raise ValueError(f"unknown zlib variant {zlib!r}")
    cc, cxx = COMPILERS[os_]
    return ["cmake", "-S", str(src), "-B", str(build), "-G", "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            f"-DCMAKE_C_COMPILER={cc}", f"-DCMAKE_CXX_COMPILER={cxx}",
            "-DBLFX_BUILD_SHARED=OFF", "-DBLFX_WITH_C_ABI=ON", *ZLIB_SWITCHES[zlib],
            "-DBLFX_WARNINGS_AS_ERRORS=ON", "-DBLFX_CXX_STANDARD=20",
            "-DBUILD_TESTING=OFF", "-DBLFX_BUILD_FUZZERS=OFF", "-DBLFX_ORACLE_TESTS=OFF",
            "-DBLFX_REALFILE_TESTS=OFF",
            "-DCMAKE_INSTALL_LIBDIR=lib"]


def child_env(environ: Optional[Mapping[str, str]] = None) -> Dict[str, str]:
    env = dict(os.environ if environ is None else environ)
    for name in list(env):
        if name.upper() in DROPPED_ENV:
            del env[name]
    return env


def commands(os_: str, src: Path, build: Path, prefix: Path, zlib: str = "zlib") -> List[List[str]]:
    return [configure_args(os_, src, build, zlib),
            ["cmake", "--build", str(build)],
            ["cmake", "--install", str(build), "--prefix", str(prefix)]]


class _Parser(argparse.ArgumentParser):
    def error(self, message: str) -> None:  # usage errors exit 2 with one line
        print(USAGE, file=sys.stderr)
        print(f"archive_configure: {message}", file=sys.stderr)
        raise SystemExit(2)


def main(argv: Optional[List[str]] = None) -> int:
    ap = _Parser(add_help=False, usage=USAGE, allow_abbrev=False)
    ap.add_argument("--zlib", choices=sorted(ZLIB_SWITCHES), default="zlib")
    ap.add_argument("os_", choices=sorted(COMPILERS))
    ap.add_argument("src", type=Path)
    ap.add_argument("build", type=Path)
    ap.add_argument("prefix", type=Path)
    try:
        a = ap.parse_args(sys.argv[1:] if argv is None else argv)
    except SystemExit as e:
        return 2 if e.code else 0
    if not (a.src / "CMakeLists.txt").is_file():
        print(f"archive_configure: {a.src} holds no CMakeLists.txt", file=sys.stderr)
        return 2
    env = child_env()
    print(f"archive_configure: zlib variant {a.zlib}", flush=True)
    for cmd in commands(a.os_, a.src.resolve(), a.build.resolve(), a.prefix.resolve(), a.zlib):
        print("archive_configure: " + " ".join(cmd), flush=True)
        rc = subprocess.run(cmd, env=env, stdin=subprocess.DEVNULL).returncode
        if rc != 0:
            print(f"::error::archive_configure: {cmd[0]} {cmd[1]} failed (exit {rc})")
            return rc
    return 0


if __name__ == "__main__":
    sys.exit(main())
