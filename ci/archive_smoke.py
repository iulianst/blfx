#!/usr/bin/env python3
"""Smoke-test a blfx release archive as a consumer would use it (stdlib).

The archive is extracted to a temporary directory, and the repository's
consumer project (tests/package) is configured against it from another
working directory with find_package(blfx CONFIG) and
CMAKE_PREFIX_PATH=<extracted>/blfx-<version>: Ninja, Release (the archive
holds only the Release configuration; on Windows a Debug consumer would mix
/MDd with the archive's /MD), the release compiler (cl on Windows, gcc/g++
on Linux), no toolchain file, and neither VCPKG_ROOT nor
CMAKE_TOOLCHAIN_FILE in the environment, so nothing but the archive can
satisfy the package. The consumer must find blfx in the extracted tree
(blfx_DIR is checked), build, and run with exit 0; it also checks that the
archive's version header says <version>, and, built with its C interface
part on, includes blfx/binlog_compat.h and calls one of its functions, so
the archive's library must link the C interface.

Both zlib variants are smoke-tested the same way (the zlib-ng archive
unpacks to the same top directory, blfx-<version>); --zlib only names the
variant in the log, so every archive job calls the script alike.

Usage: archive_smoke.py --os linux|windows [--zlib zlib|zlib-ng] <archive> <version>
Exit 0 when the consumer builds and runs, 1 otherwise, 2 on a usage error.
"""

from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path
from typing import Dict, List, Optional

REPO = Path(__file__).resolve().parents[1]
CONSUMER = REPO / "tests" / "package"
VERSION_RE = re.compile(r"\d+\.\d+\.\d+")
COMPILERS = {"windows": ("cl", "cl"), "linux": ("gcc", "g++")}
DROPPED_ENV = ("VCPKG_ROOT", "CMAKE_TOOLCHAIN_FILE")


class SmokeError(Exception):
    pass


def child_env(environ=None) -> Dict[str, str]:
    env = dict(os.environ if environ is None else environ)
    for name in list(env):
        if name.upper() in DROPPED_ENV:
            del env[name]
    return env


def extract(archive: Path, dest: Path) -> None:
    name = archive.name
    if name.endswith(".zip"):
        with zipfile.ZipFile(archive) as zf:
            for zi in zf.infolist():
                _check_member(zi.filename)
            zf.extractall(dest)
    elif name.endswith(".tar.gz"):
        with tarfile.open(archive, "r:gz") as tf:
            members = tf.getmembers()
            for m in members:
                _check_member(m.name)
                if not (m.isfile() or m.isdir()):
                    raise SmokeError(f"{archive}: {m.name} is not a regular file or directory")
            if hasattr(tarfile, "data_filter"):
                tf.extractall(dest, members=members, filter="data")
            else:
                tf.extractall(dest, members=members)
    else:
        raise SmokeError(f"{archive}: not a .zip or .tar.gz archive")


def _check_member(name: str) -> None:
    parts = name.replace("\\", "/").split("/")
    if name.startswith(("/", "\\")) or re.match(r"[A-Za-z]:", name) or ".." in parts:
        raise SmokeError(f"unsafe member name {name!r}")


def configure_args(os_: str, build: Path, prefix: Path, version: str, extra: List[str]) -> List[str]:
    cc, cxx = COMPILERS[os_]
    return ["cmake", "-S", str(CONSUMER), "-B", str(build), "-G", "Ninja",
            "-DCMAKE_BUILD_TYPE=Release",
            f"-DCMAKE_C_COMPILER={cc}", f"-DCMAKE_CXX_COMPILER={cxx}",
            f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}",
            "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF", "-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF",
            f"-DBLFX_EXPECTED_VERSION={version}",
            # Release archives always hold the C interface: the consumer
            # includes its header and calls into it.
            "-DBLFX_CONSUMER_C_ABI=ON", *extra]


def found_dir(cache: Path) -> Optional[str]:
    m = re.search(r"^blfx_DIR:PATH=(.*)$", cache.read_text(encoding="utf-8", errors="replace"), re.M)
    return m.group(1).strip() if m else None


def _run(cmd: List[str], cwd: Path, env: Dict[str, str]) -> None:
    print("archive_smoke: " + " ".join(cmd), flush=True)
    rc = subprocess.run(cmd, cwd=cwd, env=env, stdin=subprocess.DEVNULL).returncode
    if rc != 0:
        raise SmokeError(f"{Path(cmd[0]).name} {cmd[1] if len(cmd) > 1 else ''} failed (exit {rc})")


def smoke(os_: str, archive: Path, version: str, extra: Optional[List[str]] = None) -> None:
    if not VERSION_RE.fullmatch(version):
        raise SmokeError(f"version must be X.Y.Z, got {version!r}")
    if not archive.is_file():
        raise SmokeError(f"{archive} is not a file")
    tmp = Path(tempfile.mkdtemp(prefix="blfx-smoke-"))
    try:
        ext = tmp / "extract"
        ext.mkdir()
        extract(archive, ext)
        prefix = ext / f"blfx-{version}"
        if not prefix.is_dir():
            raise SmokeError(f"the archive holds no top directory blfx-{version}")
        work = tmp / "work"   # a working directory that is neither the source nor the build
        work.mkdir()
        build = tmp / "build"
        env = child_env()
        _run(configure_args(os_, build, prefix, version, extra or []), work, env)
        got = found_dir(build / "CMakeCache.txt")
        want = (prefix / "lib" / "cmake" / "blfx").resolve()
        if got is None or Path(got).resolve() != want:
            raise SmokeError(f"the consumer found blfx at {got!r}, not in the extracted archive ({want})")
        _run(["cmake", "--build", str(build)], work, env)
        exe = build / "bin" / ("blfx_consumer.exe" if os_ == "windows" else "blfx_consumer")
        _run([str(exe)], work, env)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0], allow_abbrev=False)
    ap.add_argument("--os", required=True, choices=sorted(COMPILERS), dest="os_")
    ap.add_argument("--zlib", choices=("zlib", "zlib-ng"), default="zlib")
    ap.add_argument("archive", type=Path)
    ap.add_argument("version")
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        return 2 if e.code else 0
    print(f"archive_smoke: zlib variant {a.zlib}", flush=True)
    try:
        smoke(a.os_, a.archive.resolve(), a.version)
    except (SmokeError, OSError, tarfile.TarError, zipfile.BadZipFile) as e:
        print(f"::error::archive_smoke: {e}")
        return 1
    print("archive_smoke: the consumer built and ran against the archive")
    return 0


if __name__ == "__main__":
    sys.exit(main())
