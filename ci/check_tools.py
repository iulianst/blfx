#!/usr/bin/env python3
"""Check that a CI job's runner has the tools its job needs (stdlib only).

Nothing is installed at run time on the self-hosted runners: every tool is
pre-installed system-wide for the runner account. This step runs before the
build so that a missing or too-old tool fails with a clear message naming
it, instead of somewhere inside a configure or a vcpkg install. It prints
the path each tool resolves to, and the versions of CMake, Ninja and the
Python running it, so a run's log shows exactly which tools it used.

Profiles (a job names one, or the preset it builds):

    linux-build       GCC legs: cmake, ninja, gcc, g++, git and vcpkg's
                      prerequisites (curl, zip, unzip, tar, pkg-config)
    linux-clang       linux-build plus clang, clang++ and the LLVM
                      symbolizer the sanitizer reports are symbolised with
    linux-tsan        linux-build plus setarch (the ThreadSanitizer legs
                      build and test with address randomisation off)
    fuzz              the same as linux-clang
    windows-build     cmake, ninja, cl (from the MSVC developer environment), git
    windows-clang-cl  windows-build plus clang-cl
    archive-linux     the release archive build: cmake, ninja, gcc, g++, git, tar
    archive-windows   cmake, ninja, cl, git
    nightly-scan      the nightly scan jobs: /usr/bin/gh 2.97.0 or newer
                      (the first with `gh api --allow-escape-sequences`,
                      without which gh refuses a job log holding terminal
                      escape sequences)
    docs              the documentation build (Linux): the doxygen tree
                      under /opt/blfx-docs/<dir> exactly as
                      ci/docs-doxygen.lock pins it, then its wrapper's
                      --version; the venv /opt/blfx-docs/venv on Python
                      3.12, its files as installed and its freeze exactly
                      ci/docs-requirements.txt; git; /usr/bin/gh 2.45.0 or
                      newer; the docs sandbox works (a sandboxed true
                      under unshare: no network, no host files); and no latex, pdflatex,
                      dvips, dvisvgm, gs, dot, makeindex or bibtex in
                      /usr/bin or /bin (programs doxygen starts by name)

The tree and venv rules live in ci/docs_tools_check.py, which the install
script also runs as root, so the install and this check cannot disagree.
The wrapper's --version runs only on a tree that passed, since a swapped
library's constructors run at load time. The location and owner are fixed
here; only the tests move them.

CMake must be 3.21 or newer (presets version 3) and Python 3.11 or newer.

Usage: check_tools.py <profile> | --for-preset <configure preset>
Exit 0 when every tool is present, 1 naming each missing or too-old one,
2 on a usage error.
"""

from __future__ import annotations

import importlib.util
import os
import re
import shutil
import subprocess
import tempfile
import sys
from typing import Callable, Dict, List, Optional, Sequence, Tuple

LLVM_SYMBOLIZER = "/usr/bin/llvm-symbolizer-18"
GH = "/usr/bin/gh"           # the gh nightly_scan.py runs
VCPKG_PREREQS = ("curl", "zip", "unzip", "tar", "pkg-config")

PROFILES: Dict[str, Tuple[str, ...]] = {
    "linux-build": ("cmake", "ninja", "gcc", "g++", "git", *VCPKG_PREREQS),
    "linux-clang": ("cmake", "ninja", "gcc", "g++", "git", *VCPKG_PREREQS, "clang", "clang++",
                    LLVM_SYMBOLIZER),
    "linux-tsan": ("cmake", "ninja", "gcc", "g++", "git", *VCPKG_PREREQS, "setarch"),
    "fuzz": ("cmake", "ninja", "gcc", "g++", "git", *VCPKG_PREREQS, "clang", "clang++", LLVM_SYMBOLIZER),
    "windows-build": ("cmake", "ninja", "cl", "git"),
    "windows-clang-cl": ("cmake", "ninja", "cl", "git", "clang-cl"),
    "archive-linux": ("cmake", "ninja", "gcc", "g++", "git", "tar"),
    "archive-windows": ("cmake", "ninja", "cl", "git"),
    "nightly-scan": (GH,),
}

MIN_CMAKE = (3, 21)
MIN_PYTHON = (3, 11)
MIN_GH = (2, 97, 0)           # gh api --allow-escape-sequences (cli/cli v2.97.0)

