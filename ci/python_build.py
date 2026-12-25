#!/usr/bin/env python3
"""Build the Python package for a CI job: the sdist, then the wheel from that
sdist alone (stdlib only).

The compiler, CMake and Ninja are the runner's (ci/check_tools.py). Two
things a runner may lack are fetched, each pinned by its SHA-256, into the
output directory; nothing is installed on the runner:

- the Python build tools, exactly ci/python-build-requirements.txt, by pip
  with --require-hashes and wheels only, into a virtual environment;
- on Linux, when the interpreter has no Python.h, the headers of Ubuntu's
  libpython3.12-dev (HEADERS_URL, HEADERS_SHA256), unpacked by dpkg-deb -x.
  They fit exactly HEADERS_PYTHON; any other interpreter without headers is
  an error.

The build runs without pip's build isolation, so nothing else is fetched,
and without the caller's PYTHON*, PIP_*, SKBUILD_* and VCPKG_* variables.
The sdist may then hold only files git tracks here (submodules included)
and PKG-INFO, and none of the directories pyproject.toml leaves out.

Usage: python_build.py --out <new directory>
Exit 0 with <out>/dist/ holding one sdist and one wheel, 1 on a failure,
2 on a usage error.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import subprocess
import sys
import sysconfig
import tarfile
import urllib.request
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Set

REPO = Path(__file__).resolve().parents[1]
REQUIREMENTS = REPO / "ci" / "python-build-requirements.txt"
HEADERS_PYTHON = (3, 12, 3)
HEADERS_URL = ("https://launchpad.net/ubuntu/+archive/primary/+files/"
               "libpython3.12-dev_3.12.3-1ubuntu0.19_amd64.deb")
HEADERS_SHA256 = "a62aa289e3fdf2654fab72b10573cd05ba0a6a5bded9abdb9442fe87bddeb26f"
HEADERS_MAX = 64 << 20
LEFT_OUT = (".github", "ci", "docs", "doxygen", "examples", "tests", "vendors/zlib", "vendors/zlib-ng/test")


class BuildError(Exception):
    pass


def clean_env(environ: Dict[str, str]) -> Dict[str, str]:
    env = {k: v for k, v in environ.items()
           if not k.upper().startswith(("PYTHON", "PIP_", "SKBUILD", "VCPKG_"))
           and k.upper() not in ("CMAKE_ARGS", "CMAKE_TOOLCHAIN_FILE", "VIRTUAL_ENV")}
    env["CMAKE_GENERATOR"] = "Ninja"
    env["PIP_CONFIG_FILE"] = os.devnull
    return env


def run(cmd: List[str], env: Dict[str, str]) -> None:
    print("+ " + subprocess.list2cmdline(cmd), flush=True)
    code = subprocess.run(cmd, cwd=REPO, env=env, stdin=subprocess.DEVNULL).returncode
    if code != 0:
        raise BuildError(f"exit code {code} from: {subprocess.list2cmdline(cmd)}")


def fetch(url: str, sha256: str, dest: Path, limit: int = HEADERS_MAX) -> None:
    """Writes `dest` only when what `url` gives has the hash."""
    with urllib.request.urlopen(url, timeout=60) as answer:
        data = answer.read(limit + 1)
    if len(data) > limit:
        raise BuildError(f"{url}: more than {limit} bytes")
    got = hashlib.sha256(data).hexdigest()
    if got != sha256:
        raise BuildError(f"{url}: sha256 is {got}, expected {sha256}")
    dest.write_bytes(data)


def headers(out: Path, env: Dict[str, str], include: Optional[str] = None,
            version: Iterable[int] = sys.version_info[:3]) -> Dict[str, str]:
    """What to add to the environment for the build to find Python.h."""
    include = sysconfig.get_path("include") if include is None else include
    if os.name == "nt" or (Path(include) / "Python.h").is_file():
        print(f"python_build: headers: {include}")
        return {}
    if tuple(version) != HEADERS_PYTHON:
        raise BuildError(f"no {include}/Python.h, and the pinned headers are for Python "
                         + ".".join(map(str, HEADERS_PYTHON)))
    deb, root = out / "dev.deb", out / "headers"
    fetch(HEADERS_URL, HEADERS_SHA256, deb)
    run(["dpkg-deb", "-x", str(deb), str(root)], env)
    unpacked = root / "usr" / "include"
    if not (unpacked / "python3.12" / "Python.h").is_file():
        raise BuildError("the pinned package holds no Python.h")
    # pyconfig.h there includes <x86_64-linux-gnu/python3.12/pyconfig.h>.
    return {"CMAKE_ARGS": f"-DPython_INCLUDE_DIR={unpacked / 'python3.12'}", "CPATH": str(unpacked)}


def tracked_files() -> Set[str]:
    p = subprocess.run(["git", "-C", str(REPO), "ls-files", "-z", "--recurse-submodules"],
                       stdin=subprocess.DEVNULL, capture_output=True)
    if p.returncode != 0:
        raise BuildError("git ls-files failed: " + p.stderr.decode("utf-8", "replace").strip())
    return {n for n in p.stdout.decode("utf-8").split("\0") if n}


def check_sdist(sdist: Path, tracked: Set[str]) -> None:
    top = sdist.name[: -len(".tar.gz")]
    problems = []
    names = set()
    with tarfile.open(sdist) as tar:
        for member in tar.getmembers():
            head, _, rel = member.name.partition("/")
            if head != top or not (member.isfile() or member.isdir()):
                problems.append(f"{member.name}: not a plain file under {top}/")
            elif member.isfile():
                names.add(rel)
    problems += [f"{n}: not a file git tracks" for n in sorted(names - tracked - {"PKG-INFO"})]
    problems += [f"{n}: belongs to a directory the sdist leaves out" for n in sorted(names)
                 if n.startswith(tuple(d + "/" for d in LEFT_OUT))]
    # The build from the sdist shows that nothing it needs is missing; the
    # licences and the tests' subject are not needed by it.
    wanted = {"PKG-INFO", "LICENSE", "README.md", "pyproject.toml", "vendors/zlib-ng/LICENSE.md"}
    wanted |= {n for n in tracked if n.startswith(("src/", "include/", "python/"))}
    problems += [f"{n}: missing" for n in sorted(wanted - names)]
    if problems:
        raise BuildError(f"{sdist.name}:\n  " + "\n  ".join(problems[:40]))


def build(out: Path) -> None:
    out.mkdir(parents=True)
    env = clean_env(dict(os.environ))
    run([sys.executable, "-I", "-m", "venv", str(out / "tools")], env)
    python = str(out / "tools" / ("Scripts/python.exe" if os.name == "nt" else "bin/python"))
    run([python, "-I", "-m", "pip", "install", "--disable-pip-version-check", "--require-hashes", "--no-deps",
         "--only-binary", ":all:", "-r", str(REQUIREMENTS)], env)
    env.update(headers(out, env))
    dist = out / "dist"
    run([python, "-I", "-m", "build", "--no-isolation", "--outdir", str(dist), str(REPO)], env)
    sdists, wheels = sorted(dist.glob("*.tar.gz")), sorted(dist.glob("*.whl"))
    if len(sdists) != 1 or len(wheels) != 1 or len(list(dist.iterdir())) != 2:
        raise BuildError(f"expected one sdist and one wheel, found {sorted(p.name for p in dist.iterdir())}")
    check_sdist(sdists[0], tracked_files())
    print(f"python_build: {sdists[0].name} and {wheels[0].name}")


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Build the sdist, and the wheel from it.")
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args(argv)
    if args.out.exists():
        ap.error(f"{args.out} exists")
    try:
        build(args.out.resolve())
    except (OSError, ValueError, tarfile.TarError, BuildError) as e:
        print(f"::error::python_build: {e}")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
