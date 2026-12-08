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

CMake must be 3.21 or newer (presets version 3) and Python 3.11 or newer.

Usage: check_tools.py <profile> | --for-preset <configure preset>
Exit 0 when every tool is present, 1 naming each missing or too-old one,
2 on a usage error.
"""

from __future__ import annotations

import os
import re
import shutil
import subprocess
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
    if profile not in PROFILES:
        raise UsageError(f"unknown profile {profile!r} (one of {', '.join(PROFILES)})")
    lines: List[str] = []
    errors: List[str] = []
    for tool in PROFILES[profile]:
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


def _check_gh(path: str, version_of: Callable[[str], str], lines: List[str]) -> List[str]:
    try:
        ver = version_of(path)
    except (OSError, subprocess.SubprocessError):
        return [f"{path} did not report a version"]
    lines.append(f"gh: {path} ({ver or 'no version printed'})")
    got = _version_tuple(ver)
    if got is None:
        return [f"{path} printed no version"]
    if got + (0,) * (3 - len(got)) < MIN_GH:
        return [f"gh {'.'.join(map(str, got))} at {path} is older than {'.'.join(map(str, MIN_GH))} "
                f"(no gh api --allow-escape-sequences)"]
    return []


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