DOCS = "docs"
UNSHARE = "/usr/bin/unshare"
# Lower than MIN_GH on purpose: the docs scripts use only `gh api --paginate`
# (present in 2.45.0), and 2.45.0 is the release runner's gh, the noble
# package, which would otherwise have to be upgraded there for this profile.
DOCS_MIN_GH = (2, 45, 0)
DOCS_DOXYGEN_VERSION = "1.9.8"
# Programs doxygen 1.9.8 starts by name: latex, dvips and gs for a formula
# (LATEX_CMD_NAME does not apply to HTML formulas), dot for a graph, and the
# LaTeX output's helpers. The build runs doxygen with an empty PATH; a runner
# holding any of them fails closed as well.
DOCS_ABSENT_TOOLS = ("latex", "pdflatex", "dvips", "dvisvgm", "gs", "dot", "makeindex", "bibtex")
CI_DIR = os.path.dirname(os.path.abspath(__file__))


class UsageError(Exception):
    pass


def profile_for_preset(preset: str) -> str:
    if preset.startswith("linux-clang-"):
        return "linux-clang"
    if preset.startswith("linux-gcc-tsan-"):
        return "linux-tsan"
    if preset.startswith("linux-"):
        return "linux-build"
    if preset.startswith("win-clang-cl-"):
        return "windows-clang-cl"
    if preset.startswith("win-"):
        return "windows-build"
    raise UsageError(f"no tool profile for preset {preset!r}")


def _version_tuple(text: str) -> Optional[Tuple[int, ...]]:
    m = re.search(r"(\d+)\.(\d+)(?:\.(\d+))?", text)
    if not m:
        return None
    return tuple(int(g) for g in m.groups() if g is not None)


def _run_version(path: str) -> str:
    p = subprocess.run([path, "--version"], capture_output=True, text=True, stdin=subprocess.DEVNULL,
                       timeout=60)
    return (p.stdout or p.stderr).strip().splitlines()[0] if (p.stdout or p.stderr).strip() else ""


def check(profile: str,
          which: Callable[[str], Optional[str]] = shutil.which,
          is_file: Callable[[str], bool] = os.path.isfile,
          version_of: Callable[[str], str] = _run_version,
          python: Sequence[int] = tuple(sys.version_info[:3]),
          python_exe: str = sys.executable) -> Tuple[List[str], List[str]]:
    """(report lines, errors) for one profile."""
    if profile != DOCS and profile not in PROFILES:
        raise UsageError(f"unknown profile {profile!r} (one of {', '.join([*PROFILES, DOCS])})")
    lines: List[str] = []
    errors: List[str] = []
    if profile == DOCS:
        lines, errors = check_docs(which=which, is_file=is_file, version_of=version_of)
    for tool in PROFILES.get(profile, ()):
        if os.path.isabs(tool) or tool.startswith("/"):
            if not is_file(tool):
                errors.append(f"{tool} is missing")
            elif tool == GH:
                errors += _check_gh(tool, version_of, lines)
            else:
                lines.append(f"{tool}: present")
            continue
        path = which(tool)
        if not path:
            errors.append(f"{tool} not found on PATH")
            continue
        if tool in ("cmake", "ninja"):
            try:
                ver = version_of(path)
            except (OSError, subprocess.SubprocessError) as e:
                errors.append(f"{tool} at {path} did not report a version ({e})")
                continue
            lines.append(f"{tool}: {path} ({ver or 'no version printed'})")
            if tool == "cmake":
                got = _version_tuple(ver)
                if got is None:
                    errors.append(f"cmake at {path} printed no version")
                elif got[:2] < MIN_CMAKE:
                    errors.append(f"cmake {'.'.join(map(str, got))} at {path} is older than "
                                  f"{'.'.join(map(str, MIN_CMAKE))}")
        else:
            lines.append(f"{tool}: {path}")
    lines.append(f"python: {python_exe} ({'.'.join(map(str, python))})")
    if tuple(python[:2]) < MIN_PYTHON:
        errors.append(f"Python {'.'.join(map(str, python))} is older than {'.'.join(map(str, MIN_PYTHON))}")
    return lines, errors


def _check_gh(path: str, version_of: Callable[[str], str], lines: List[str],
              floor: Tuple[int, ...] = MIN_GH,
              why: str = "no gh api --allow-escape-sequences") -> List[str]:
    try:
        ver = version_of(path)
    except (OSError, subprocess.SubprocessError):
        return [f"{path} did not report a version"]
    lines.append(f"gh: {path} ({ver or 'no version printed'})")
    got = _version_tuple(ver)
    if got is None:
        return [f"{path} printed no version"]
    if got + (0,) * (3 - len(got)) < floor:
        return [f"gh {'.'.join(map(str, got))} at {path} is older than {'.'.join(map(str, floor))} "
                f"({why})"]
    return []


# --- the docs profile ------------------------------------------------------

