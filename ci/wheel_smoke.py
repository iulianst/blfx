#!/usr/bin/env python3
"""Install a blfx wheel into a clean virtual environment, away from the
source tree, and check it as a user gets it (stdlib only).

1. Content: exactly the package's files, one extension module, the metadata,
   and the licence text of blfx and of zlib-ng, which is compiled in, equal
   to the ones in this checkout.
2. The wheel alone, without a package index, is installed into a new virtual
   environment under a temporary directory.
3. The module imported there comes from that environment and reports the
   wheel's version, which is the one in CMakeLists.txt.
4. python/tests runs against it, copied to the temporary directory: nothing
   of the checkout is on any path.

Usage: wheel_smoke.py [--python EXE] <wheel, or a directory holding one>
--python is the interpreter the wheel is for (default: the running one).
Exit 0 when everything holds, 1 when something does not, 2 on a usage error.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
from email.parser import BytesParser
from pathlib import Path
from typing import Dict, List, Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))

import project_version  # noqa: E402

REPO = Path(__file__).resolve().parents[1]
LICENSE_EXPRESSION = "Apache-2.0 AND Zlib"
LICENSE_FILES = ("LICENSE", "vendors/zlib-ng/LICENSE.md")
PACKAGE_FILES = ("__init__.py", "_blfx.pyi", "py.typed")
EXTENSION = re.compile(r"blfx/_blfx\.[A-Za-z0-9_-]+\.(pyd|so)")
PROBE = ("import json, blfx, blfx._blfx as ext; print(json.dumps({'version': blfx.__version__, "
         "'file': blfx.__file__, 'extension': ext.__file__}))")


class SmokeError(Exception):
    pass


def _lines(data: bytes) -> bytes:
    return data.replace(b"\r\n", b"\n")


def check_content(wheel: Path, version: str, repo: Path = REPO) -> None:
    info = f"blfx-{version}.dist-info"
    problems = []
    with zipfile.ZipFile(wheel) as zf:
        names = [n for n in zf.namelist() if not n.endswith("/")]
        if f"{info}/METADATA" not in names:
            raise SmokeError(f"{wheel.name}: no {info}/METADATA (is it version {version}?)")
        extensions = [n for n in names if EXTENSION.fullmatch(n)]
        if len(extensions) != 1:
            problems.append(f"expected one extension module, found {extensions}")
        licences = {f"{info}/licenses/{rel}": rel for rel in LICENSE_FILES}
        wanted = {f"blfx/{n}" for n in PACKAGE_FILES} | set(licences) | {
            f"{info}/{n}" for n in ("METADATA", "WHEEL", "RECORD")}
        problems += [f"{n}: missing" for n in sorted(wanted - set(names))]
        problems += [f"{n}: not a file of the package" for n in sorted(set(names) - wanted - set(extensions))]
        meta = BytesParser().parsebytes(zf.read(f"{info}/METADATA"))
        for field, want in (("Name", ["blfx"]), ("Version", [version]),
                            ("License-Expression", [LICENSE_EXPRESSION]),
                            ("License-File", sorted(LICENSE_FILES)), ("Requires-Dist", [])):
            got = sorted(meta.get_all(field, []))
            if got != want:
                problems.append(f"METADATA {field} is {got}, expected {want}")
        for member, rel in licences.items():
            if member in names and _lines(zf.read(member)) != _lines((repo / rel).read_bytes()):
                problems.append(f"{member} is not the text of {rel}")
    if problems:
        raise SmokeError(f"{wheel.name}:\n  " + "\n  ".join(problems))


def check_facts(facts: Dict[str, str], version: str, env_dir: Path) -> None:
    problems = []
    if facts["version"] != version:
        problems.append(f"the installed module's version is {facts['version']!r}, expected {version!r}")
    root = os.path.normcase(str(env_dir.resolve()))
    for key in ("file", "extension"):
        path = os.path.normcase(str(Path(facts[key]).resolve()))
        if not path.startswith(root + os.sep):
            problems.append(f"imported from {facts[key]}, outside the new environment")
    if problems:
        raise SmokeError("\n  ".join(["the installed module:"] + problems))


def clean_env(environ: Dict[str, str]) -> Dict[str, str]:
    """Without anything that could lead Python or pip elsewhere."""
    return {k: v for k, v in environ.items()
            if not k.upper().startswith(("PYTHON", "PIP_"))
            and k.upper() not in ("VIRTUAL_ENV", "LD_LIBRARY_PATH", "LD_PRELOAD")}


def run(cmd: List[str], cwd: Path, env: Dict[str, str], capture: bool = False) -> str:
    print("+ " + subprocess.list2cmdline(cmd), flush=True)
    p = subprocess.run(cmd, cwd=cwd, env=env, stdin=subprocess.DEVNULL, encoding="utf-8",
                       stdout=subprocess.PIPE if capture else None)
    if p.returncode != 0:
        raise SmokeError(f"exit code {p.returncode} from: {subprocess.list2cmdline(cmd)}")
    return p.stdout or ""


def copy_tests(source: Path, dest: Path) -> None:
    # Before Python 3.12, unittest succeeds when it finds no test.
    if not list(source.glob("test_*.py")):
        raise SmokeError(f"no test_*.py in {source}")
    dest.mkdir()
    for f in sorted(source.glob("*.py")):
        shutil.copyfile(f, dest / f.name)


def smoke(wheel: Path, python: str) -> None:
    version = project_version.read_version((REPO / "CMakeLists.txt").read_text(encoding="utf-8"))
    check_content(wheel, version)
    env = clean_env(dict(os.environ))
    with tempfile.TemporaryDirectory(prefix="blfx-wheel-") as tmp:
        work = Path(tmp).resolve()
        copy_tests(REPO / "python" / "tests", work / "tests")
        run([python, "-I", "-m", "venv", str(work / "env")], work, env)
        exe = str(work / "env" / ("Scripts/python.exe" if os.name == "nt" else "bin/python"))
        run([exe, "-I", "-m", "pip", "install", "--disable-pip-version-check", "--no-index", "--no-deps",
             str(wheel)], work, env)
        check_facts(json.loads(run([exe, "-I", "-c", PROBE], work, env, capture=True)), version, work / "env")
        run([exe, "-I", "-X", "dev", "-W", "error", "-m", "unittest", "discover", "-s", str(work / "tests"), "-v"],
            work, env)


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Check a blfx wheel in a clean environment.")
    ap.add_argument("--python", default=sys.executable)
    ap.add_argument("wheel", type=Path)
    args = ap.parse_args(argv)
    wheels = sorted(args.wheel.glob("*.whl")) if args.wheel.is_dir() else [args.wheel]
    if len(wheels) != 1 or not wheels[0].is_file():
        ap.error(f"{args.wheel}: not a wheel, nor a directory holding exactly one")
    try:
        smoke(wheels[0].resolve(), args.python)
    except (OSError, ValueError, zipfile.BadZipFile, project_version.VersionError, SmokeError) as e:
        print(f"::error::wheel_smoke: {e}")
        return 1
    print(f"wheel_smoke: {wheels[0].name}: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