def _load_docs_check(name: str = "docs_tools_check"):
    """ci/<name>.py, loaded by its path beside this file (the install script
    runs docs_tools_check.py as root; the docs build uses docs_sandbox.py)."""
    spec = importlib.util.spec_from_file_location(name, os.path.join(CI_DIR, name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


dtc = _load_docs_check()
sandbox = _load_docs_check("docs_sandbox")


def check_docs(base: str = dtc.DOCS_BASE, owner: Tuple[int, int] = (0, 0), ci_dir: str = CI_DIR,
               unshare: str = UNSHARE, gh: str = GH,
               which: Callable[[str], Optional[str]] = shutil.which,
               is_file: Callable[[str], bool] = os.path.isfile,
               version_of: Callable[[str], str] = _run_version,
               run: Callable[[Sequence[str]], Tuple[int, str, str]] = dtc._run,
               present: Callable[[str], bool] = os.path.lexists) -> Tuple[List[str], List[str]]:
    """(report lines, errors) of the docs profile. Every argument but the
    defaults is for the tests: the profile itself always checks
    /opt/blfx-docs, owned by root, and /usr/bin/unshare."""
    lines: List[str] = []
    errors: List[str] = []
    try:
        with open(os.path.join(ci_dir, dtc.DOCS_LOCK), "rb") as fh:
            lock = dtc.parse_doxygen_lock(fh.read())
        with open(os.path.join(ci_dir, dtc.DOCS_WRAPPER), "rb") as fh:
            wrapper = fh.read()
        with open(os.path.join(ci_dir, dtc.DOCS_REQUIREMENTS), "rb") as fh:
            requirements = dtc.parse_requirements(fh.read())
    except (OSError, dtc.LockError) as e:
        return lines, [f"docs inputs: {e}"]
    tree_errors = dtc.check_doxygen_tree(lock, wrapper, base, owner)
    errors += tree_errors
    wrapper_path = f"{base}/{lock.dir}/doxygen"
    if tree_errors:
        errors.append(f"{wrapper_path} --version: not run on a tree that differs from the lock")
    else:
        out = dtc.run_checked([wrapper_path, "--version"], run, errors)
        if out is not None:
            if out not in (DOCS_DOXYGEN_VERSION, DOCS_DOXYGEN_VERSION + "\n"):
                errors.append(f"{wrapper_path} --version printed {out.strip()!r}, not {DOCS_DOXYGEN_VERSION}")
            else:
                lines.append(f"doxygen: {wrapper_path} ({DOCS_DOXYGEN_VERSION}, tree as locked)")
    venv_lines, venv_errors = dtc.check_venv(f"{base}/venv", requirements, run, owner)
    lines += venv_lines
    errors += venv_errors
    git = which("git")
    if git:
        lines.append(f"git: {git}")
    else:
        errors.append("git not found on PATH")
    if not is_file(gh):
        errors.append(f"{gh} is missing")
    else:
        errors += _check_gh(gh, version_of, lines, DOCS_MIN_GH, "the docs profile's floor")
    if not is_file(unshare):
        errors.append(f"{unshare} is missing")
    else:
        # The sandbox the docs build runs every tool in: user, mount,
        # network and pid namespaces, bind mounts and pivot_root.
        with tempfile.TemporaryDirectory() as d:
            try:
                rc, out, err = run(sandbox.probe_command(d, unshare))
            except (OSError, subprocess.SubprocessError, ValueError) as e:
                rc, out, err = -1, "", str(e)
        if rc == 0:
            lines.append(f"sandbox: {unshare} (user, mount, net, pid namespaces) runs a sandboxed true")
        else:
            tail = (err or out).strip().splitlines()[-1:] or [""]
            errors.append(f"{unshare}: the docs sandbox failed: exit {rc} {tail[0]}".rstrip())
    found = [f"{d}/{t}" for t in DOCS_ABSENT_TOOLS for d in ("/usr/bin", "/bin") if present(f"{d}/{t}")]
    if found:
        errors.append("formula or graph tools doxygen could start are installed: " + ", ".join(found))
    else:
        lines.append("absent: " + " ".join(DOCS_ABSENT_TOOLS))
    return lines, errors


def main(argv: Optional[List[str]] = None) -> int:
    args = sys.argv[1:] if argv is None else argv
    try:
        if len(args) == 2 and args[0] == "--for-preset":
            profile = profile_for_preset(args[1])
        elif len(args) == 1 and not args[0].startswith("-"):
            profile = args[0]
        else:
            raise UsageError("usage: check_tools.py <profile> | --for-preset <preset>")
        lines, errors = check(profile)
    except UsageError as e:
        print(f"check_tools: {e}", file=sys.stderr)
        return 2
    print(f"check_tools: profile {profile}")
    for ln in lines:
        print(f"  {ln}")
    for e in errors:
        print(f"::error::{e}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
